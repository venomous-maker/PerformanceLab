#include "testservice.h"
#include <QNetworkRequest>
#include <QUrl>
#include <QAuthenticator>
#include <algorithm>

TestService::TestService(QObject *parent)
    : QObject(parent), m_manager(new QNetworkAccessManager(this)) {

    m_requestTimer = new QTimer(this);
    m_metricsTimer = new QTimer(this);
    m_durationTimer = new QTimer(this);

    connect(m_requestTimer, &QTimer::timeout, this, &TestService::sendRequest);
    connect(m_metricsTimer, &QTimer::timeout, this, &TestService::updateMetrics);
    connect(m_durationTimer, &QTimer::timeout, this, &TestService::stop);
}

QNetworkRequest TestService::buildRequest(const TestConfig &config) const {
    QNetworkRequest request(QUrl(config.url));

    for (auto it = config.headers.begin(); it != config.headers.end(); ++it)
        request.setRawHeader(it.key().toUtf8(), it.value().toUtf8());

    if (config.authType == "Basic Auth") {
        const QString auth = config.authUser + ":" + config.authPass;
        request.setRawHeader("Authorization", "Basic " + auth.toUtf8().toBase64());
    } else if (config.authType == "Bearer Token") {
        request.setRawHeader("Authorization", "Bearer " + config.authToken.toUtf8());
    }
    return request;
}

QNetworkReply *TestService::dispatch(const QNetworkRequest &request, const QString &method, const QByteArray &body) {
    if (method == "GET")    return m_manager->get(request);
    if (method == "POST")   return m_manager->post(request, body);
    if (method == "PUT")    return m_manager->put(request, body);
    if (method == "DELETE") return m_manager->deleteResource(request);
    if (method == "PATCH")  return m_manager->sendCustomRequest(request, "PATCH", body);
    if (method == "HEAD")   return m_manager->head(request);
    return m_manager->get(request);
}

void TestService::start(const TestConfig &config) {
    if (m_running) return;

    m_config = config;
    resetStats();
    m_running = true;
    m_elapsedTimer.start();

    // Calculate interval based on load rate (requests per second)
    int interval = (m_config.loadRate > 0) ? (1000 / m_config.loadRate) : 100;
    if (interval < 1) interval = 1;

    m_requestTimer->start(interval);
    m_metricsTimer->start(1000); // Update metrics every second

    if (m_config.duration > 0)
        m_durationTimer->start(m_config.duration * 1000);

    emit logMessage(QString("▶ Test started: %1 %2  |  %3 users, %4 req/s target")
                        .arg(m_config.method, m_config.url)
                        .arg(m_config.userCount).arg(m_config.loadRate));
}

void TestService::stop() {
    if (!m_running) return;

    m_running = false;
    m_requestTimer->stop();
    m_metricsTimer->stop();
    m_durationTimer->stop();

    updateMetrics(); // emit a final sample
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

void TestService::sendRequest() {
    if (!m_running) return;

    QNetworkRequest request = buildRequest(m_config);
    const QByteArray body = m_config.payload.toUtf8();

    QElapsedTimer latencyTimer;
    latencyTimer.start();

    QNetworkReply *reply = dispatch(request, m_config.method, body);
    if (!reply) {
        return;
    }

    m_totalSent++;
    connect(reply, &QNetworkReply::finished, [this, reply, latencyTimer]() {
        const qint64 ms = latencyTimer.elapsed();
        m_totalLatency += ms;
        m_latencies.append(ms);
        if (m_minLatency == 0 || ms < m_minLatency) m_minLatency = ms;
        if (ms > m_maxLatency) m_maxLatency = ms;
        m_dataReceived += reply->bytesAvailable();
        onReplyFinished(reply);
        reply->deleteLater();
    });
}

void TestService::onReplyFinished(QNetworkReply *reply) {
    m_totalFinished++;
    if (reply->error() == QNetworkReply::NoError)
        m_successCount++;
    else
        m_errorCount++;
}

void TestService::sendSingleRequest(const TestConfig &config) {
    QNetworkRequest request = buildRequest(config);
    const QByteArray body = config.payload.toUtf8();

    QElapsedTimer timer;
    timer.start();

    emit logMessage(QString("→ Sending %1 %2").arg(config.method, config.url));

    QNetworkReply *reply = dispatch(request, config.method, body);
    if (!reply) {
        return;
    }

    connect(reply, &QNetworkReply::finished, [this, reply, timer]() {
        SingleResponse resp;
        resp.latencyMs = timer.elapsed();
        resp.statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        resp.contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString();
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
        const int idx = qMin(sorted.size() - 1, static_cast<int>(sorted.size() * 0.95));
        m.p95Latency = sorted.at(qMax(0, idx));
    }

    const double elapsedSecs = m.elapsedMs / 1000.0;
    m.throughput = (elapsedSecs > 0) ? (m_totalFinished / elapsedSecs) : 0;
    m.currentRps = m_totalFinished - m_lastWindowFinished; // ~1s sampling window
    m_lastWindowFinished = m_totalFinished;

    emit metricsUpdated(m);

    if (m_config.duration > 0) {
        const int progress = static_cast<int>((m.elapsedMs / (m_config.duration * 1000.0)) * 100);
        emit progressUpdated(qMin(progress, 100));
    }
}
