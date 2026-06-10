#include "boundhttpclient.h"
#include <QSslSocket>
#include <QTimer>
#include <QUrl>
#include <QHostAddress>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>

// Builds a multipart/form-data body in-memory (used only on the bound path,
// where we can't hand a QHttpMultiPart to QNetworkAccessManager).
static QByteArray buildMultipartBytes(const RequestSpec &spec, const QByteArray &boundary) {
    QByteArray body;
    const QByteArray dash = "--";

    for (auto it = spec.formFields.begin(); it != spec.formFields.end(); ++it) {
        body += dash + boundary + "\r\n";
        body += "Content-Disposition: form-data; name=\"" + it.key().toUtf8() + "\"\r\n\r\n";
        body += it.value().toUtf8() + "\r\n";
    }
    for (const FileAttachment &fa : spec.files) {
        if (fa.filePath.isEmpty()) continue;
        QFile f(fa.filePath);
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QString field = fa.fieldName.isEmpty() ? QStringLiteral("file") : fa.fieldName;
        const QString name = QFileInfo(fa.filePath).fileName();
        body += dash + boundary + "\r\n";
        body += "Content-Disposition: form-data; name=\"" + field.toUtf8()
              + "\"; filename=\"" + name.toUtf8() + "\"\r\n";
        body += "Content-Type: application/octet-stream\r\n\r\n";
        body += f.readAll() + "\r\n";
    }
    body += dash + boundary + dash + "\r\n";
    return body;
}

BoundHttpClient::BoundHttpClient(QObject *parent) : QObject(parent) {}

void BoundHttpClient::fail(const QString &reason) {
    if (m_done) return;
    m_resp.error = reason;
    emitResult();
}

void BoundHttpClient::send(const RequestSpec &spec, const QString &sourceIp,
                           const QMap<QString, QString> &headers, int timeoutMs) {
    m_resp.sourceIp = sourceIp;

    const QUrl url(spec.url);
    if (!url.isValid() || url.host().isEmpty()) { fail("Invalid URL: " + spec.url); return; }

    const bool https = url.scheme().compare("https", Qt::CaseInsensitive) == 0;
    const QString host = url.host();
    const int port = url.port(https ? 443 : 80);
    QString path = url.path(QUrl::FullyEncoded);
    if (path.isEmpty()) path = "/";
    const QString query = url.query(QUrl::FullyEncoded);
    if (!query.isEmpty()) path += "?" + query;

    // Assemble the body.
    QMap<QString, QString> hdr = headers;
    QByteArray body;
    if (spec.bodyType == "Multipart Form") {
        const QByteArray boundary = "----PerfLabBoundary"
            + QByteArray::number(QRandomGenerator::global()->generate64(), 16);
        body = buildMultipartBytes(spec, boundary);
        hdr["Content-Type"] = "multipart/form-data; boundary=" + QString::fromLatin1(boundary);
    } else if (spec.bodyType == "Binary File") {
        QFile f(spec.filePath);
        if (f.open(QIODevice::ReadOnly)) body = f.readAll();
    } else if (spec.bodyType != "None") {
        body = spec.payload.toUtf8();
    }

    // Build the raw HTTP/1.1 request.
    QByteArray req = spec.method.toUpper().toUtf8() + " " + path.toUtf8() + " HTTP/1.1\r\n";

    bool hasHost = false, hasLen = false, hasConn = false;
    for (auto it = hdr.begin(); it != hdr.end(); ++it) {
        const QString k = it.key();
        if (k.compare("Host", Qt::CaseInsensitive) == 0) hasHost = true;
        if (k.compare("Content-Length", Qt::CaseInsensitive) == 0) hasLen = true;
        if (k.compare("Connection", Qt::CaseInsensitive) == 0) hasConn = true;
        req += k.toUtf8() + ": " + it.value().toUtf8() + "\r\n";
        m_resp.requestHeaders.append(qMakePair(k, it.value()));
    }
    if (!hasHost) {
        QByteArray h = host.toUtf8();
        if ((https && port != 443) || (!https && port != 80))
            h += ":" + QByteArray::number(port);
        req += "Host: " + h + "\r\n";
        m_resp.requestHeaders.prepend(qMakePair(QStringLiteral("Host"), QString::fromUtf8(h)));
    }
    if (!body.isEmpty() && !hasLen) {
        req += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
        m_resp.requestHeaders.append(qMakePair(QStringLiteral("Content-Length"),
                                               QString::number(body.size())));
    }
    if (!hasConn) {
        req += "Connection: close\r\n";
        m_resp.requestHeaders.append(qMakePair(QStringLiteral("Connection"),
                                               QStringLiteral("close")));
    }
    req += "\r\n";
    req += body;
    m_resp.body.clear();

    // Socket + bind to the chosen source IP.
    m_socket = new QSslSocket(this);
    connect(m_socket, &QSslSocket::readyRead, this, &BoundHttpClient::onReadyRead);
    connect(m_socket, &QSslSocket::disconnected, this, &BoundHttpClient::onDisconnected);
    connect(m_socket, &QAbstractSocket::errorOccurred, this,
            [this](QAbstractSocket::SocketError) {
                if (m_buffer.isEmpty()) fail(m_socket->errorString());
            });
    connect(m_socket, &QSslSocket::sslErrors, m_socket,
            qOverload<const QList<QSslError> &>(&QSslSocket::ignoreSslErrors));

    if (!sourceIp.isEmpty()) {
        if (!m_socket->bind(QHostAddress(sourceIp))) {
            fail("Could not bind source IP " + sourceIp + " — is it assigned to an interface?");
            return;
        }
    }

    const QByteArray request = req;
    auto writeRequest = [this, request]() { m_socket->write(request); };
    if (https) connect(m_socket, &QSslSocket::encrypted, this, writeRequest);
    else       connect(m_socket, &QSslSocket::connected, this, writeRequest);

    m_timeout = new QTimer(this);
    m_timeout->setSingleShot(true);
    connect(m_timeout, &QTimer::timeout, this, [this]() { fail("Request timed out"); });
    m_timeout->start(timeoutMs);

    m_timer.start();
    if (https) m_socket->connectToHostEncrypted(host, port);
    else       m_socket->connectToHost(host, port);
}

void BoundHttpClient::onReadyRead() {
    m_buffer += m_socket->readAll();
    tryComplete();
}

void BoundHttpClient::onDisconnected() {
    // Server closed the connection — whatever we have is the full response.
    if (!m_done) emitResult();
}

void BoundHttpClient::tryComplete() {
    if (m_done) return;
    if (m_headerEnd < 0) {
        m_headerEnd = m_buffer.indexOf("\r\n\r\n");
        if (m_headerEnd >= 0) {
            const QByteArray head = m_buffer.left(m_headerEnd);
            const int clPos = head.indexOf("\r\ncontent-length:", 0);
            const int clPos2 = clPos >= 0 ? clPos : head.toLower().indexOf("\r\ncontent-length:");
            if (clPos2 >= 0) {
                const int valStart = head.indexOf(':', clPos2 + 2) + 1;
                const int lineEnd = head.indexOf("\r\n", valStart);
                m_contentLength = head.mid(valStart, lineEnd - valStart).trimmed().toLongLong();
            }
        }
    }
    if (m_headerEnd >= 0 && m_contentLength >= 0) {
        const qint64 received = m_buffer.size() - (m_headerEnd + 4);
        if (received >= m_contentLength) emitResult();
    }
}

void BoundHttpClient::emitResult() {
    if (m_done) return;
    m_done = true;
    if (m_timeout) m_timeout->stop();

    m_resp.latencyMs = m_timer.elapsed();
    m_resp.sizeBytes = m_buffer.size();

    if (m_headerEnd < 0) m_headerEnd = m_buffer.indexOf("\r\n\r\n");
    const QByteArray head = m_headerEnd >= 0 ? m_buffer.left(m_headerEnd) : m_buffer;

    // Status code from the first line: "HTTP/1.1 200 OK".
    const int firstEol = head.indexOf("\r\n");
    const QByteArray statusLine = firstEol >= 0 ? head.left(firstEol) : head;
    const QList<QByteArray> parts = statusLine.split(' ');
    if (parts.size() >= 2) m_resp.statusCode = parts.at(1).toInt();

    // Response headers: every line after the status line, "Key: Value".
    const QList<QByteArray> headLines = head.split('\n');
    for (int i = 1; i < headLines.size(); ++i) {
        const QByteArray line = headLines.at(i).trimmed();
        const int colon = line.indexOf(':');
        if (colon <= 0) continue;
        const QString key = QString::fromUtf8(line.left(colon).trimmed());
        const QString val = QString::fromUtf8(line.mid(colon + 1).trimmed());
        m_resp.responseHeaders.append({key, val});
        if (key.compare("Content-Type", Qt::CaseInsensitive) == 0)
            m_resp.contentType = val;
    }

    if (m_headerEnd >= 0)
        m_resp.body = QString::fromUtf8(m_buffer.mid(m_headerEnd + 4));

    if (m_resp.error.isEmpty() && m_resp.statusCode == 0 && m_buffer.isEmpty())
        m_resp.error = "No response received";

    emit finished(m_resp);
    deleteLater();
}
