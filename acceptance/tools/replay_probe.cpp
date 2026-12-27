// 仅在全新测试目录中运行 B 的原有服务，不打开串口或用户库。
#include "services/monitoring_service.h"
#include "services/monitoring_analytics.h"
#include "storage/storage_repository.h"
#include "storage/storage_paths.h"
#include <QGuiApplication>
#include <QDateTime>
#include <QDir>
#include <QJsonDocument>
#include <QDebug>
#include <cstdio>

using namespace pulselab;
using namespace pulselab::services;
using namespace pulselab::storage;

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() != 5 || (args[4] != "full" && args[4] != "stop")) return 2;
    const int hz = args[1].toInt();
    if ((hz != 50 && hz != 100) || !QDir().mkdir(args[3])) return 2;
    auto paths = StorageLocations::fromRoot(args[3]);
    StorageError se;
    auto db = Database::open(paths, &se);
    if (!db) { qWarning() << se.message; return 3; }
    StorageRepository repo(*db);
    MonitorRequest req;
    const auto now = QDateTime::currentMSecsSinceEpoch();
    req.subject.alias = "A06";
    req.subject.createdAtUtcMs = req.subject.updatedAtUtcMs = now;
    req.subject.id = repo.insertSubject(req.subject, &se);
    if (req.subject.id < 1) { qWarning() << se.message; return 3; }
    req.device.deviceCode = "SIM-AIR006";
    req.device.displayName = "AIR-06";
    req.device.createdAtUtcMs = req.device.updatedAtUtcMs = now;
    req.device.id = repo.insertDevice(req.device, &se);
    if (req.device.id < 1) { qWarning() << se.message; return 3; }
    req.config.samplingRateHz = hz;
    ConfigSnapshot config;
    config.createdAtUtcMs = now;
    config.samplingRateHz = hz;
    config.hrWindowMs = req.config.hrWindowMs;
    config.filterMethod = domain::filterMethodKey(req.config.filterMethod);
    config.filterParamsJson = QString::fromUtf8(QJsonDocument(domain::filterParamsJson(req.config)).toJson());
    config.hrParamsJson = QString::fromUtf8(QJsonDocument(domain::heartRateParamsJson(req.config)).toJson());
    req.configSnapshotId = repo.insertNextConfigSnapshot(config, nullptr, &se);
    if (req.configSnapshotId < 1) { qWarning() << se.message; return 3; }
    req.replayPath = args[2];
    AlertService alerts(*db);
    AlertRule rule;
    QString error;
    // 让周期对照触发教学低值告警，避免关闭规则掩盖误报。
    if (!alerts.saveRule(65, 120, 1000, 5000, true, "SIMULATED", &rule, &error)) {
        qWarning() << error; return 4;
    }
    MonitoringService service(*db);
    if (!service.startMonitoring(req, &error)) { qWarning() << error; return 5; }
    if (args[4] == "stop" && !service.wait(2000)) service.requestStop();
    int ticks = 0, stale = 0;
    while (!service.wait(100)) {
        const auto view = service.snapshot();
        if (view.samplesReceived == 140 * hz - 1 && view.heartRateBpm) ++stale;
        if (++ticks % 200 == 0) qInfo() << "样本" << view.samplesReceived << view.message;
        if (ticks >= 2000) { service.requestStop(); service.wait(); return 6; }
    }
    auto view = service.snapshot();
    qInfo() << view.state << view.message << "原码、滤波、结果、缺口、告警、断流保留读数轮次"
            << view.rawPersisted << view.filteredPersisted << view.resultsPersisted
            << view.gapsDetected << view.alertsTriggered << stale;
    fprintf(stdout, "状态=%s 原码=%lld 滤波=%lld 结果=%lld 缺口=%lld 告警=%lld 断流保留轮次=%d\n",
            qPrintable(view.state), view.rawPersisted, view.filteredPersisted, view.resultsPersisted,
            view.gapsDetected, view.alertsTriggered, stale);
    if (view.state == "ERROR") return 7;
    if (args[4] == "stop") return 0;
    HistoryFilter filter;
    filter.fromUtcMs = now - 1000;
    filter.toUtcMs = QDateTime::currentMSecsSinceEpoch() + 1000;
    filter.sessionId = view.sessionId;
    auto items = alerts.list(AlertStatusFilter::Any, filter.fromUtcMs, filter.toUtcMs,
                             "SIMULATED", view.sessionId, &error);
    bool ok = !items.isEmpty();
    if (ok) {
        auto id = items.first().record.alert.id;
        auto at = QDateTime::currentMSecsSinceEpoch();
        ok = alerts.acknowledge(id, "A06", "合成对照", at, &error)
             && !alerts.acknowledge(id, "A06", "重复确认", at, &error);
        qInfo() << "确认和拒绝重复确认" << ok << error;
    }
    HistorySummary summary;
    if (!HistoryService(*db).query(filter, &summary, &error)) { qWarning() << error; return 8; }
    qInfo() << "历史总数、有效、无效、均值、缺口" << summary.totalCount << summary.validCount
            << summary.invalidCount << summary.averageBpm << summary.gapCount;
    for (auto format : {"CSV", "PDF"}) {
        QString path;
        if (!ReportService(*db).exportReport(filter, format, "UTC", paths.exportDir, "A06", &path, &error)) {
            qWarning() << error; ok = false;
        } else qInfo() << format << path;
    }
    return ok && view.state == "COMPLETED" && view.rawPersisted == 160*hz-1
        && view.filteredPersisted == view.rawPersisted && view.gapsDetected == 2
        && summary.totalCount == view.resultsPersisted && summary.gapCount == 2
        && stale <= 5 ? 0 : 9;
}
