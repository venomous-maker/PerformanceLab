#ifndef TESTSERVICE_H
#define TESTSERVICE_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QMap>
#include <QList>
#include <QVector>
#include <QPair>
#include <QSet>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QElapsedTimer>
#include <QTimer>
#include <QDateTime>

// A single file to attach to a multipart/form-data request.
struct FileAttachment {
    QString fieldName;   // form field name the file is sent under
    QString filePath;    // absolute path on disk
};

// Virtual-network / source-IP configuration. When binding is enabled the load
// generator emits each request from one of sourceIps (all owned by the host).
struct NetworkConfig {
    bool bindEnabled = false;
    QString mode = "Host";              // Host / Bridged / Internal
    QStringList sourceIps;              // owned local IPs to bind / rotate across
    QString rotation = "Round-robin";   // Round-robin / Random
};

// Everything needed to issue one request. Shared by the single endpoint,
// the Postman-style "Send", and each route in a multi-endpoint scenario.
struct RequestSpec {
    QString name;                          // human label (route name)
    QString method = "GET";
    QString url;
    QString bodyType = "JSON";             // None / JSON / Raw Text / Form URL-Encoded / Multipart Form / Binary File
    QString payload;                       // text body for JSON / Raw / Form
    QString filePath;                      // file for "Binary File" body
    QMap<QString, QString> formFields;     // text fields for "Multipart Form"
    QVector<FileAttachment> files;         // file parts for "Multipart Form"
    QMap<QString, QString> headers;        // per-request headers (merged with global)
    int weight = 1;                        // traffic share when used as a route
};

struct TestConfig {
    // Single-endpoint request definition.
    RequestSpec request;

    // Load profile.
    int threadCount = 8;
    int userCount = 50;
    int loadRate = 500;        // target req/s
    int duration = 60;         // seconds (0 = infinite)
    QString strategy = "Constant"; // Constant / Ramp-Up / Spike / Stress-to-Failure / Soak
    int rampUp = 0;            // seconds to reach full load (Ramp-Up / Spike)

    // Global headers/auth applied to every request and every route.
    QMap<QString, QString> headers;
    QString authType;
    QString authUser;
    QString authPass;
    QString authToken;

    // Optional multi-endpoint scenario. When non-empty the load generator
    // distributes traffic across these routes by weight.
    QVector<RequestSpec> routes;

    // Source-IP binding / virtual-network options.
    NetworkConfig network;
};

struct TestMetrics {
    double avgLatency = 0.0;
    double minLatency = 0.0;
    double maxLatency = 0.0;
    double p50Latency = 0.0;
    double p95Latency = 0.0;
    double p99Latency = 0.0;
    double throughput = 0.0;     // average req/s over the whole run
    double currentRps = 0.0;     // req/s in the last sampling window
    double errorRate = 0.0;
    int totalRequests = 0;
    int successRequests = 0;
    int failedRequests = 0;
    qint64 dataReceived = 0;     // bytes
    qint64 elapsedMs = 0;
};

// Result of a single Postman-style "Send" request.
struct SingleResponse {
    int statusCode = 0;
    qint64 latencyMs = 0;
    qint64 sizeBytes = 0;
    QString contentType;
    QString body;
    QString error;
    QList<QPair<QString, QString>> requestHeaders;   // headers we sent
    QList<QPair<QString, QString>> responseHeaders;  // headers the server returned
};

class TestService : public QObject {
    Q_OBJECT
public:
    explicit TestService(QObject *parent = nullptr);
    void start(const TestConfig &config);
    void stop();
    void sendSingleRequest(const TestConfig &config); // Postman-style one-shot
    bool isRunning() const { return m_running; }

signals:
    void metricsUpdated(const TestMetrics &metrics);
    void testFinished();
    void logMessage(const QString &message);
    void progressUpdated(int percentage);
    void singleResponseReceived(const SingleResponse &response);

private slots:
    void sendRequest();
    void updateMetrics();

private:
    // Builds and dispatches one request from a spec; returns the live reply
    // (or nullptr). Applies global headers + auth from m_config.
    QNetworkReply *dispatchSpec(const RequestSpec &spec);
    [[nodiscard]]QNetworkRequest buildRequest(const RequestSpec &spec) const;
    [[nodiscard]]QMap<QString, QString> collectHeaders(const RequestSpec &spec) const; // global + route + auth
    [[nodiscard]]const RequestSpec &pickRoute() const;        // weighted route selection
    [[nodiscard]]double effectiveRate() const;                // strategy-aware target req/s
    [[nodiscard]]QString nextSourceIp();                      // rotate across owned IPs
    void recordResult(qint64 latencyMs, qint64 bytes, bool ok);
    void abortInflight();

    QNetworkAccessManager *m_manager;
    TestConfig m_config;
    bool m_running = false;

    QTimer *m_requestTimer;
    QTimer *m_metricsTimer;
    QTimer *m_durationTimer;
    QElapsedTimer m_elapsedTimer;

    int m_currentInterval = 0;   // last applied request-timer interval (ms)
    int m_totalWeight = 0;       // cached sum of route weights
    int m_ipCursor = 0;          // round-robin index into network.sourceIps

    // Live requests we must abort on stop() so the server stops receiving the
    // queued backlog after the run ends.
    QSet<QNetworkReply *> m_inflight;
    QSet<QObject *> m_boundClients;

    int m_totalSent = 0;
    int m_totalFinished = 0;
    int m_successCount = 0;
    int m_errorCount = 0;
    int m_lastWindowFinished = 0;
    qint64 m_totalLatency = 0;
    qint64 m_minLatency = 0;
    qint64 m_maxLatency = 0;
    qint64 m_dataReceived = 0;
    QVector<qint64> m_latencies;

    void resetStats();
    static double percentile(const QVector<qint64> &sorted, double pct);
};

#endif // TESTSERVICE_H
