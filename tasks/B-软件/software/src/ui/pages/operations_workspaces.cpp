#include "ui/pages/workspaces.h"

#include "services/monitoring_analytics.h"
#include "services/subject_device_service.h"
#include "ui/widgets/page_header.h"
#include "ui/widgets/ui_kit.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDateTimeEdit>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTimeZone>
#include <QVBoxLayout>

#include <algorithm>

namespace pulselab::ui {
namespace {

void field(QWidget *widget)
{
    widget->setProperty("workspaceField", true);
    widget->setProperty("connectionField", true);
}

QString localTime(qint64 ms, const QString &pattern = QStringLiteral("MM-dd HH:mm:ss"))
{
    return QDateTime::fromMSecsSinceEpoch(ms).toString(pattern);
}

QLabel *metricBox(const QString &caption, const QString &tone, QWidget *parent, QLabel **out)
{
    auto *box = makeCard(tone, parent);
    auto *layout = new QVBoxLayout(box);
    layout->setContentsMargins(17, 11, 17, 11);
    layout->setSpacing(3);
    layout->addWidget(makeLabel(caption, QStringLiteral("muted"), box));
    auto *value = makeLabel(QStringLiteral("--"), QStringLiteral("workspaceMetric"), box);
    layout->addWidget(value);
    *out = value;
    return nullptr;
}

QTableWidget *dataTable(const QStringList &headers, QWidget *parent)
{
    auto *table = new QTableWidget(0, headers.size(), parent);
    table->setProperty("workspaceTable", true);
    table->setHorizontalHeaderLabels(headers);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setShowGrid(false);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(42);
    table->horizontalHeader()->setStretchLastSection(true);
    table->horizontalHeader()->setHighlightSections(false);
    table->setFocusPolicy(Qt::NoFocus);
    return table;
}

QTableWidgetItem *cell(const QString &text)
{
    auto *item = new QTableWidgetItem(text);
    item->setToolTip(text);
    return item;
}

void fillTimeRange(QDateTimeEdit *from, QDateTimeEdit *to)
{
    const QDateTime now = QDateTime::currentDateTime();
    for (QDateTimeEdit *edit : {from, to}) {
        edit->setCalendarPopup(true);
        edit->setDisplayFormat(QStringLiteral("yyyy-MM-dd HH:mm"));
        edit->setMinimumDateTime(QDateTime(QDate(2020, 1, 1), QTime(0, 0)));
        edit->setMaximumDateTime(now.addYears(1));
        field(edit);
    }
    from->setDateTime(now.addDays(-1));
    to->setDateTime(now.addSecs(60));
}

class TrendPlot final : public QWidget {
public:
    explicit TrendPlot(QWidget *parent = nullptr) : QWidget(parent)
    {
        setMinimumHeight(235);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }
    void setData(const QVector<services::HistoryPoint> &points, qint64 bucketMs)
    {
        m_points = points;
        m_bucketMs = bucketMs;
        update();
    }
    void setMessage(const QString &message)
    {
        m_message = message;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.fillRect(rect(), QColor(QStringLiteral("#F8FBFF")));
        const QRectF plot = QRectF(rect()).adjusted(48, 20, -20, -34);
        p.setPen(QPen(QColor(QStringLiteral("#DDE9F4")), 1));
        for (int i = 0; i <= 4; ++i) {
            const qreal y = plot.top() + plot.height() * i / 4.0;
            p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        }
        p.setFont(QFont(QStringLiteral("Microsoft YaHei UI"), 9));
        p.setPen(QColor(QStringLiteral("#6B7F92")));
        if (m_points.isEmpty()) {
            p.setFont(QFont(QStringLiteral("Microsoft YaHei UI"), 11));
            p.drawText(plot, Qt::AlignCenter, m_message.isEmpty()
                           ? QStringLiteral("所选范围内暂无已落库的有效心率曲线") : m_message);
            return;
        }
        bool hasValidPoint = false;
        double lo = 0.0;
        double hi = 0.0;
        for (const auto &point : m_points) {
            if (point.validCount <= 0) continue;
            if (!hasValidPoint) {
                lo = point.minimumBpm;
                hi = point.maximumBpm;
                hasValidPoint = true;
            } else {
                lo = qMin(lo, point.minimumBpm);
                hi = qMax(hi, point.maximumBpm);
            }
        }
        if (!hasValidPoint) return;
        const double pad = qMax(5.0, (hi - lo) * 0.18);
        lo -= pad;
        hi += pad;
        p.drawText(QRectF(4, plot.top() - 6, 42, 20), Qt::AlignRight, QString::number(hi, 'f', 0));
        p.drawText(QRectF(4, plot.bottom() - 10, 42, 20), Qt::AlignRight, QString::number(lo, 'f', 0));
        const qreal step = qMax<qreal>(2.0, plot.width() / qMax(1, m_points.size() - 1));
        auto xAt = [&](int i) { return plot.left() + step * i; };
        auto yAt = [&](double bpm) { return plot.bottom() - (bpm - lo) / (hi - lo) * plot.height(); };
        p.setPen(QPen(QColor(QStringLiteral("#3D84FF")), 2.3));
        bool hasPrevious = false;
        qint64 previousStart = 0;
        for (int i = 0; i < m_points.size(); ++i) {
            const auto &point = m_points.at(i);
            if (point.validCount <= 0) {
                hasPrevious = false;
                continue;
            }
            const QPointF qp(xAt(i), yAt(point.averageBpm));
            if (hasPrevious && !point.gapCount && point.bucketStartUtcMs == previousStart + m_bucketMs) p.drawLine(m_last, qp);
            else p.drawEllipse(qp, 2.5, 2.5);
            m_last = qp;
            previousStart = point.bucketStartUtcMs;
            hasPrevious = !point.gapCount;
            p.setBrush(QColor(QStringLiteral("#26C9BC")));
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(xAt(i), yAt(point.maximumBpm)), 2.2, 2.2);
            p.drawEllipse(QPointF(xAt(i), yAt(point.minimumBpm)), 2.2, 2.2);
            p.setPen(QPen(QColor(QStringLiteral("#3D84FF")), 2.3));
            p.setBrush(Qt::NoBrush);
        }
        p.setPen(QColor(QStringLiteral("#6B7F92")));
        p.drawText(QRectF(plot.left(), height() - 25, plot.width(), 20), Qt::AlignLeft,
                   QStringLiteral("本地时间  %1").arg(localTime(m_points.first().bucketStartUtcMs, QStringLiteral("MM-dd HH:mm"))));
        p.drawText(QRectF(plot.left(), height() - 25, plot.width(), 20), Qt::AlignRight,
                   localTime(m_points.last().bucketStartUtcMs, QStringLiteral("MM-dd HH:mm")));
    }
private:
    QVector<services::HistoryPoint> m_points;
    qint64 m_bucketMs = 1000;
    QString m_message;
    QPointF m_last;
};

} // namespace

// ================================================================= Alerts ====

struct AlertsWorkspace::Impl {
    services::AlertService *alerts = nullptr;
    AlertsWorkspace *owner = nullptr;
    QString operatorLabel = QStringLiteral("教学操作者");
    QLabel *metricRules = nullptr;
    QLabel *metricPending = nullptr;
    QLabel *metricAck = nullptr;
    QComboBox *filter = nullptr;
    QTableWidget *table = nullptr;
    QLabel *message = nullptr;
    QDoubleSpinBox *lower = nullptr;
    QDoubleSpinBox *upper = nullptr;
    QSpinBox *duration = nullptr;
    QSpinBox *cooldown = nullptr;
    QCheckBox *enabled = nullptr;
    QLineEdit *ruleNote = nullptr;
    QLabel *ruleVersion = nullptr;
    QLabel *ruleMessage = nullptr;

    void loadRule()
    {
        QString error;
        const auto rule = alerts->latestRule(&error);
        if (!rule) {
            ruleVersion->setText(QStringLiteral("尚未保存教学规则"));
            lower->setValue(60.0);
            upper->setValue(120.0);
            duration->setValue(3);
            cooldown->setValue(30);
            enabled->setChecked(false);
            ruleNote->clear();
            return;
        }
        ruleVersion->setText(QStringLiteral("当前生效版本 v%1 · 保存后新增 v%2，旧版本不改写")
                                 .arg(rule->versionNo).arg(rule->versionNo + 1));
        lower->setValue(rule->lowerBpm);
        upper->setValue(rule->upperBpm);
        duration->setValue(static_cast<int>(rule->minDurationMs / 1000));
        cooldown->setValue(static_cast<int>(rule->cooldownMs / 1000));
        enabled->setChecked(rule->enabled);
        ruleNote->setText(rule->note);
    }

    void refresh()
    {
        const QDateTime now = QDateTime::currentDateTime();
        const qint64 to = now.addSecs(60).toMSecsSinceEpoch();
        const qint64 from = now.addDays(-30).toMSecsSinceEpoch();
        const auto latest = alerts->latestRule();
        metricRules->setText(latest ? QStringLiteral("v%1 · %2").arg(latest->versionNo)
                                     .arg(latest->enabled ? QStringLiteral("已启用") : QStringLiteral("已停用"))
                              : QStringLiteral("未配置"));
        const auto pending = alerts->list(storage::AlertStatusFilter::Unacknowledged, from, to);
        const auto acked = alerts->list(storage::AlertStatusFilter::Acknowledged, from, to);
        metricPending->setText(QStringLiteral("%1 条").arg(pending.size()));
        metricAck->setText(QStringLiteral("%1 条").arg(acked.size()));
        storage::AlertStatusFilter status = storage::AlertStatusFilter::Any;
        if (filter->currentIndex() == 1) status = storage::AlertStatusFilter::Unacknowledged;
        else if (filter->currentIndex() == 2) status = storage::AlertStatusFilter::Acknowledged;
        QString error;
        const QVector<services::AlertListItem> items = alerts->list(status, from, to, QString(), 0, &error);
        table->setRowCount(0);
        for (const auto &item : items) {
            const auto &alert = item.record.alert;
            const int row = table->rowCount();
            table->insertRow(row);
            table->setItem(row, 0, cell(localTime(alert.triggeredAtUtcMs)));
            table->setItem(row, 1, cell(QStringLiteral("%1\n%2").arg(item.subjectAlias, item.deviceName)));
            table->setItem(row, 2, cell(item.origin == QStringLiteral("SIMULATED") ? QStringLiteral("SIMULATED")
                                                                                 : QStringLiteral("REAL")));
            table->setItem(row, 3, cell(QStringLiteral("%1\n%2 bpm · 阈值 %3 · v%4")
                                             .arg(alert.alertKind == QStringLiteral("LOW_BPM") ? QStringLiteral("教学心动过缓提示") : QStringLiteral("教学心动过速提示"))
                                             .arg(alert.measuredBpm, 0, 'f', 1).arg(alert.thresholdBpm, 0, 'f', 1).arg(alert.ruleVersion)));
            table->setItem(row, 4, cell(alert.qualityGrade));
            if (item.record.acknowledgement) {
                const auto &ack = *item.record.acknowledgement;
                table->setItem(row, 5, cell(QStringLiteral("%1\n%2").arg(ack.acknowledgedBy, localTime(ack.acknowledgedAtUtcMs))));
            } else {
                table->setItem(row, 5, cell(QStringLiteral("待确认")));
                auto *confirm = makeButton(QStringLiteral("确认处理"), QStringLiteral("softBlue"), QString(), table);
                confirm->setObjectName(QStringLiteral("alertConfirmAction"));
                connect(confirm, &QPushButton::clicked, confirm, [this, id = alert.id] {
                    QDialog dialog(owner);
                    dialog.setObjectName(QStringLiteral("accountDialog"));
                    dialog.setWindowTitle(QStringLiteral("确认处理告警"));
                    dialog.setModal(true);
                    dialog.setMinimumWidth(520);
                    auto *lay = new QVBoxLayout(&dialog);
                    lay->setContentsMargins(28, 25, 28, 25);
                    lay->setSpacing(10);
                    auto *title = new QLabel(QStringLiteral("确认处理这条教学阈值提示"), &dialog);
                    title->setProperty("role", QStringLiteral("authDialogTitle"));
                    lay->addWidget(title);
                    auto *sub = new QLabel(QStringLiteral("确认只新增确认记录；触发时的实测值、质量、阈值与规则版本不会改变。"), &dialog);
                    sub->setWordWrap(true);
                    sub->setProperty("role", QStringLiteral("authDialogSubtitle"));
                    lay->addWidget(sub);
                    auto *whoLabel = new QLabel(QStringLiteral("确认人（教学标识）"), &dialog);
                    whoLabel->setProperty("role", QStringLiteral("authFieldLabel"));
                    lay->addWidget(whoLabel);
                    auto *who = new QLineEdit(operatorLabel, &dialog);
                    who->setObjectName(QStringLiteral("alertAcknowledgedByEdit"));
                    who->setMaxLength(64);
                    lay->addWidget(who);
                    auto *noteLabel = new QLabel(QStringLiteral("处理备注（可选）"), &dialog);
                    noteLabel->setProperty("role", QStringLiteral("authFieldLabel"));
                    lay->addWidget(noteLabel);
                    auto *note = new QLineEdit(&dialog);
                    note->setObjectName(QStringLiteral("alertAcknowledgedNoteEdit"));
                    note->setMaxLength(240);
                    note->setProperty("workspaceField", true);
                    note->setPlaceholderText(QStringLiteral("例如：已复测并检查探头接触"));
                    lay->addWidget(note);
                    auto *actions = new QHBoxLayout;
                    actions->addStretch();
                    auto *cancel = makeButton(QStringLiteral("取消"), QStringLiteral("ghost"), QString(), &dialog);
                    auto *ok = makeButton(QStringLiteral("确认已处理"), QStringLiteral("primary"), QString(), &dialog);
                    ok->setDefault(true);
                    actions->addWidget(cancel);
                    actions->addWidget(ok);
                    lay->addLayout(actions);
                    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
                    QObject::connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
                    if (dialog.exec() != QDialog::Accepted) return;
                    QString error;
                    if (alerts->acknowledge(id, who->text().trimmed(), note->text().trimmed(),
                                            QDateTime::currentMSecsSinceEpoch(), &error)) {
                        message->setText(QStringLiteral("已确认处理；原始触发记录保持不变。"));
                        refresh();
                    } else {
                        message->setText(QStringLiteral("确认失败：") + error);
                    }
                });
                table->setCellWidget(row, 5, confirm);
            }
            table->resizeRowToContents(row);
        }
        if (!error.isEmpty()) message->setText(QStringLiteral("读取告警失败：") + error);
    }
};

AlertsWorkspace::AlertsWorkspace(services::AlertService &alerts, QWidget *parent)
    : PreviewPage(QStringLiteral("page_alerts"), parent)
    , m_impl(std::make_unique<Impl>())
{
    m_impl->alerts = &alerts;
    m_impl->owner = this;
    auto *header = new PageHeader(QStringLiteral("异常告警"),
                                  QStringLiteral("教学阈值提示 · 仅有效心率触发 · 触发事实不可改写，确认记录独立追加"), this,
                                  QStringLiteral("步骤 08 · 告警留痕"));
    contentLayout()->addWidget(header);
    auto *metrics = new QHBoxLayout;
    metrics->setSpacing(16);
    QLabel *unused = nullptr;
    auto addMetric = [&](const QString &caption, const QString &tone, QLabel **target) {
        auto *box = makeCard(tone, this);
        auto *lay = new QVBoxLayout(box);
        lay->setContentsMargins(18, 10, 18, 10);
        lay->setSpacing(2);
        lay->addWidget(makeLabel(caption, QStringLiteral("muted"), box));
        *target = makeLabel(QStringLiteral("--"), QStringLiteral("workspaceMetric"), box);
        lay->addWidget(*target);
        metrics->addWidget(box, 1);
    };
    addMetric(QStringLiteral("本地教学规则"), QStringLiteral("softWarmCard"), &m_impl->metricRules);
    addMetric(QStringLiteral("近 30 天待确认"), QStringLiteral("softWarmCard"), &m_impl->metricPending);
    addMetric(QStringLiteral("近 30 天已确认"), QStringLiteral("softMintCard"), &m_impl->metricAck);
    contentLayout()->addLayout(metrics);
    Q_UNUSED(unused);

    auto *body = new QHBoxLayout;
    body->setSpacing(16);
    auto *records = makeCard(QStringLiteral("card"), this);
    auto *recordsLayout = new QVBoxLayout(records);
    recordsLayout->setContentsMargins(18, 15, 18, 15);
    recordsLayout->setSpacing(8);
    auto *recordsHead = new QHBoxLayout;
    recordsHead->addWidget(makeLabel(QStringLiteral("告警记录与确认"), QStringLiteral("cardTitle"), records));
    recordsHead->addStretch();
    recordsHead->addWidget(makeLabel(QStringLiteral("状态"), QStringLiteral("muted"), records));
    m_impl->filter = new QComboBox(records);
    field(m_impl->filter);
    m_impl->filter->addItems({QStringLiteral("全部"), QStringLiteral("待确认"), QStringLiteral("已确认")});
    m_impl->filter->setObjectName(QStringLiteral("alertStatusFilter"));
    recordsHead->addWidget(m_impl->filter);
    auto *refresh = makeButton(QStringLiteral("刷新"), QStringLiteral("softBlue"), QString(), records);
    refresh->setObjectName(QStringLiteral("alertRefreshButton"));
    recordsHead->addWidget(refresh);
    recordsLayout->addLayout(recordsHead);
    m_impl->table = dataTable({QStringLiteral("触发时间"), QStringLiteral("受测者 · 设备"),
                               QStringLiteral("来源"), QStringLiteral("类型 · 实测 / 阈值"),
                               QStringLiteral("质量"), QStringLiteral("确认记录 / 操作")}, records);
    m_impl->table->setObjectName(QStringLiteral("alertsTable"));
    m_impl->table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *alertColumns = m_impl->table->horizontalHeader();
    alertColumns->setSectionResizeMode(QHeaderView::Interactive);
    alertColumns->setSectionResizeMode(5, QHeaderView::Stretch);
    m_impl->table->setColumnWidth(0, 106);
    m_impl->table->setColumnWidth(1, 142);
    m_impl->table->setColumnWidth(2, 112);
    m_impl->table->setColumnWidth(3, 188);
    m_impl->table->setColumnWidth(4, 64);
    recordsLayout->addWidget(m_impl->table, 1);
    m_impl->message = makeLabel(QStringLiteral("本地规则离线判定；不配置或不足条件时不会产生告警，也不会把无信号当作心率异常。"),
                                QStringLiteral("muted"), records);
    m_impl->message->setWordWrap(true);
    m_impl->message->setObjectName(QStringLiteral("alertsMessage"));
    recordsLayout->addWidget(m_impl->message);
    body->addWidget(records, 8);

    auto *side = new QVBoxLayout;
    side->setSpacing(14);
    auto *editor = makeCard(QStringLiteral("card"), this);
    auto *editorLayout = new QVBoxLayout(editor);
    editorLayout->setContentsMargins(18, 15, 18, 15);
    editorLayout->setSpacing(7);
    editorLayout->addWidget(makeLabel(QStringLiteral("教学阈值规则"), QStringLiteral("cardTitle"), editor));
    m_impl->ruleVersion = makeLabel(QString(), QStringLiteral("muted"), editor);
    m_impl->ruleVersion->setWordWrap(true);
    editorLayout->addWidget(m_impl->ruleVersion);
    auto *form = new QFormLayout;
    form->setHorizontalSpacing(10);
    form->setVerticalSpacing(6);
    m_impl->lower = new QDoubleSpinBox(editor);
    m_impl->upper = new QDoubleSpinBox(editor);
    for (QDoubleSpinBox *spin : {m_impl->lower, m_impl->upper}) {
        spin->setRange(30.0, 240.0);
        spin->setDecimals(0);
        spin->setSuffix(QStringLiteral(" bpm"));
        field(spin);
    }
    m_impl->duration = new QSpinBox(editor);
    m_impl->duration->setRange(1, 600);
    m_impl->duration->setSuffix(QStringLiteral(" s"));
    m_impl->cooldown = new QSpinBox(editor);
    m_impl->cooldown->setRange(0, 3600);
    m_impl->cooldown->setSuffix(QStringLiteral(" s"));
    field(m_impl->duration);
    field(m_impl->cooldown);
    m_impl->enabled = new QCheckBox(QStringLiteral("启用此本地规则版本"), editor);
    m_impl->lower->setObjectName("alertLower");
    m_impl->upper->setObjectName("alertUpper");
    m_impl->duration->setObjectName("alertDuration");
    m_impl->enabled->setObjectName("alertEnabled");
    m_impl->ruleNote = new QLineEdit(editor);
    m_impl->ruleNote->setProperty("authField", true);
    m_impl->ruleNote->setProperty("workspaceField", true);
    m_impl->ruleNote->setMaxLength(120);
    m_impl->ruleNote->setPlaceholderText(QStringLiteral("例如：体育课静息观察教学阈值"));
    form->addRow(makeLabel(QStringLiteral("教学下限"), QStringLiteral("muted"), editor), m_impl->lower);
    form->addRow(makeLabel(QStringLiteral("教学上限"), QStringLiteral("muted"), editor), m_impl->upper);
    form->addRow(makeLabel(QStringLiteral("连续超限时长"), QStringLiteral("muted"), editor), m_impl->duration);
    form->addRow(makeLabel(QStringLiteral("重复提示冷却"), QStringLiteral("muted"), editor), m_impl->cooldown);
    form->addRow(makeLabel(QStringLiteral("版本备注"), QStringLiteral("muted"), editor), m_impl->ruleNote);
    editorLayout->addLayout(form);
    editorLayout->addWidget(m_impl->enabled);
    auto *save = makeButton(QStringLiteral("保存为新规则版本"), QStringLiteral("primary"), QString(), editor);
    save->setObjectName(QStringLiteral("alertSaveRuleButton"));
    editorLayout->addWidget(save);
    m_impl->ruleMessage = makeLabel(QStringLiteral("等于阈值不触发；仅严格越过阈值且持续达到时长后触发。每次保存追加新版本。"),
                                    QStringLiteral("muted"), editor);
    m_impl->ruleMessage->setWordWrap(true);
    m_impl->ruleMessage->setObjectName(QStringLiteral("alertRuleMessage"));
    editorLayout->addWidget(m_impl->ruleMessage);
    side->addWidget(editor);
    side->addStretch();
    body->addLayout(side, 4);
    contentLayout()->addLayout(body, 1);

    connect(m_impl->filter, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) { m_impl->refresh(); });
    connect(refresh, &QPushButton::clicked, this, [this] { m_impl->refresh(); });
    connect(save, &QPushButton::clicked, this, [this] {
        QString error;
        storage::AlertRule saved;
        const bool ok = m_impl->alerts->saveRule(m_impl->lower->value(), m_impl->upper->value(),
                                                 qint64(m_impl->duration->value()) * 1000,
                                                 qint64(m_impl->cooldown->value()) * 1000,
                                                 m_impl->enabled->isChecked(), m_impl->ruleNote->text().trimmed(),
                                                 &saved, &error);
        if (!ok) {
            m_impl->ruleMessage->setText(QStringLiteral("保存失败：") + error);
            return;
        }
        m_impl->ruleMessage->setText(QStringLiteral("已保存为规则 v%1。%2").arg(saved.versionNo)
                                         .arg(saved.enabled ? QStringLiteral("下一次新会话生效。") : QStringLiteral("此版本为停用状态。")));
        m_impl->loadRule();
        m_impl->refresh();
    });
    m_impl->loadRule();
    m_impl->refresh();
}

AlertsWorkspace::~AlertsWorkspace() = default;
void AlertsWorkspace::setOperatorLabel(const QString &label)
{
    if (!label.trimmed().isEmpty()) m_impl->operatorLabel = label.trimmed();
}

// ================================================================ History ====

struct HistoryWorkspace::Impl {
    services::HistoryService *history = nullptr;
    services::SubjectDeviceService *directory = nullptr;
    QDateTimeEdit *from = nullptr;
    QDateTimeEdit *to = nullptr;
    QComboBox *origin = nullptr;
    QComboBox *subject = nullptr;
    QComboBox *device = nullptr;
    QSpinBox *session = nullptr;
    QComboBox *bucket = nullptr;
    QLabel *metricCount = nullptr;
    QLabel *metricAvg = nullptr;
    QLabel *metricRange = nullptr;
    QLabel *metricQuality = nullptr;
    QLabel *gaps = nullptr;
    QLabel *message = nullptr;
    QLabel *condition = nullptr;
    TrendPlot *plot = nullptr;
    QTableWidget *details = nullptr;

    void reloadDirectory()
    {
        const qint64 oldSubject = subject->currentData().toLongLong();
        const qint64 oldDevice = device->currentData().toLongLong();
        subject->clear();
        subject->addItem(QStringLiteral("全部受测者"), qint64(0));
        for (const auto &item : directory->subjects()) subject->addItem(item.alias, item.id);
        device->clear();
        device->addItem(QStringLiteral("全部设备"), qint64(0));
        for (const auto &item : directory->devices())
            device->addItem(QStringLiteral("%1 · %2").arg(item.displayName, item.origin), item.id);
        const int si = subject->findData(oldSubject);
        subject->setCurrentIndex(si >= 0 ? si : 0);
        const int di = device->findData(oldDevice);
        device->setCurrentIndex(di >= 0 ? di : 0);
    }

    void query()
    {
        services::HistoryFilter filter;
        filter.fromUtcMs = from->dateTime().toMSecsSinceEpoch();
        filter.toUtcMs = to->dateTime().toMSecsSinceEpoch();
        filter.origin = origin->currentData().toString();
        filter.subjectId = subject->currentData().toLongLong();
        filter.deviceId = device->currentData().toLongLong();
        filter.sessionId = session->value();
        filter.bucketMs = bucket->currentData().toLongLong();
        filter.page = 1;
        filter.pageSize = 100;
        services::HistorySummary result;
        QString error;
        if (!history->query(filter, &result, &error)) {
            message->setText(QStringLiteral("查询失败：") + error);
            metricCount->setText(QStringLiteral("--"));
            metricAvg->setText(QStringLiteral("--"));
            metricRange->setText(QStringLiteral("--"));
            metricQuality->setText(QStringLiteral("--"));
            plot->setData({}, filter.bucketMs);
            details->setRowCount(0);
            gaps->setText(QStringLiteral("采集缺口：查询失败，暂时无法读取。"));
            return;
        }
        metricCount->setText(QStringLiteral("%1 有效 / %2 总结果").arg(result.validCount).arg(result.totalCount));
        metricAvg->setText(result.validCount > 0 ? QStringLiteral("%1 bpm").arg(result.averageBpm, 0, 'f', 1) : QStringLiteral("--"));
        metricRange->setText(result.validCount > 0 ? QStringLiteral("%1–%2 bpm").arg(result.minimumBpm, 0, 'f', 1).arg(result.maximumBpm, 0, 'f', 1) : QStringLiteral("--"));
        metricQuality->setText(result.totalCount > 0 ? QStringLiteral("%1 分 · 优%2 良%3 差%4")
                                 .arg(result.averageQuality, 0, 'f', 0).arg(result.goodCount).arg(result.fairCount).arg(result.poorCount)
                                                          : QStringLiteral("--"));
        plot->setData(result.points, filter.bucketMs);
        details->setRowCount(0);
        for (const auto &detail : result.details) {
            const int row = details->rowCount();
            details->insertRow(row);
            details->setItem(row, 0, cell(localTime(detail.computedAtUtcMs)));
            details->setItem(row, 1, cell(QStringLiteral("%1 · %2").arg(detail.subjectAlias, detail.deviceName)));
            details->setItem(row, 2, cell(detail.resultStatus == QStringLiteral("OK") ? QStringLiteral("有效") : QStringLiteral("无效")));
            details->setItem(row, 3, cell(detail.heartRateBpm ? QString::number(*detail.heartRateBpm, 'f', 1) : QStringLiteral("--")));
            details->setItem(row, 4, cell(detail.qualityScore ? QStringLiteral("%1 · %2").arg(*detail.qualityScore, 0, 'f', 0).arg(detail.qualityGrade)
                                                               : QStringLiteral("--")));
            details->setItem(row, 5, cell(QStringLiteral("#%1 · 快照 #%2 · %3").arg(detail.resultId).arg(detail.configSnapshotId).arg(detail.algorithmVersion)));
        }
        QString originText = filter.origin == QStringLiteral("SIMULATED") ? QStringLiteral("模拟数据 SIMULATED") : QStringLiteral("真实数据 REAL");
        condition->setText(QStringLiteral("查询口径：本地时间 %1 至 %2 · %3 · 分桶 %4 秒 · UTC 毫秒闭开区间 [%5, %6) · 仅统计已落库处理结果")
                               .arg(from->dateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")), to->dateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")),
                                     originText).arg(filter.bucketMs / 1000).arg(filter.fromUtcMs).arg(filter.toUtcMs));
        if (result.gaps.isEmpty()) {
            gaps->setText(QStringLiteral("采集缺口：所选范围内没有已持久化的缺口记录。"));
        } else {
            QStringList parts;
            const int shown = qMin(result.gaps.size(), 4);
            for (int i = 0; i < shown; ++i) {
                const auto &gap = result.gaps.at(i);
                const QString end = gap.endedAtUtcMs ? localTime(*gap.endedAtUtcMs)
                                                     : QStringLiteral("未闭合");
                const QString missing = gap.missingFromSeq
                    ? (gap.missingToSeq ? QStringLiteral("%1–%2").arg(*gap.missingFromSeq).arg(*gap.missingToSeq)
                                        : QString::number(*gap.missingFromSeq))
                    : QStringLiteral("未提供");
                const QString after = gap.afterSampleId
                    ? QStringLiteral("#%1").arg(*gap.afterSampleId) : QStringLiteral("未提供");
                parts << QStringLiteral("#%1 %2 · %3 → %4 · 缺序号 %5 · 关联前样本 %6 · %7")
                             .arg(gap.gapId).arg(gap.kind, localTime(gap.startedAtUtcMs), end, missing, after,
                                                  gap.detail.trimmed().isEmpty() ? QStringLiteral("无补充说明")
                                                                                 : gap.detail.trimmed());
            }
            QString text = QStringLiteral("采集缺口 %1 条（已持久化于 acquisition_gaps）：%2")
                               .arg(result.gaps.size()).arg(parts.join(QStringLiteral("；")));
            if (shown < result.gaps.size()) {
                text += QStringLiteral("；其余 %1 条请查看 CSV 或缩小查询范围。").arg(result.gaps.size() - shown);
            }
            gaps->setText(text);
        }
        message->setText(result.totalCount == 0
                             ? QStringLiteral("所选范围没有处理结果。缺失或无效心率不计入均值，也不补 0；需要有效窗口与结果落库后才能形成趋势。")
                             : QStringLiteral("已从 SQLite 已落库结果查询 · 分桶数 %1 · 当前显示最近 %2/%3 条明细 · 有效 %4 / 重算复核 %5")
                                   .arg(result.points.size()).arg(result.details.size()).arg(result.totalCount)
                                   .arg(result.validCount).arg(result.recountValid));
    }
};

HistoryWorkspace::HistoryWorkspace(services::HistoryService &history,
                                   services::SubjectDeviceService &directory,
                                   QWidget *parent)
    : PreviewPage(QStringLiteral("page_history"), parent)
    , m_impl(std::make_unique<Impl>())
{
    m_impl->history = &history;
    m_impl->directory = &directory;
    auto *header = new PageHeader(QStringLiteral("历史趋势分析"),
                                  QStringLiteral("按本地时间查询已保存的脉率结果 · UTC 存储与比较 · 来源隔离、缺失不补零"), this,
                                  QStringLiteral("步骤 10 · 趋势查询"));
    contentLayout()->addWidget(header);
    auto *filters = makeCard(QStringLiteral("card"), this);
    auto *flow = new QVBoxLayout(filters);
    flow->setContentsMargins(16, 12, 16, 12);
    flow->setSpacing(7);
    auto *row1 = new QHBoxLayout;
    row1->setSpacing(8);
    auto addCaption = [&](const QString &text) {
        auto *caption = makeLabel(text, QStringLiteral("muted"), filters);
        row1->addWidget(caption);
    };
    addCaption(QStringLiteral("开始"));
    m_impl->from = new QDateTimeEdit(filters);
    addCaption(QStringLiteral("结束"));
    m_impl->to = new QDateTimeEdit(filters);
    fillTimeRange(m_impl->from, m_impl->to);
    m_impl->from->setObjectName(QStringLiteral("historyFromEdit"));
    m_impl->to->setObjectName(QStringLiteral("historyToEdit"));
    row1->addWidget(m_impl->from);
    row1->addWidget(m_impl->to);
    connect(m_impl->to,&QDateTimeEdit::dateTimeChanged,this,[this]{
        if(m_impl->to->hasFocus())m_impl->to->setProperty("edited",true);
    });
    m_impl->origin = new QComboBox(filters);
    m_impl->origin->setObjectName("historyOrigin");
    m_impl->origin->addItem(QStringLiteral("模拟 SIMULATED"), QStringLiteral("SIMULATED"));
    m_impl->origin->addItem(QStringLiteral("实板 REAL"), QStringLiteral("REAL"));
    if(QCoreApplication::applicationName()=="PulseLabHardware")m_impl->origin->setCurrentIndex(1);
    field(m_impl->origin);
    row1->addWidget(m_impl->origin);
    row1->addStretch();
    auto *quick24 = makeButton(QStringLiteral("近24小时"), QStringLiteral("softBlue"), QString(), filters);
    auto *quick7 = makeButton(QStringLiteral("近7天"), QStringLiteral("softBlue"), QString(), filters);
    row1->addWidget(quick24);
    row1->addWidget(quick7);
    flow->addLayout(row1);
    auto *row2 = new QHBoxLayout;
    row2->setSpacing(8);
    m_impl->subject = new QComboBox(filters);
    m_impl->device = new QComboBox(filters);
    m_impl->session = new QSpinBox(filters);
    m_impl->session->setRange(0, 2147483647);
    m_impl->session->setSpecialValueText(QStringLiteral("全部会话"));
    m_impl->session->setToolTip(QStringLiteral("会话 ID；0 表示全部"));
    m_impl->bucket = new QComboBox(filters);
    m_impl->bucket->setObjectName(QStringLiteral("historyBucketCombo"));
    m_impl->bucket->addItem(QStringLiteral("1 秒桶"), qint64(1000));
    m_impl->bucket->addItem(QStringLiteral("5 秒桶"), qint64(5000));
    m_impl->bucket->addItem(QStringLiteral("10 秒桶"), qint64(10000));
    m_impl->bucket->addItem(QStringLiteral("1 分钟桶"), qint64(60000));
    m_impl->bucket->setCurrentIndex(3);
    for (QWidget *widget : {static_cast<QWidget *>(m_impl->subject), static_cast<QWidget *>(m_impl->device),
                            static_cast<QWidget *>(m_impl->session), static_cast<QWidget *>(m_impl->bucket)}) field(widget);
    auto *queryButton = makeButton(QStringLiteral("查询数据"), QStringLiteral("primary"), QString(), filters);
    queryButton->setObjectName(QStringLiteral("historyQueryButton"));
    row2->addWidget(m_impl->subject, 2);
    row2->addWidget(m_impl->device, 3);
    row2->addWidget(m_impl->session, 1);
    row2->addWidget(m_impl->bucket, 1);
    row2->addStretch();
    row2->addWidget(queryButton);
    flow->addLayout(row2);
    contentLayout()->addWidget(filters);

    auto *metrics = new QHBoxLayout;
    metrics->setSpacing(14);
    auto addMetric = [&](const QString &caption, QLabel **target) {
        auto *box = makeCard(QStringLiteral("card"), this);
        auto *lay = new QVBoxLayout(box);
        lay->setContentsMargins(16, 10, 16, 10);
        lay->setSpacing(2);
        lay->addWidget(makeLabel(caption, QStringLiteral("muted"), box));
        *target = makeLabel(QStringLiteral("--"), QStringLiteral("workspaceMetric"), box);
        lay->addWidget(*target);
        metrics->addWidget(box, 1);
    };
    addMetric(QStringLiteral("有效结果 / 总结果"), &m_impl->metricCount);
    addMetric(QStringLiteral("有效心率均值"), &m_impl->metricAvg);
    addMetric(QStringLiteral("有效心率最小–最大"), &m_impl->metricRange);
    addMetric(QStringLiteral("平均质量分与等级计数"), &m_impl->metricQuality);
    contentLayout()->addLayout(metrics);

    m_impl->gaps = makeLabel(QStringLiteral("采集缺口：尚未查询。"), QStringLiteral("muted"), this);
    m_impl->gaps->setObjectName(QStringLiteral("historyGapsMessage"));
    m_impl->gaps->setWordWrap(true);
    contentLayout()->addWidget(m_impl->gaps);

    auto *content = new QVBoxLayout;
    content->setSpacing(12);
    auto *chartCard = makeCard(QStringLiteral("card"), this);
    auto *chartLayout = new QVBoxLayout(chartCard);
    chartLayout->setContentsMargins(16, 12, 16, 12);
    chartLayout->setSpacing(6);
    auto *chartHead = new QHBoxLayout;
    chartHead->addWidget(makeLabel(QStringLiteral("心率趋势（按桶均值）"), QStringLiteral("cardTitle"), chartCard));
    chartHead->addStretch();
    chartHead->addWidget(makeLabel(QStringLiteral("● 桶均值   ● 桶内最小 / 最大 · 缺口断开"), QStringLiteral("muted"), chartCard));
    chartLayout->addLayout(chartHead);
    m_impl->plot = new TrendPlot(chartCard);
    m_impl->plot->setObjectName(QStringLiteral("historyTrendPlot"));
    chartLayout->addWidget(m_impl->plot, 1);
    m_impl->plot->setMinimumHeight(205);
    content->addWidget(chartCard, 5);
    auto *detailCard = makeCard(QStringLiteral("card"), this);
    auto *detailLayout = new QVBoxLayout(detailCard);
    detailLayout->setContentsMargins(14, 12, 14, 12);
    detailLayout->setSpacing(6);
    detailLayout->addWidget(makeLabel(QStringLiteral("趋势明细（最近 100 条已落库结果）"), QStringLiteral("cardTitle"), detailCard));
    m_impl->details = dataTable({QStringLiteral("计算时间"), QStringLiteral("受测者 · 设备"),
                                 QStringLiteral("状态"), QStringLiteral("心率 bpm"), QStringLiteral("质量"),
                                 QStringLiteral("结果 / 快照 / 算法版本")}, detailCard);
    m_impl->details->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_impl->details->verticalHeader()->setDefaultSectionSize(34);
    auto *detailColumns = m_impl->details->horizontalHeader();
    detailColumns->setSectionResizeMode(QHeaderView::Interactive);
    detailColumns->setSectionResizeMode(5, QHeaderView::Stretch);
    m_impl->details->setColumnWidth(0, 126);
    m_impl->details->setColumnWidth(1, 240);
    m_impl->details->setColumnWidth(2, 70);
    m_impl->details->setColumnWidth(3, 88);
    m_impl->details->setColumnWidth(4, 110);
    detailLayout->addWidget(m_impl->details, 1);
    content->addWidget(detailCard, 4);
    contentLayout()->addLayout(content, 1);

    m_impl->condition = makeLabel(QString(), QStringLiteral("muted"), this);
    m_impl->condition->setWordWrap(true);
    contentLayout()->addWidget(m_impl->condition);
    m_impl->message = makeLabel(QStringLiteral("趋势与明细均来自 SQLite 已落库处理结果；无效结果不进入均值。"),
                                QStringLiteral("muted"), this);
    m_impl->message->setWordWrap(true);
    m_impl->message->setObjectName(QStringLiteral("historyMessage"));
    contentLayout()->addWidget(m_impl->message);

    connect(queryButton, &QPushButton::clicked, this, [this] { m_impl->query(); });
    connect(quick24, &QPushButton::clicked, this, [this] {
        m_impl->from->setDateTime(QDateTime::currentDateTime().addDays(-1));
        m_impl->to->setDateTime(QDateTime::currentDateTime().addSecs(60));
        m_impl->bucket->setCurrentIndex(3);
        m_impl->query();
    });
    connect(quick7, &QPushButton::clicked, this, [this] {
        m_impl->from->setDateTime(QDateTime::currentDateTime().addDays(-7));
        m_impl->to->setDateTime(QDateTime::currentDateTime().addSecs(60));
        m_impl->bucket->setCurrentIndex(3);
        m_impl->query();
    });
    m_impl->reloadDirectory();
    m_impl->query();
}

void HistoryWorkspace::showEvent(QShowEvent *e)
{
    PreviewPage::showEvent(e);
    m_impl->reloadDirectory();
    if(!m_impl->to->property("edited").toBool())m_impl->to->setDateTime(QDateTime::currentDateTime().addSecs(60));
    m_impl->query();
}

void AlertsWorkspace::showEvent(QShowEvent *e)
{
    PreviewPage::showEvent(e);
    m_impl->refresh();
}
HistoryWorkspace::~HistoryWorkspace() = default;

// ================================================================= Report ====

struct ReportWorkspace::Impl {
    services::ReportService *reports = nullptr;
    services::SubjectDeviceService *directory = nullptr;
    QDateTimeEdit *from = nullptr;
    QDateTimeEdit *to = nullptr;
    QComboBox *origin = nullptr;
    QComboBox *subject = nullptr;
    QComboBox *device = nullptr;
    QSpinBox *session = nullptr;
    QComboBox *format = nullptr;
    QLineEdit *exportDir = nullptr;
    QLabel *condition = nullptr;
    QLabel *message = nullptr;
    QLabel *operatorHint = nullptr;
    QListWidget *recent = nullptr;
    QString operatorLabel = QStringLiteral("教学操作者");

    void reloadDirectory()
    {
        subject->clear();
        subject->addItem(QStringLiteral("全部受测者"), qint64(0));
        for (const auto &item : directory->subjects()) subject->addItem(item.alias, item.id);
        device->clear();
        device->addItem(QStringLiteral("全部设备"), qint64(0));
        for (const auto &item : directory->devices())
            device->addItem(QStringLiteral("%1 · %2").arg(item.displayName, item.origin), item.id);
    }

    services::HistoryFilter filter() const
    {
        services::HistoryFilter value;
        value.fromUtcMs = from->dateTime().toMSecsSinceEpoch();
        value.toUtcMs = to->dateTime().toMSecsSinceEpoch();
        value.origin = origin->currentData().toString();
        value.subjectId = subject->currentData().toLongLong();
        value.deviceId = device->currentData().toLongLong();
        value.sessionId = session->value();
        value.bucketMs = 60000;
        value.page = 1;
        value.pageSize = 100;
        return value;
    }

    void refreshCondition()
    {
        const auto f = filter();
        condition->setText(QStringLiteral("本次条件：%1 至 %2（本地时间） · %3 · %4 · %5 · %6 · 告警与确认按同一范围一并纳入 · 存储/比较 UTC")
                               .arg(from->dateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")), to->dateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")),
                                    origin->currentText(), subject->currentText(), device->currentText(),
                                    f.sessionId > 0 ? QStringLiteral("会话 #%1").arg(f.sessionId) : QStringLiteral("全部会话")));
    }
};

ReportWorkspace::ReportWorkspace(services::ReportService &reports,
                                 services::SubjectDeviceService &directory,
                                 QWidget *parent)
    : PreviewPage(QStringLiteral("page_report"), parent)
    , m_impl(std::make_unique<Impl>())
{
    m_impl->reports = &reports;
    m_impl->directory = &directory;
    auto *header = new PageHeader(QStringLiteral("报告导出"),
                                  QStringLiteral("仅用于教师指导下的教学观察，不作为诊断依据 · Qt 原生 PDF 与 UTF-8 BOM CSV · 本地原子写入"), this,
                                  QStringLiteral("步骤 11 · 报告导出"));
    contentLayout()->addWidget(header);

    auto *panel = makeCard(QStringLiteral("card"), this);
    auto *main = new QVBoxLayout(panel);
    main->setContentsMargins(20, 16, 20, 16);
    main->setSpacing(10);
    main->addWidget(makeLabel(QStringLiteral("导出范围与格式"), QStringLiteral("cardTitle"), panel));
    auto *times = new QHBoxLayout;
    times->setSpacing(8);
    m_impl->from = new QDateTimeEdit(panel);
    m_impl->to = new QDateTimeEdit(panel);
    fillTimeRange(m_impl->from, m_impl->to);
    m_impl->from->setObjectName(QStringLiteral("reportFromEdit"));
    m_impl->to->setObjectName(QStringLiteral("reportToEdit"));
    times->addWidget(makeLabel(QStringLiteral("开始（本地）"), QStringLiteral("muted"), panel));
    times->addWidget(m_impl->from);
    times->addWidget(makeLabel(QStringLiteral("结束（本地）"), QStringLiteral("muted"), panel));
    times->addWidget(m_impl->to);
    times->addStretch();
    m_impl->format = new QComboBox(panel);
    m_impl->format->addItem(QStringLiteral("PDF 汇总报告"), QStringLiteral("PDF"));
    m_impl->format->addItem(QStringLiteral("CSV 明细数据"), QStringLiteral("CSV"));
    m_impl->format->setObjectName(QStringLiteral("reportFormatCombo"));
    field(m_impl->format);
    times->addWidget(makeLabel(QStringLiteral("格式"), QStringLiteral("muted"), panel));
    times->addWidget(m_impl->format);
    main->addLayout(times);
    auto *filters = new QHBoxLayout;
    filters->setSpacing(8);
    connect(m_impl->to,&QDateTimeEdit::dateTimeChanged,this,[this]{
        if(m_impl->to->hasFocus())m_impl->to->setProperty("edited",true);
    });
    m_impl->origin = new QComboBox(panel);
    m_impl->origin->setObjectName("reportOrigin");
    m_impl->origin->addItem(QStringLiteral("模拟 SIMULATED"), QStringLiteral("SIMULATED"));
    m_impl->origin->addItem(QStringLiteral("实板 REAL"), QStringLiteral("REAL"));
    if(QCoreApplication::applicationName()=="PulseLabHardware")m_impl->origin->setCurrentIndex(1);
    m_impl->subject = new QComboBox(panel);
    m_impl->device = new QComboBox(panel);
    m_impl->session = new QSpinBox(panel);
    m_impl->session->setRange(0, 2147483647);
    m_impl->session->setSpecialValueText(QStringLiteral("全部会话"));
    for (QWidget *w : {static_cast<QWidget *>(m_impl->origin), static_cast<QWidget *>(m_impl->subject),
                        static_cast<QWidget *>(m_impl->device), static_cast<QWidget *>(m_impl->session)}) field(w);
    filters->addWidget(m_impl->origin, 2);
    filters->addWidget(m_impl->subject, 2);
    filters->addWidget(m_impl->device, 3);
    filters->addWidget(m_impl->session, 1);
    main->addLayout(filters);
    auto *dirRow = new QHBoxLayout;
    dirRow->setSpacing(8);
    QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (docs.isEmpty()) docs = QDir::homePath();
    m_impl->exportDir = new QLineEdit(QDir(docs).filePath(QStringLiteral("PulseLabReports")), panel);
    m_impl->exportDir->setObjectName(QStringLiteral("reportExportDirEdit"));
    m_impl->exportDir->setProperty("authField", true);
    m_impl->exportDir->setProperty("workspaceField", true);
    m_impl->exportDir->setMaxLength(512);
    auto *choose = makeButton(QStringLiteral("选择文件夹"), QStringLiteral("secondary"), QString(), panel);
    dirRow->addWidget(makeLabel(QStringLiteral("导出到本机目录"), QStringLiteral("muted"), panel));
    dirRow->addWidget(m_impl->exportDir, 1);
    dirRow->addWidget(choose);
    main->addLayout(dirRow);
    m_impl->condition = makeLabel(QString(), QStringLiteral("bodyDark"), panel);
    m_impl->condition->setWordWrap(true);
    m_impl->condition->setObjectName(QStringLiteral("reportConditionLabel"));
    main->addWidget(m_impl->condition);
    auto *actions = new QHBoxLayout;
    m_impl->operatorHint = makeLabel(QString(), QStringLiteral("muted"), panel);
    m_impl->operatorHint->setWordWrap(true);
    actions->addWidget(m_impl->operatorHint, 1);
    auto *exportButton = makeButton(QStringLiteral("导出报告"), QStringLiteral("primary"), QStringLiteral("file-text"), panel);
    exportButton->setObjectName(QStringLiteral("reportExportButton"));
    actions->addWidget(exportButton);
    main->addLayout(actions);
    m_impl->message = makeLabel(QStringLiteral("PDF 由 QPdfWriter + QPainter 原生绘制；CSV 含来源、序号、原始值、滤波结果、质量与会话版本。未导出前不会创建文件。"),
                                QStringLiteral("muted"), panel);
    m_impl->message->setWordWrap(true);
    m_impl->message->setObjectName(QStringLiteral("reportMessageLabel"));
    main->addWidget(m_impl->message);
    main->addStretch(1);
    contentLayout()->addWidget(panel, 1);

    auto *recentCard = makeCard(QStringLiteral("card"), this);
    auto *recentLayout = new QVBoxLayout(recentCard);
    recentLayout->setContentsMargins(18, 12, 18, 12);
    recentLayout->setSpacing(5);
    recentLayout->addWidget(makeLabel(QStringLiteral("本次运行最近导出"), QStringLiteral("cardTitle"), recentCard));
    m_impl->recent = new QListWidget(recentCard);
    m_impl->recent->setObjectName(QStringLiteral("reportRecentList"));
    m_impl->recent->setMaximumHeight(104);
    m_impl->recent->setFocusPolicy(Qt::NoFocus);
    recentLayout->addWidget(m_impl->recent);
    contentLayout()->addWidget(recentCard);

    auto updateCondition = [this] { m_impl->refreshCondition(); };
    connect(m_impl->from, &QDateTimeEdit::dateTimeChanged, this, [updateCondition](const QDateTime &) { updateCondition(); });
    connect(m_impl->to, &QDateTimeEdit::dateTimeChanged, this, [updateCondition](const QDateTime &) { updateCondition(); });
    for (QComboBox *combo : {m_impl->origin, m_impl->subject, m_impl->device})
        connect(combo, qOverload<int>(&QComboBox::currentIndexChanged), this, [updateCondition](int) { updateCondition(); });
    connect(m_impl->session, qOverload<int>(&QSpinBox::valueChanged), this, [updateCondition](int) { updateCondition(); });
    connect(choose, &QPushButton::clicked, this, [this] {
        const QString selected = QFileDialog::getExistingDirectory(this, QStringLiteral("选择报告导出文件夹"), m_impl->exportDir->text());
        if (!selected.isEmpty()) m_impl->exportDir->setText(QDir::toNativeSeparators(selected));
    });
    connect(exportButton, &QPushButton::clicked, this, [this] {
        m_impl->refreshCondition();
        const services::HistoryFilter filter = m_impl->filter();
        const QString format = m_impl->format->currentData().toString();
        const QString tz = QString::fromLatin1(QTimeZone::systemTimeZoneId());
        m_impl->message->setText(QStringLiteral("正在生成 %1 …").arg(format));
        QApplication::setOverrideCursor(Qt::WaitCursor);
        QString path;
        QString error;
        const bool ok = m_impl->reports->exportReport(filter, format, tz, m_impl->exportDir->text().trimmed(),
                                                       m_impl->operatorLabel, &path, &error);
        QApplication::restoreOverrideCursor();
        if (!ok) {
            m_impl->message->setText(QStringLiteral("导出失败（未保留半截文件）：") + error);
            m_impl->recent->insertItem(0, QStringLiteral("失败 · %1 · %2").arg(format, error));
            return;
        }
        m_impl->message->setText(QStringLiteral("导出成功 · %1 · 报告记录已写入 SQLite · 本机文件：%2")
                                     .arg(format, QDir::toNativeSeparators(path)));
        m_impl->recent->insertItem(0, QStringLiteral("%1 · %2 · %3").arg(localTime(QDateTime::currentMSecsSinceEpoch()), format, QFileInfo(path).fileName()));
    });
    m_impl->reloadDirectory();
    m_impl->refreshCondition();
}

void ReportWorkspace::showEvent(QShowEvent *e)
{
    PreviewPage::showEvent(e);
    const auto oldSubject=m_impl->subject->currentData();
    const auto oldDevice=m_impl->device->currentData();
    m_impl->reloadDirectory();
    m_impl->subject->setCurrentIndex(qMax(0,m_impl->subject->findData(oldSubject)));
    m_impl->device->setCurrentIndex(qMax(0,m_impl->device->findData(oldDevice)));
    if(!m_impl->to->property("edited").toBool())m_impl->to->setDateTime(QDateTime::currentDateTime().addSecs(60));
    m_impl->refreshCondition();
}
ReportWorkspace::~ReportWorkspace() = default;
void ReportWorkspace::setOperatorLabel(const QString &label)
{
    if (!label.trimmed().isEmpty()) {
        m_impl->operatorLabel = label.trimmed();
        m_impl->operatorHint->setText(QStringLiteral("导出记录操作者（当前登录教学昵称）： %1").arg(m_impl->operatorLabel));
    }
}

} // namespace pulselab::ui
