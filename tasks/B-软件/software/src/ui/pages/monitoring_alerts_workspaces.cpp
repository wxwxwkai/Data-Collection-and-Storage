#include "ui/pages/workspaces.h"

#include "services/acquisition_service.h"
#include "services/monitoring_analytics.h"
#include "services/monitoring_service.h"
#include "services/subject_device_service.h"
#include "ui/theme.h"
#include "ui/widgets/page_header.h"
#include "ui/widgets/ui_kit.h"

#include <QComboBox>
#include <QDateTime>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace pulselab::ui {
namespace {

void prepareField(QWidget *widget)
{
    widget->setProperty("workspaceField", true);
    widget->setProperty("connectionField", true);
}

QString monitoringStateText(const QString &state)
{
    if (state == QStringLiteral("RUNNING")) return QStringLiteral("采集中 · SIMULATED");
    if (state == QStringLiteral("PAUSED")) return QStringLiteral("已暂停 · SIMULATED");
    if (state == QStringLiteral("STARTING")) return QStringLiteral("正在启动 · SIMULATED");
    if (state == QStringLiteral("COMPLETED")) return QStringLiteral("回放完成 · SIMULATED");
    if (state == QStringLiteral("ABORTED") || state == QStringLiteral("ERROR")) return QStringLiteral("采集中止");
    if (state == QStringLiteral("STOPPED")) return QStringLiteral("已停止");
    return QStringLiteral("等待测量");
}

class MonitorWave final : public QWidget {
public:
    explicit MonitorWave(QWidget *parent = nullptr) : QWidget(parent)
    {
        setMinimumHeight(260);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    void setPoints(const QVector<services::MonitorPoint> &points)
    {
        m_points = points;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        QLinearGradient background(0, 0, width(), height());
        background.setColorAt(0, QColor(QStringLiteral("#0D2C45")));
        background.setColorAt(1, QColor(QStringLiteral("#0A465C")));
        p.setPen(Qt::NoPen);
        p.setBrush(background);
        p.drawRoundedRect(rect(), 16, 16);
        const QRectF plot = QRectF(rect()).adjusted(22, 50, -20, -38);
        p.setFont(QFont(QStringLiteral("Microsoft YaHei UI"), 9));
        p.setPen(QColor(QStringLiteral("#C8E0ED")));
        p.drawText(QRectF(22, 14, width() - 44, 22), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("PPG 实时波形 · SIMULATED · 仅合成数据"));
        auto legend = [&](int x, const QString &name, const QColor &color) {
            p.setPen(QPen(color, 2));
            p.drawLine(x, 35, x + 20, 35);
            p.setPen(QColor(QStringLiteral("#C8E0ED")));
            p.drawText(x + 27, 39, name);
        };
        legend(qMax(250, width() - 290), QStringLiteral("原始 ADC"), QColor(QStringLiteral("#8FB7FF")));
        legend(qMax(360, width() - 150), QStringLiteral("滤波后"), QColor(QStringLiteral("#4DE3D3")));
        p.setPen(QPen(QColor(155, 217, 236, 32), 1));
        for (int i = 0; i <= 4; ++i) {
            const qreal yy = plot.top() + plot.height() * i / 4.0;
            p.drawLine(QPointF(plot.left(), yy), QPointF(plot.right(), yy));
        }
        for (int i = 0; i <= 9; ++i) {
            const qreal xx = plot.left() + plot.width() * i / 9.0;
            p.drawLine(QPointF(xx, plot.top()), QPointF(xx, plot.bottom()));
        }
        p.setPen(QColor(QStringLiteral("#8FB9CC")));
        p.drawText(QRectF(22, height() - 28, width() - 44, 20), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("RAW ADC 0–4095 · 环形显示缓存 · 教学参考，不作诊断"));
        if (m_points.size() < 2) {
            p.setPen(QColor(QStringLiteral("#C5DDE9")));
            p.setFont(QFont(QStringLiteral("Microsoft YaHei UI"), 12, QFont::DemiBold));
            p.drawText(plot, Qt::AlignCenter,
                       QStringLiteral("等待实时采样\n开始监测后，合成原始波形与滤波波形将同步显示"));
            return;
        }
        double lo = 4095.0;
        double hi = 0.0;
        for (const auto &point : m_points) {
            lo = qMin(lo, qMin(point.rawAdc, point.filteredAdc));
            hi = qMax(hi, qMax(point.rawAdc, point.filteredAdc));
        }
        if (hi - lo < 20.0) {
            lo -= 10.0;
            hi += 10.0;
        }
        const double margin = (hi - lo) * 0.07;
        lo -= margin;
        hi += margin;
        auto drawCurve = [&](bool filtered, const QColor &color, qreal widthPx) {
            QPainterPath path;
            for (int i = 0; i < m_points.size(); ++i) {
                const double value = filtered ? m_points.at(i).filteredAdc : m_points.at(i).rawAdc;
                const qreal x = plot.left() + plot.width() * i / qMax(1, m_points.size() - 1);
                const qreal y = plot.bottom() - (value - lo) / (hi - lo) * plot.height();
                if (i == 0) path.moveTo(x, y);
                else path.lineTo(x, y);
            }
            p.setPen(QPen(color, widthPx));
            p.drawPath(path);
        };
        drawCurve(false, QColor(143, 183, 255, 135), 1.35);
        drawCurve(true, QColor(QStringLiteral("#4DE3D3")), 2.3);
    }

private:
    QVector<services::MonitorPoint> m_points;
};

} // namespace

struct MonitoringWorkspace::Impl {
    services::MonitoringService *monitoring = nullptr;
    services::AcquisitionService *acquisition = nullptr;
    services::AlertService *alerts = nullptr;
    services::SubjectDeviceService *directory = nullptr;
    QVector<storage::Subject> subjects;
    QVector<storage::Device> devices;
    QComboBox *subjectCombo = nullptr;
    QComboBox *deviceCombo = nullptr;
    QComboBox *scenarioCombo = nullptr;
    QSpinBox *seedSpin = nullptr;
    QPushButton *startButton = nullptr;
    QPushButton *pauseButton = nullptr;
    QPushButton *stopButton = nullptr;
    QLabel *statePill = nullptr;
    QLabel *bpmLabel = nullptr;
    QLabel *qualityLabel = nullptr;
    QLabel *messageLabel = nullptr;
    QLabel *configLabel = nullptr;
    QLabel *ruleLabel = nullptr;
    QLabel *countersLabel = nullptr;
    MonitorWave *wave = nullptr;
    QTimer *timer = nullptr;
    QString previousState = QStringLiteral("IDLE");

    void refreshDirectory()
    {
        const qint64 oldSubject = subjectCombo->currentData().toLongLong();
        const qint64 oldDevice = deviceCombo->currentData().toLongLong();
        subjects.clear();
        devices.clear();
        for (const storage::Subject &subject : directory->subjects())
            if (subject.isActive) subjects.append(subject);
        for (const storage::Device &device : directory->devices())
            if (device.isActive && device.origin == QStringLiteral("SIMULATED")) devices.append(device);
        subjectCombo->clear();
        for (const storage::Subject &subject : subjects) subjectCombo->addItem(subject.alias, subject.id);
        deviceCombo->clear();
        for (const storage::Device &device : devices) deviceCombo->addItem(device.displayName, device.id);
        const int si = subjectCombo->findData(oldSubject);
        subjectCombo->setCurrentIndex(si >= 0 ? si : (subjectCombo->count() ? 0 : -1));
        const int di = deviceCombo->findData(oldDevice);
        deviceCombo->setCurrentIndex(di >= 0 ? di : (deviceCombo->count() ? 0 : -1));
    }

    void refreshConfigHint()
    {
        QString error;
        const auto loaded = acquisition->latestConfig(&error);
        if (!loaded) {
            configLabel->setText(QStringLiteral("尚无已保存配置：请先到“连接与校准”保存一个配置版本。"));
        } else {
            const domain::AcquisitionConfig &c = loaded->config;
            configLabel->setText(QStringLiteral("配置快照 v%1 · %2 Hz · %3 · %4 ms 窗口 · 心率 %5–%6 bpm%7")
                                     .arg(loaded->snapshot.versionNo)
                                     .arg(c.samplingRateHz)
                                     .arg(domain::filterMethodLabel(c.filterMethod))
                                     .arg(c.hrWindowMs)
                                     .arg(c.hrLowerBpm).arg(c.hrUpperBpm)
                                     .arg(c.filterMethod == domain::FilterMethod::MovingAverage
                                              ? QStringLiteral(" · %1 点均值").arg(c.filterWindowSamples)
                                              : (c.filterMethod == domain::FilterMethod::MovingMedian
                                                      ? QStringLiteral(" · %1 点中值").arg(c.filterWindowSamples) : QString())));
        }
        QString ruleError;
        const auto rule = alerts->latestRule(&ruleError);
        if (!rule) ruleLabel->setText(QStringLiteral("暂无已保存告警规则；心率与结果仍会保存，但不会触发告警。"));
        else if (!rule->enabled) ruleLabel->setText(QStringLiteral("告警规则 v%1 已停用，本次不触发告警。").arg(rule->versionNo));
        else ruleLabel->setText(QStringLiteral("告警规则 v%1 · 低 %2 / 高 %3 bpm · 需持续 %4 s · 冷却 %5 s")
                                    .arg(rule->versionNo).arg(rule->lowerBpm, 0, 'f', 0).arg(rule->upperBpm, 0, 'f', 0)
                                    .arg(rule->minDurationMs / 1000.0, 0, 'f', 1).arg(rule->cooldownMs / 1000));
    }

    void refreshControls(const QString &state)
    {
        const bool active = state == QStringLiteral("RUNNING") || state == QStringLiteral("PAUSED")
            || state == QStringLiteral("STARTING");
        startButton->setEnabled(!active && !monitoring->monitoringActive());
        pauseButton->setEnabled(active && state != QStringLiteral("STARTING"));
        pauseButton->setText(state == QStringLiteral("PAUSED") ? QStringLiteral("继续采集") : QStringLiteral("暂停采集"));
        stopButton->setEnabled(active);
        const bool editable = !active;
        subjectCombo->setEnabled(editable);
        deviceCombo->setEnabled(editable);
        scenarioCombo->setEnabled(editable);
        seedSpin->setEnabled(editable);
    }

    void poll()
    {
        const services::MonitorSnapshot snap = monitoring->snapshot();
        if (snap.state != previousState) {
            previousState = snap.state;
            refreshControls(snap.state);
            refreshConfigHint();
        }
        statePill->setText(monitoringStateText(snap.state));
        bpmLabel->setText(snap.heartRateBpm ? QString::number(*snap.heartRateBpm, 'f', 0) : QStringLiteral("--"));
        if (snap.qualityScore)
            qualityLabel->setText(QStringLiteral("信号质量 %1% · %2").arg(*snap.qualityScore, 0, 'f', 0).arg(snap.qualityGrade));
        else qualityLabel->setText(QStringLiteral("信号质量 · --"));
        countersLabel->setText(QStringLiteral("会话 #%1 · 原始入库 %2 · 滤波入库 %3 · 处理结果 %4 · 告警 %5")
                                   .arg(snap.sessionId >= 0 ? QString::number(snap.sessionId) : QStringLiteral("--"))
                                   .arg(snap.rawPersisted).arg(snap.filteredPersisted).arg(snap.resultsPersisted).arg(snap.alertsTriggered));
        QString status = snap.message;
        if (!snap.heartRateStatus.isEmpty() && snap.state != QStringLiteral("IDLE")
            && snap.state != QStringLiteral("STOPPED") && snap.heartRateStatus != QStringLiteral("OK")
            && snap.heartRateStatus != QStringLiteral("VALID")) {
            status = snap.message + QStringLiteral(" · 心率状态：") + snap.heartRateStatus;
        }
        if (!snap.alertNotice.isEmpty()) status += QStringLiteral(" · ") + snap.alertNotice;
        if (snap.state == QStringLiteral("STOPPED") || snap.state == QStringLiteral("ABORTED")) {
            if (!snap.alertNotice.isEmpty()) status += QStringLiteral(" · ") + snap.alertNotice;
        }
        messageLabel->setText(status.isEmpty() ? QStringLiteral("等待开始。所有波形、心率与质量仅为教学模拟结果。") : status);
        wave->setPoints(snap.recentPoints);
    }
};

MonitoringWorkspace::MonitoringWorkspace(services::MonitoringService &monitoring,
                                         services::AcquisitionService &acquisition,
                                         services::AlertService &alerts,
                                         services::SubjectDeviceService &directory,
                                         QWidget *parent)
    : PreviewPage(QStringLiteral("page_monitoring"), parent)
    , m_impl(std::make_unique<Impl>())
{
    m_impl->monitoring = &monitoring;
    m_impl->acquisition = &acquisition;
    m_impl->alerts = &alerts;
    m_impl->directory = &directory;
    auto *header = new PageHeader(
        QStringLiteral("实时脉搏监测"),
        QStringLiteral("合成源 → 原始入库 → 滤波与心率计算 → 质量评估与告警留痕"),
        this, QStringLiteral("步骤 07 · 实时入库"));
    m_impl->startButton = makeButton(QStringLiteral("开始监测"), QStringLiteral("primary"), QStringLiteral("play"), this);
    m_impl->startButton->setObjectName(QStringLiteral("monitoringStartButton"));
    m_impl->pauseButton = makeButton(QStringLiteral("暂停采集"), QStringLiteral("secondary"), QString(), this);
    m_impl->pauseButton->setObjectName(QStringLiteral("monitoringPauseButton"));
    m_impl->stopButton = makeButton(QStringLiteral("结束监测"), QStringLiteral("ghost"), QStringLiteral("stop"), this);
    m_impl->stopButton->setObjectName(QStringLiteral("monitoringStopButton"));
    header->addAction(m_impl->startButton);
    header->addAction(m_impl->pauseButton);
    header->addAction(m_impl->stopButton);
    contentLayout()->addWidget(header);

    auto *columns = new QHBoxLayout;
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(18);
    auto *left = new QVBoxLayout;
    left->setSpacing(15);

    auto *summary = makeCard(QStringLiteral("softBlueCard"), this);
    auto *summaryLayout = new QVBoxLayout(summary);
    summaryLayout->setContentsMargins(22, 16, 22, 16);
    summaryLayout->setSpacing(5);
    auto *top = new QHBoxLayout;
    top->addWidget(makeLabel(QStringLiteral("实时心率与信号质量"), QStringLiteral("cardTitle"), summary));
    top->addStretch();
    m_impl->statePill = makePill(QStringLiteral("等待测量"), QStringLiteral("neutral"), summary);
    top->addWidget(m_impl->statePill);
    summaryLayout->addLayout(top);
    auto *heartRow = new QHBoxLayout;
    heartRow->setSpacing(10);
    m_impl->bpmLabel = makeLabel(QStringLiteral("--"), QStringLiteral("monitorHeroValue"), summary);
    m_impl->bpmLabel->setObjectName(QStringLiteral("monitoringBpmLabel"));
    heartRow->addWidget(m_impl->bpmLabel);
    auto *unit = new QLabel(QStringLiteral("bpm"), summary);
    unit->setProperty("role", QStringLiteral("cardTitle"));
    heartRow->addWidget(unit, 0, Qt::AlignBottom);
    heartRow->addStretch();
    m_impl->qualityLabel = makeLabel(QStringLiteral("信号质量 · --"), QStringLiteral("bodyDark"), summary);
    heartRow->addWidget(m_impl->qualityLabel, 0, Qt::AlignVCenter);
    summaryLayout->addLayout(heartRow);
    m_impl->messageLabel = makeLabel(QStringLiteral("等待开始。所有波形、心率与质量仅为教学模拟结果。"),
                                     QStringLiteral("muted"), summary);
    m_impl->messageLabel->setWordWrap(true);
    m_impl->messageLabel->setMinimumHeight(36);
    summaryLayout->addWidget(m_impl->messageLabel);
    m_impl->countersLabel = makeLabel(QStringLiteral("会话 -- · 原始入库 0 · 滤波入库 0 · 处理结果 0 · 告警 0"),
                                     QStringLiteral("muted"), summary);
    m_impl->countersLabel->setObjectName(QStringLiteral("monitoringCountersLabel"));
    summaryLayout->addWidget(m_impl->countersLabel);
    left->addWidget(summary);

    auto *waveCard = makeCard(QStringLiteral("card"), this);
    auto *waveLayout = new QVBoxLayout(waveCard);
    waveLayout->setContentsMargins(12, 12, 12, 12);
    m_impl->wave = new MonitorWave(waveCard);
    waveLayout->addWidget(m_impl->wave);
    left->addWidget(waveCard, 1);
    columns->addLayout(left, 7);

    auto *right = new QVBoxLayout;
    right->setSpacing(15);
    auto *setup = makeCard(QStringLiteral("card"), this);
    auto *setupLayout = new QVBoxLayout(setup);
    setupLayout->setContentsMargins(20, 17, 20, 17);
    setupLayout->setSpacing(8);
    setupLayout->addWidget(makeLabel(QStringLiteral("本次采集设置"), QStringLiteral("cardTitle"), setup));
    auto *form = new QFormLayout;
    form->setContentsMargins(0, 0, 0, 0);
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(8);
    m_impl->subjectCombo = new QComboBox(setup);
    m_impl->deviceCombo = new QComboBox(setup);
    m_impl->scenarioCombo = new QComboBox(setup);
    m_impl->seedSpin = new QSpinBox(setup);
    prepareField(m_impl->subjectCombo);
    prepareField(m_impl->deviceCombo);
    prepareField(m_impl->scenarioCombo);
    prepareField(m_impl->seedSpin);
    m_impl->subjectCombo->setObjectName(QStringLiteral("monitoringSubjectCombo"));
    m_impl->deviceCombo->setObjectName(QStringLiteral("monitoringDeviceCombo"));
    m_impl->scenarioCombo->setObjectName(QStringLiteral("monitoringScenarioCombo"));
    m_impl->scenarioCombo->addItem(QStringLiteral("正常静息 · 约 72 bpm"), QStringLiteral("NORMAL_REST"));
    m_impl->scenarioCombo->addItem(QStringLiteral("心率偏快 · 约 112 bpm"), QStringLiteral("NORMAL_FAST"));
    m_impl->scenarioCombo->addItem(QStringLiteral("接触不良"), QStringLiteral("POOR_CONTACT"));
    m_impl->scenarioCombo->addItem(QStringLiteral("明显噪声"), QStringLiteral("NOISY"));
    m_impl->scenarioCombo->addItem(QStringLiteral("无信号"), QStringLiteral("NO_SIGNAL"));
    m_impl->scenarioCombo->addItem(QStringLiteral("周期缺段"), QStringLiteral("DROPOUTS"));
    m_impl->seedSpin->setRange(1, 2147483647);
    m_impl->seedSpin->setValue(20261225);
    form->addRow(makeLabel(QStringLiteral("受测者（教学假名）"), QStringLiteral("muted"), setup), m_impl->subjectCombo);
    form->addRow(makeLabel(QStringLiteral("模拟设备"), QStringLiteral("muted"), setup), m_impl->deviceCombo);
    form->addRow(makeLabel(QStringLiteral("模拟场景"), QStringLiteral("muted"), setup), m_impl->scenarioCombo);
    form->addRow(makeLabel(QStringLiteral("随机种子"), QStringLiteral("muted"), setup), m_impl->seedSpin);
    setupLayout->addLayout(form);
    m_impl->configLabel = makeLabel(QString(), QStringLiteral("muted"), setup);
    m_impl->configLabel->setWordWrap(true);
    m_impl->configLabel->setObjectName(QStringLiteral("monitoringConfigHint"));
    setupLayout->addWidget(m_impl->configLabel);
    m_impl->ruleLabel = makeLabel(QString(), QStringLiteral("muted"), setup);
    m_impl->ruleLabel->setWordWrap(true);
    m_impl->ruleLabel->setObjectName(QStringLiteral("monitoringRuleHint"));
    setupLayout->addWidget(m_impl->ruleLabel);
    auto *notice = makeCard(QStringLiteral("softWarmCard"), setup);
    auto *noticeLayout = new QVBoxLayout(notice);
    noticeLayout->setContentsMargins(11, 9, 11, 9);
    auto *note = makeLabel(QStringLiteral("仅使用 SIMULATED 合成数据，不访问串口、真实传感器或网络。暂停期间不产生样本；"
                                          "配置与规则版本在会话开始时固化，中途保存新版本只影响下一次。"),
                           QStringLiteral("bodyDark"), notice);
    note->setWordWrap(true);
    noticeLayout->addWidget(note);
    setupLayout->addWidget(notice);
    right->addWidget(setup);
    right->addStretch();
    columns->addLayout(right, 4);
    contentLayout()->addLayout(columns, 1);
    theme::addShadow(summary, 30, 8, 18);

    connect(m_impl->startButton, &QPushButton::clicked, this, [this] {
        Impl &d = *m_impl;
        if (d.monitoring->monitoringActive()) return;
        d.refreshDirectory();
        const int si = d.subjectCombo->currentIndex();
        const int di = d.deviceCombo->currentIndex();
        if (si < 0 || si >= d.subjects.size() || di < 0 || di >= d.devices.size()) {
            d.messageLabel->setText(QStringLiteral("请先在“受测者与设备管理”启用至少一位受测者和一台模拟设备。"));
            return;
        }
        QString error;
        const auto loaded = d.acquisition->latestConfig(&error);
        if (!loaded) {
            d.messageLabel->setText(QStringLiteral("无法开始：请先在“连接与校准”保存有效配置。 ") + error);
            return;
        }
        services::MonitorRequest request;
        request.subject = d.subjects.at(si);
        request.device = d.devices.at(di);
        request.config = loaded->config;
        request.configSnapshotId = loaded->snapshot.id;
        request.scenario = d.scenarioCombo->currentData().toString();
        request.seed = static_cast<quint32>(d.seedSpin->value());
        if (!d.monitoring->startMonitoring(request, &error)) {
            d.messageLabel->setText(QStringLiteral("无法开始：") + error);
            return;
        }
        d.previousState = QStringLiteral("FORCE");
        d.poll();
    });
    connect(m_impl->pauseButton, &QPushButton::clicked, this, [this] {
        const QString state = m_impl->monitoring->snapshot().state;
        if (state == QStringLiteral("PAUSED")) m_impl->monitoring->requestResume();
        else if (state == QStringLiteral("RUNNING")) m_impl->monitoring->requestPause();
    });
    connect(m_impl->stopButton, &QPushButton::clicked, this, [this] { m_impl->monitoring->requestStop(); });
    m_impl->timer = new QTimer(this);
    m_impl->timer->setInterval(120);
    connect(m_impl->timer, &QTimer::timeout, this, [this] { m_impl->poll(); });
    m_impl->timer->start();
    m_impl->refreshDirectory();
    m_impl->refreshConfigHint();
    m_impl->refreshControls(QStringLiteral("IDLE"));
}

MonitoringWorkspace::~MonitoringWorkspace() = default;

} // namespace pulselab::ui
