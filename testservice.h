#ifndef TESTSERVICE_H
#define TESTSERVICE_H

#include <QObject>
#include <QString>
#include <QMap>
#include <QVector>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QElapsedTimer>
#include <QTimer>
#include <QDateTime>

struct TestConfig {
    QString url;
    QString method;
    int threadCount = 8;
    int userCount = 50;
    int loadRate = 500;
    int duration = 60;
    QMap<QString, QString> headers;
    QString payload;
    QString authType;
    QString authUser;
    QString authPass;
    QString authToken;
};

struct TestMetrics {
    double avgLatency = 0.0;
    double minLatency = 0.0;
    double maxLatency = 0.0;
    double p95Latency = 0.0;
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
    void onReplyFinished(QNetworkReply *reply);
    void updateMetrics();

private:
    QNetworkRequest buildRequest(const TestConfig &config) const;
    QNetworkReply *dispatch(const QNetworkRequest &request, const QString &method, const QByteArray &body);

    QNetworkAccessManager *m_manager;
    TestConfig m_config;
    bool m_running = false;

    QTimer *m_requestTimer;
    QTimer *m_metricsTimer;
    QTimer *m_durationTimer;
    QElapsedTimer m_elapsedTimer;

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
};

#endif // TESTSERVICE_H
