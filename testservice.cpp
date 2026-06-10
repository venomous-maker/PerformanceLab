#include "testservice.h"
#include "boundhttpclient.h"
#include <QNetworkRequest>
#include <QUrl>
#include <QHttpMultiPart>
#include <QHttpPart>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <algorithm>

// ---------------------------------------------------------------------------
// Body builders (file-local helpers — they only need the spec).
// ---------------------------------------------------------------------------
static QByteArray buildBody(const RequestSpec &spec) {
    if (spec.bodyType == "None") return {};
    if (spec.bodyType == "Binary File") {
        QFile f(spec.filePath);
        if (f.open(QIODevice::ReadOnly)) return f.readAll();
        return {};
    }
    return spec.payload.toUtf8();
}

// Assembles a multipart/form-data body from text fields + file attachments.
// File devices are parented to the QHttpMultiPart so they live as long as it does.
static QHttpMultiPart *buildMultiPart(const RequestSpec &spec) {
    auto *mp = new QHttpMultiPart(QHttpMultiPart::FormDataType);

    for (auto it = spec.formFields.begin(); it != spec.formFields.end(); ++it) {
        QHttpPart part;
        part.setHeader(QNetworkRequest::ContentDispositionHeader,
                       QString("form-data; name=\"%1\"").arg(it.key()));
        part.setBody(it.value().toUtf8());
        mp->append(part);
    }

    for (const FileAttachment &fa : spec.files) {
        if (fa.filePath.isEmpty()) continue;
        auto *file = new QFile(fa.filePath, mp); // parented to mp
        if (!file->open(QIODevice::ReadOnly)) { file->deleteLater(); continue; }

        const QFileInfo info(fa.filePath);
        const QString field = fa.fieldName.isEmpty() ? QStringLiteral("file") : fa.fieldName;
        QHttpPart part;
        part.setHeader(QNetworkRequest::ContentDispositionHeader,
                       QString("form-data; name=\"%1\"; filename=\"%2\"")
                           .arg(field, info.fileName()));
        part.setBodyDevice(file);
        mp->append(part);
    }
    return mp;
}

// ---------------------------------------------------------------------------
TestService::TestService(QObject *parent)
    : QObject(parent), m_manager(new QNetworkAccessManager(this)) {

    m_requestTimer = new QTimer(this);
    m_metricsTimer = new QTimer(this);
    m_durationTimer = new QTimer(this);

    connect(m_requestTimer, &QTimer::timeout, this, &TestService::sendRequest);
    connect(m_metricsTimer, &QTimer::timeout, this, &TestService::updateMetrics);
    connect(m_durationTimer, &QTimer::timeout, this, &TestService::stop);
}

QMap<QString, QString> TestService::collectHeaders(const RequestSpec &spec) const {
    // Global headers first, then per-route headers override them.
    QMap<QString, QString> merged = m_config.headers;
    for (auto it = spec.headers.begin(); it != spec.headers.end(); ++it)
        merged[it.key()] = it.value();

    // Global auth, applied to every request.
    if (m_config.authType == "Basic Auth") {
        const QString auth = m_config.authUser + ":" + m_config.authPass;
        merged["Authorization"] = "Basic " + auth.toUtf8().toBase64();
    } else if (m_config.authType == "Bearer Token") {
        merged["Authorization"] = "Bearer " + m_config.authToken;
    }

    // Default Content-Type when the user didn't set one. Multipart is left to
    // the transport so it can append the multipart boundary.
    bool hasContentType = false;
    for (auto it = merged.begin(); it != merged.end(); ++it)
        if (it.key().compare("Content-Type", Qt::CaseInsensitive) == 0) hasContentType = true;

    if (!hasContentType && spec.bodyType != "Multipart Form") {
        if (spec.bodyType == "JSON")
            merged["Content-Type"] = "application/json";
        else if (spec.bodyType == "Form URL-Encoded")
            merged["Content-Type"] = "application/x-www-form-urlencoded";
        else if (spec.bodyType == "Binary File")
            merged["Content-Type"] = "application/octet-stream";
    }
    return merged;
}

QNetworkRequest TestService::buildRequest(const RequestSpec &spec) const {
    QNetworkRequest request(QUrl(spec.url));
    const QMap<QString, QString> headers = collectHeaders(spec);
    for (auto it = headers.begin(); it != headers.end(); ++it) {
        // For multipart let the transport own Content-Type (boundary).
        if (spec.bodyType == "Multipart Form" &&
            it.key().compare("Content-Type", Qt::CaseInsensitive) == 0)
            continue;
        request.setRawHeader(it.key().toUtf8(), it.value().toUtf8());
    }
    return request;
}

QNetworkReply *TestService::dispatchSpec(const RequestSpec &spec) {
    const QNetworkRequest request = buildRequest(spec);
    const QString method = spec.method.toUpper();

    // Multipart upload path (POST/PUT/PATCH carry a multipart body).
    if (spec.bodyType == "Multipart Form" &&
        (method == "POST" || method == "PUT" || method == "PATCH")) {
        QHttpMultiPart *mp = buildMultiPart(spec);
        QNetworkReply *reply = nullptr;
        if (method == "POST")      reply = m_manager->post(request, mp);
        else if (method == "PUT")  reply = m_manager->put(request, mp);
        else                       reply = m_manager->sendCustomRequest(request, method.toUtf8(), mp);
        if (reply) mp->setParent(reply); else mp->deleteLater();
        return reply;
    }

    const QByteArray body = buildBody(spec);
    if (method == "GET")     return m_manager->get(request);
    if (method == "POST")    return m_manager->post(request, body);
    if (method == "PUT")     return m_manager->put(request, body);
    if (method == "DELETE")  return body.isEmpty() ? m_manager->deleteResource(request)
                                                    : m_manager->sendCustomRequest(request, "DELETE", body);
    if (method == "PATCH")   return m_manager->sendCustomRequest(request, "PATCH", body);
    if (method == "HEAD")    return m_manager->head(request);
    if (method == "OPTIONS") return m_manager->sendCustomRequest(request, "OPTIONS", body);
    return m_manager->get(request);
}

const RequestSpec &TestService::pickRoute() const {
    const int r = QRandomGenerator::global()->bounded(qMax(1, m_totalWeight));
    int acc = 0;
    for (const RequestSpec &route : m_config.routes) {
        acc += qMax(1, route.weight);
        if (r < acc) return route;
    }
    return m_config.routes.last();
}

QString TestService::nextSourceIp() {
    const QStringList &ips = m_config.network.sourceIps;
    if (ips.isEmpty()) return {};
    if (m_config.network.rotation == "Random")
        return ips.at(QRandomGenerator::global()->bounded(ips.size()));
    const QString ip = ips.at(m_ipCursor % ips.size());
    ++m_ipCursor;
    return ip;
}

double TestService::effectiveRate() const {
    const double full = qMax(1, m_config.loadRate);
    const double elapsed = m_elapsedTimer.elapsed() / 1000.0;
    const QString &s = m_config.strategy;

    if (s == "Ramp-Up" && m_config.rampUp > 0)
        return qMax(1.0, full * qMin(1.0, elapsed / m_config.rampUp));

    if (s == "Spike") {
        const double t = m_config.rampUp > 0 ? m_config.rampUp : 10.0;
        return (elapsed < t) ? qMax(1.0, full * 0.1) : full;
    }

    if (s == "Stress-to-Failure")
        return full * (1.0 + elapsed / 30.0); // climb past the target over time

    return full; // Constant / Soak
}

void TestService::start(const TestConfig &config) {
    if (m_running) return;

    m_config = config;
    resetStats();
    m_ipCursor = 0;
    m_running = true;
    m_elapsedTimer.start();

    m_totalWeight = 0;
    for (const RequestSpec &r : m_config.routes)
        m_totalWeight += qMax(1, r.weight);

    const double rate = effectiveRate();
    m_currentInterval = qMax(1, static_cast<int>(1000.0 / rate));
    m_requestTimer->start(m_currentInterval);
    m_metricsTimer->start(1000); // Update metrics every second

    if (m_config.duration > 0)
        m_durationTimer->start(m_config.duration * 1000);

    const bool bound = m_config.network.bindEnabled && !m_config.network.sourceIps.isEmpty();
    const QString netSuffix = bound
        ? QString("  |  binding %1 src IP(s) [%2]")
              .arg(m_config.network.sourceIps.size()).arg(m_config.network.mode)
        : QString();

    if (!m_config.routes.isEmpty()) {
        emit logMessage(QString("▶ Scenario started: %1 routes  |  %2 strategy, %3 req/s target%4")
                            .arg(m_config.routes.size())
                            .arg(m_config.strategy).arg(m_config.loadRate).arg(netSuffix));
    } else {
        emit logMessage(QString("▶ Test started: %1 %2  |  %3 strategy, %4 req/s target%5")
                            .arg(m_config.request.method, m_config.request.url)
                            .arg(m_config.strategy).arg(m_config.loadRate).arg(netSuffix));
    }
}

void TestService::abortInflight() {
    const auto replies = m_inflight;
    m_inflight.clear();
    for (QNetworkReply *reply : replies) {
        if (!reply) continue;
        disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
    }

    const auto clients = m_boundClients;
    m_boundClients.clear();
    for (QObject *client : clients) {
        if (!client) continue;
        disconnect(client, nullptr, this, nullptr);
        client->deleteLater(); // BoundHttpClient aborts its socket in its destructor
    }
}

void TestService::stop() {
    if (!m_running) return;

    m_running = false;
    m_requestTimer->stop();
    m_metricsTimer->stop();
    m_durationTimer->stop();

    // Cancel everything still queued/in-flight so the target stops receiving
    // the backlog after we report the run as stopped.
    const int pending = m_inflight.size() + m_boundClients.size();
    abortInflight();

    updateMetrics(); // emit a final sample
    if (pending > 0)
        emit logMessage(QString("■ Test stopped. Aborted %1 in-flight request(s).").arg(pending));
    else
        emit logMessage("■ Test stopped.");
    emit testFinished();
}

void TestService::resetStats() {
    m_totalSent = 0;
    m_totalFinished = 0;
    m_successCount = 0;
    m_errorCount = 0;
    m_lastWindowFinished = 0;
    m_totalLatency = 0;
    m_minLatency = 0;
    m_maxLatency = 0;
    m_dataReceived = 0;
    m_latencies.clear();
}

void TestService::recordResult(qint64 latencyMs, qint64 bytes, bool ok) {
    m_totalLatency += latencyMs;
    m_latencies.append(latencyMs);
    if (m_minLatency == 0 || latencyMs < m_minLatency) m_minLatency = latencyMs;
    if (latencyMs > m_maxLatency) m_maxLatency = latencyMs;
    m_dataReceived += bytes;
    m_totalFinished++;
    if (ok) m_successCount++; else m_errorCount++;
}

void TestService::sendRequest() {
    if (!m_running) return;

    const RequestSpec &spec = m_config.routes.isEmpty() ? m_config.request : pickRoute();

    // Source-IP binding path: use our socket-level client so we can bind.
    if (m_config.network.bindEnabled && !m_config.network.sourceIps.isEmpty()) {
        const QString ip = nextSourceIp();
        auto *client = new BoundHttpClient(this);
        m_boundClients.insert(client);
        connect(client, &BoundHttpClient::finished, this,
                [this, client](const BoundResponse &r) {
            m_boundClients.remove(client);
            recordResult(r.latencyMs, r.sizeBytes, r.error.isEmpty());
            client->deleteLater();
        });
        m_totalSent++;
        client->send(spec, ip, collectHeaders(spec));
        return;
    }

    // Default high-throughput path via QNetworkAccessManager.
    QElapsedTimer latencyTimer;
    latencyTimer.start();

    QNetworkReply *reply = dispatchSpec(spec);
    if (!reply) return;

    m_totalSent++;
    m_inflight.insert(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, latencyTimer]() {
        m_inflight.remove(reply);
        const bool ok = reply->error() == QNetworkReply::NoError;
        recordResult(latencyTimer.elapsed(), reply->bytesAvailable(), ok);
        reply->deleteLater();
    });
}

void TestService::sendSingleRequest(const TestConfig &config) {
    m_config = config; // so collectHeaders can read global headers + auth

    const RequestSpec &spec = config.request;

    // Bound single request (preview a request from a specific owned source IP).
    if (config.network.bindEnabled && !config.network.sourceIps.isEmpty()) {
        const QString ip = config.network.sourceIps.first();
        emit logMessage(QString("→ Sending %1 %2  (src %3)").arg(spec.method, spec.url, ip));
        auto *client = new BoundHttpClient(this);
        connect(client, &BoundHttpClient::finished, this, [this, client](const BoundResponse &r) {
            SingleResponse resp;
            resp.statusCode = r.statusCode;
            resp.latencyMs = r.latencyMs;
            resp.sizeBytes = r.sizeBytes;
            resp.contentType = r.contentType;
            resp.body = r.body;
            resp.error = r.error;
            resp.requestHeaders = r.requestHeaders;
            resp.responseHeaders = r.responseHeaders;
            emit logMessage(QString("← %1 in %2 ms (%3 bytes)")
                                .arg(resp.statusCode ? QString::number(resp.statusCode) : QStringLiteral("ERR"))
                                .arg(resp.latencyMs).arg(resp.sizeBytes));
            emit singleResponseReceived(resp);
            client->deleteLater();
        });
        client->send(spec, ip, collectHeaders(spec));
        return;
    }

    QElapsedTimer timer;
    timer.start();

    emit logMessage(QString("→ Sending %1 %2").arg(spec.method, spec.url));

    // Capture the headers we apply to the request for display.
    QList<QPair<QString, QString>> reqHeaders;
    const QMap<QString, QString> sent = collectHeaders(spec);
    for (auto it = sent.begin(); it != sent.end(); ++it)
        reqHeaders.append({it.key(), it.value()});

    QNetworkReply *reply = dispatchSpec(spec);
    if (!reply) {
        emit logMessage("✗ Failed to dispatch request (check URL / method).");
        return;
    }

    connect(reply, &QNetworkReply::finished, this, [this, reply, timer, reqHeaders]() {
        SingleResponse resp;
        resp.latencyMs = timer.elapsed();
        resp.statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        resp.contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString();
        resp.requestHeaders = reqHeaders;
        for (const auto &h : reply->rawHeaderPairs())
            resp.responseHeaders.append({QString::fromUtf8(h.first), QString::fromUtf8(h.second)});
        const QByteArray data = reply->readAll();
        resp.sizeBytes = data.size();
        resp.body = QString::fromUtf8(data);
        if (reply->error() != QNetworkReply::NoError)
            resp.error = reply->errorString();

        emit logMessage(QString("← %1 in %2 ms (%3 bytes)")
                            .arg(resp.statusCode ? QString::number(resp.statusCode) : QStringLiteral("ERR"))
                            .arg(resp.latencyMs).arg(resp.sizeBytes));
        emit singleResponseReceived(resp);
        reply->deleteLater();
    });
}

double TestService::percentile(const QVector<qint64> &sorted, double pct) {
    if (sorted.isEmpty()) return 0.0;
    const auto idx = qBound(0, static_cast<int>(sorted.size() * pct), sorted.size() - 1);
    return static_cast<double>(sorted.at(idx));
}

void TestService::updateMetrics() {
    TestMetrics m;
    m.totalRequests = m_totalFinished;
    m.successRequests = m_successCount;
    m.failedRequests = m_errorCount;
    m.dataReceived = m_dataReceived;
    m.elapsedMs = m_elapsedTimer.elapsed();

    if (m_totalFinished > 0) {
        m.avgLatency = static_cast<double>(m_totalLatency) / m_totalFinished;
        m.errorRate = (static_cast<double>(m_errorCount) / m_totalFinished) * 100.0;
        m.minLatency = m_minLatency;
        m.maxLatency = m_maxLatency;

        QVector<qint64> sorted = m_latencies;
        std::sort(sorted.begin(), sorted.end());
        m.p50Latency = percentile(sorted, 0.50);
        m.p95Latency = percentile(sorted, 0.95);
        m.p99Latency = percentile(sorted, 0.99);
    }

    const double elapsedSecs = m.elapsedMs / 1000.0;
    m.throughput = (elapsedSecs > 0) ? (m_totalFinished / elapsedSecs) : 0;
    m.currentRps = m_totalFinished - m_lastWindowFinished; // ~1s sampling window
    m_lastWindowFinished = m_totalFinished;

    emit metricsUpdated(m);

    // Strategy-aware rate adjustment (ramp-up, spike, stress-to-failure).
    if (m_running && m_config.strategy != "Constant" && m_config.strategy != "Soak") {
        const int interval = qMax(1, static_cast<int>(1000.0 / effectiveRate()));
        if (interval != m_currentInterval) {
            m_currentInterval = interval;
            m_requestTimer->start(interval);
        }
    }

    if (m_config.duration > 0) {
        const int progress = static_cast<int>((m.elapsedMs / (m_config.duration * 1000.0)) * 100);
        emit progressUpdated(qMin(progress, 100));
    }
}
