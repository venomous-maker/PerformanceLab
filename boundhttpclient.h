#ifndef BOUNDHTTPCLIENT_H
#define BOUNDHTTPCLIENT_H

#include <QObject>
#include <QString>
#include <QByteArray>
#include <QMap>
#include <QElapsedTimer>
#include "testservice.h"

class QSslSocket;
class QTimer;

// Result of a single bound request (mirrors SingleResponse but produced by
// our own socket-level client so we can bind a source IP).
struct BoundResponse {
    int statusCode = 0;
    qint64 latencyMs = 0;
    qint64 sizeBytes = 0;     // total bytes received
    QString contentType;
    QString body;
    QString sourceIp;
    QString error;
    QList<QPair<QString, QString>> requestHeaders;
    QList<QPair<QString, QString>> responseHeaders;
};

// A one-shot HTTP/1.1 (and HTTPS) client that binds its outgoing socket to a
// specific local source address before connecting. This lets the load
// generator emit traffic from any IP the host actually owns (aliases, macvlan
// DHCP leases, netns veth, …). It deletes itself after emitting finished().
class BoundHttpClient : public QObject {
    Q_OBJECT
public:
    explicit BoundHttpClient(QObject *parent = nullptr);

    // Sends the request. headers must already contain any Authorization and
    // global headers (the caller merges them). If sourceIp is empty the OS
    // picks the source address as usual.
    void send(const RequestSpec &spec, const QString &sourceIp,
              const QMap<QString, QString> &headers, int timeoutMs = 30000);

signals:
    void finished(const BoundResponse &response);

private:
    void fail(const QString &reason);
    void onReadyRead();
    void onDisconnected();
    void tryComplete();
    void emitResult();

    QSslSocket *m_socket = nullptr;
    QTimer *m_timeout = nullptr;
    QElapsedTimer m_timer;

    QByteArray m_buffer;
    int m_headerEnd = -1;
    qint64 m_contentLength = -1;
    bool m_done = false;
    BoundResponse m_resp;
};

#endif // BOUNDHTTPCLIENT_H
