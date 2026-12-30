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
#include <QSlider>
#include <QPixmap>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTimeZone>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>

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

// 历史和报告共用一次测量的时间、设备和受测者条件。
void selectMeasurement(const services::BoardSession &record,QDateTimeEdit *from,QDateTimeEdit *to,
                       QComboBox *subject,QComboBox *device,QSpinBox *session)
{
    from->setDateTime(QDateTime::fromMSecsSinceEpoch(record.start));
    to->setDateTime(QDateTime::fromMSecsSinceEpoch(record.end+1));
    to->setProperty("edited",true);
    subject->setCurrentIndex(qMax(0,subject->findData(record.subjectId)));
    device->setCurrentIndex(qMax(0,device->findData(record.deviceId)));
    session->setValue(int(record.id));
}

void inspectWave(QWidget *parent,services::HistoryService history,qint64 id,qint64 center=0)
{
    QDialog dialog(parent);
    dialog.setStyleSheet("QDialog{background:#F6FAFF;}");
    dialog.setWindowTitle("波形回看 · #"+QString::number(id));
    dialog.resize(940,460);
    auto *body=new QVBoxLayout(&dialog);
    auto *info=makeLabel("","bodyDark",&dialog);
    body->addWidget(info);
    QString error;
    const auto rows=history.measurements(id,&error);
    if(rows.isEmpty()){
        info->setText(error.isEmpty()?"记录结束后可查看完整波形。":error);
        dialog.exec();
        return;
    }
    const auto r=rows.first();
    auto *stats=makeLabel(QString("%1   ·   %2 Hz   ·   %3 个采样点   ·   缺失 %4 点   ·   序号丢失率 %5%")
        .arg(r.alias).arg(r.hz).arg(r.samples).arg(r.missing)
        .arg(100.*r.missing/qMax<qint64>(1,r.samples+r.missing),0,'f',2),"muted",&dialog);
    body->addWidget(stats);
    auto *wave=new QLabel(&dialog);
    wave->setObjectName("historyWaveform");
    wave->setScaledContents(true);
    wave->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
    body->addWidget(wave,1);
    auto *range=new QSlider(Qt::Horizontal,&dialog);
    range->setObjectName("historyWavePosition");
    range->setRange(0,int(qMin<qint64>(2147483647,qMax<qint64>(0,r.end-r.start))));
    auto *controls=new QHBoxLayout;
    auto *zoom=new QComboBox(&dialog);
    for(int n:{2,5,10,30,60})zoom->addItem(QString("%1 秒").arg(n),n);
    zoom->setCurrentIndex(2);
    field(zoom);
    controls->addWidget(makeLabel("时间位置","muted",&dialog));
    controls->addWidget(range,1);
    controls->addWidget(zoom);
    body->addLayout(controls);
    range->setValue(int(center>r.start?center-r.start:0));
    auto render=[&]{
        const auto span=1000LL*zoom->currentData().toInt();
        const auto t=qBound(r.start,r.start+range->value()-span/2,qMax(r.start,r.end+1-span));
        error.clear();
        const auto samples=history.waveform(id,t,t+span,&error);
        info->setText(error.isEmpty()?QString("原始 ADC（蓝）  ·  滤波值（绿）     %1 — %2   ·   %3")
            .arg(localTime(t),localTime(t+span),r.port):error);
        wave->setPixmap(QPixmap::fromImage(services::waveImage(samples,t,t+span,center)));
    };
    QObject::connect(range,&QSlider::valueChanged,&dialog,render);
    QObject::connect(zoom,&QComboBox::currentIndexChanged,&dialog,render);
    render();
    dialog.exec();
}

std::optional<services::BoardSession> chooseMeasurement(QWidget *parent,services::HistoryService history,
                                                        qint64 subjectId=0)
{
    QDialog dialog(parent);
    dialog.setStyleSheet("QDialog{background:#F6FAFF;}");
    dialog.setObjectName("measurementBrowser");
    dialog.resize(1060,540);
    dialog.setWindowTitle("实板测量记录");
    auto *body=new QVBoxLayout(&dialog);
    QString error;
    const auto records=history.measurements(0,&error);
    auto *filter=new QComboBox(&dialog);
    field(filter);
    filter->addItem("全部受测者",0);
    auto *top=new QHBoxLayout;
    top->addWidget(makeLabel("测量对比","cardTitle",&dialog));
    top->addStretch();
    top->addWidget(filter);
    body->addLayout(top);
    auto *table=dataTable({"编号","测量时间","受测者","时长 / 秒","均值 bpm","最低 – 最高","有效结果","平均质量","缺失点数"},&dialog);
    table->setObjectName("measurementList");
    table->setSortingEnabled(false);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1,QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(5,QHeaderView::ResizeToContents);
    table->setRowCount(records.size());
    for(int i=0;i<records.size();++i){
        const auto &r=records.at(i);
        if(filter->findData(r.subjectId)<0)filter->addItem(r.alias,r.subjectId);
        const QStringList values={QString::number(r.id),localTime(r.start,"yyyy-MM-dd HH:mm:ss"),r.alias,
            QString::number(r.duration/1000.,'f',1),r.valid?QString::number(r.average,'f',1):"—",
            r.valid?QString("%1 – %2").arg(r.low,0,'f',1).arg(r.high,0,'f',1):"—",
            r.total?QString::number(100.*r.valid/r.total,'f',1)+"%":"—",
            r.total?QString::number(r.quality,'f',1):"—",QString::number(r.missing)};
        for(int col=0;col<values.size();++col)table->setItem(i,col,cell(values[col]));
    }
    body->addWidget(table,1);
    auto *actions=new QHBoxLayout;
    auto *view=makeButton("回看波形","secondary",{},&dialog);
    view->setObjectName("openWave");
    auto *accept=makeButton("选中此记录","primary",{},&dialog);
    accept->setObjectName("chooseRecord");
    auto *info=makeLabel("","muted",&dialog);
    actions->addWidget(info,1);
    actions->addWidget(view);actions->addWidget(accept);
    body->addLayout(actions);
    auto update=[&]{
        const auto key=filter->currentData().toLongLong();
        int first=-1;
        for(int i=0;i<records.size();++i){
            const bool match=!key || records.at(i).subjectId==key;
            table->setRowHidden(i,!match);
            if(match && first<0)first=i;
        }
        if(first>=0)table->selectRow(first);
        info->setText(!error.isEmpty()?error:first<0?"暂无已结束的实板测量。":"选择同一受测者，逐次比较有效心率和信号质量。");
        accept->setEnabled(first>=0);view->setEnabled(first>=0);
    };
    QObject::connect(filter,&QComboBox::currentIndexChanged,&dialog,update);
    QObject::connect(view,&QPushButton::clicked,&dialog,[&]{
        if(table->currentRow()>=0)inspectWave(&dialog,history,records.at(table->currentRow()).id);
    });
    QObject::connect(accept,&QPushButton::clicked,&dialog,&QDialog::accept);
    QObject::connect(table,&QTableWidget::cellDoubleClicked,&dialog,&QDialog::accept);
    filter->setCurrentIndex(qMax(0,filter->findData(subjectId)));
    update();
    if(dialog.exec()==QDialog::Accepted && table->currentRow()>=0)return records.at(table->currentRow());
    return std::nullopt;
}

void fillTimeRange(QDateTimeEdit *from, QDateTimeEdit *to)
{
    const QDateTime now = QDateTime::currentDateTime();
    for (QDateTimeEdit *edit : {from, to}) {
        edit->setCalendarPopup(true);
        edit->setDisplayFormat(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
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
        ruleVersion->setText(QStringLiteral("当前版本 v%1 · 保存后生成 v%2")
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
        const auto pending = alerts->list(storage::AlertStatusFilter::Unacknowledged, from, to,"REAL");
        const auto acked = alerts->list(storage::AlertStatusFilter::Acknowledged, from, to,"REAL");
        metricPending->setText(QStringLiteral("%1 条").arg(pending.size()));
        metricAck->setText(QStringLiteral("%1 条").arg(acked.size()));
        storage::AlertStatusFilter status = storage::AlertStatusFilter::Any;
        if (filter->currentIndex() == 1) status = storage::AlertStatusFilter::Unacknowledged;
        else if (filter->currentIndex() == 2) status = storage::AlertStatusFilter::Acknowledged;
        QString error;
        const QVector<services::AlertListItem> items = alerts->list(status, from, to, "REAL", 0, &error);
        table->setRowCount(0);
        for (const auto &item : items) {
            const auto &alert = item.record.alert;
            const int row = table->rowCount();
            table->insertRow(row);
            auto *stamp = cell(localTime(alert.triggeredAtUtcMs));
            stamp->setData(Qt::UserRole, alert.sessionId);
            table->setItem(row, 0, stamp);
            table->setItem(row, 1, cell(QStringLiteral("%1\n%2").arg(item.subjectAlias, item.deviceName)));
            auto *wave=makeButton("查看波形","softBlue",{},table);
            QObject::connect(wave,&QPushButton::clicked,owner,[this,id=alert.sessionId,t=alert.triggeredAtUtcMs]{
                inspectWave(owner,alerts->history(),id,t);
            });
            table->setCellWidget(row,2,wave);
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
                    auto *sub = new QLabel(QStringLiteral("确认信息将单独保存，可随时查看触发时的实测值、信号质量、阈值和规则版本。"), &dialog);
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
                        message->setText(QStringLiteral("处理记录已保存。"));
                        refresh();
                    } else {
                        message->setText(QStringLiteral("确认失败：") + error);
                    }
                });
                table->setCellWidget(row, 5, confirm);
            }
            table->resizeRowToContents(row);
        }
        const auto events=alerts->history().events(from,to,&error);
        int count=0;
        for(const auto &event:events){
            if(event.confirmed)++count;
            if((filter->currentIndex()==1 && event.confirmed) || (filter->currentIndex()==2 && !event.confirmed))continue;
            const int row=table->rowCount();
            table->insertRow(row);
            auto *stamp = cell(localTime(event.time));
            stamp->setData(Qt::UserRole, event.id);
            table->setItem(row, 0, stamp);
            table->setItem(row,1,cell(event.subject+" · #"+QString::number(event.id)));
            auto *wave=makeButton("查看波形","softBlue",{},table);
            QObject::connect(wave,&QPushButton::clicked,owner,[this,event]{inspectWave(owner,alerts->history(),event.id,event.time);});
            table->setCellWidget(row,2,wave);
            table->setItem(row,3,cell(event.category+"\n"+event.detail));
            table->setItem(row,4,cell("—"));
            if(event.confirmed)table->setItem(row,5,cell("已确认 · "+localTime(event.confirmed)));
            else{
                auto *confirm=makeButton("确认事件","secondary",{},table);
                QObject::connect(confirm,&QPushButton::clicked,owner,[this,event]{
                    if(!alerts->confirmEvent(event.eventId,operatorLabel))message->setText("确认失败，请刷新记录。");
                    refresh();
                });
                table->setCellWidget(row,5,confirm);
            }
            table->resizeRowToContents(row);
        }
        metricPending->setText(QString("%1 条").arg(pending.size()+events.size()-count));
        metricAck->setText(QString("%1 条").arg(acked.size()+count));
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
                                  QStringLiteral("选中一条异常，回看该次测量或导出全部异常记录"), this,
                                  QStringLiteral("异常记录"));
    auto *history = makeButton("查看历史", "secondary", {}, this);
    auto *report = makeButton("异常报告", "primary", {}, this);
    history->setObjectName("alertHistory");
    report->setObjectName("alertReport");
    header->addAction(history);
    header->addAction(report);
    history->setEnabled(false);
    report->setEnabled(false);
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
                               QStringLiteral("异常定位"), QStringLiteral("类型 · 实测 / 阈值"),
                               QStringLiteral("质量"), QStringLiteral("确认记录 / 操作")}, records);
    m_impl->table->setObjectName(QStringLiteral("alertsTable"));
    m_impl->table->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    connect(m_impl->table, &QTableWidget::itemSelectionChanged, this, [this, history, report] {
        const bool selected = !m_impl->table->selectedItems().isEmpty();
        history->setEnabled(selected && bool(openHistory));
        report->setEnabled(selected && bool(openAlertReport));
    });
    auto openSelected = [this](bool exportAlerts) {
        const auto *item = m_impl->table->item(m_impl->table->currentRow(), 0);
        if (!item || !item->isSelected()) return;
        const auto id = item->data(Qt::UserRole).toLongLong();
        if (id <= 0) return;
        QString error;
        const auto rows = m_impl->alerts->history().measurements(id, &error);
        if (rows.isEmpty()) {
            m_impl->message->setText(error.isEmpty() ? "请在测量结束后查看历史或生成异常报告。" : error);
            return;
        }
        if (!exportAlerts) {
            openHistory(id);
            return;
        }
        const auto &record = rows.first();
        services::HistoryFilter filter;
        filter.fromUtcMs = record.start;
        filter.toUtcMs = record.end + 1;
        filter.subjectId = record.subjectId;
        filter.deviceId = record.deviceId;
        filter.sessionId = id;
        openAlertReport(filter);
    };
    connect(history, &QPushButton::clicked, this, [openSelected] { openSelected(false); });
    connect(report, &QPushButton::clicked, this, [openSelected] { openSelected(true); });
    auto *alertColumns = m_impl->table->horizontalHeader();
    alertColumns->setSectionResizeMode(QHeaderView::Interactive);
    alertColumns->setSectionResizeMode(5, QHeaderView::Stretch);
    m_impl->table->setColumnWidth(0, 106);
    m_impl->table->setColumnWidth(1, 142);
    m_impl->table->setColumnWidth(2, 112);
    m_impl->table->setColumnWidth(3, 188);
    m_impl->table->setColumnWidth(4, 64);
    recordsLayout->addWidget(m_impl->table, 1);
    m_impl->message = makeLabel(QStringLiteral("启用规则后，系统根据有效心率和持续时间在本机判断是否触发告警。"),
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
    m_impl->ruleMessage = makeLabel(QStringLiteral("心率持续高于上限或低于下限，达到设定时长时触发告警。保存后生成新版本。"),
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
    struct PreviousRange {
        QDateTime from, to;
        int session;
        qint64 bucketMs;
        bool edited;
    };
    std::optional<PreviousRange> previousRange;
    QPushButton *quick24 = nullptr;

    void clearPreviousRange()
    {
        previousRange.reset();
        quick24->setText(QStringLiteral("近24小时"));
    }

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
            if(item.origin=="REAL") device->addItem(item.displayName, item.id);
        const int si = subject->findData(oldSubject);
        subject->setCurrentIndex(si >= 0 ? si : 0);
        const int di = device->findData(oldDevice);
        device->setCurrentIndex(di >= 0 ? di : 0);
    }

    services::HistoryFilter currentFilter() const
    {
        services::HistoryFilter filter;
        filter.fromUtcMs = from->dateTime().toMSecsSinceEpoch();
        filter.toUtcMs = to->dateTime().toMSecsSinceEpoch();
        filter.origin = QStringLiteral("REAL");
        filter.subjectId = subject->currentData().toLongLong();
        filter.deviceId = device->currentData().toLongLong();
        filter.sessionId = session->value();
        filter.bucketMs = bucket->currentData().toLongLong();
        filter.page = 1;
        filter.pageSize = 100;
        return filter;
    }

    void query()
    {
        const auto filter = currentFilter();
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
            auto *time=cell(localTime(detail.computedAtUtcMs));
            time->setData(Qt::UserRole,detail.sessionId);
            time->setData(Qt::UserRole+1,detail.computedAtUtcMs);
            details->setItem(row,0,time);
            details->setItem(row, 1, cell(QStringLiteral("%1 · %2").arg(detail.subjectAlias, detail.deviceName)));
            details->setItem(row, 2, cell(detail.resultStatus == QStringLiteral("OK") ? QStringLiteral("有效") : QStringLiteral("无效")));
            details->setItem(row, 3, cell(detail.heartRateBpm ? QString::number(*detail.heartRateBpm, 'f', 1) : QStringLiteral("--")));
            details->setItem(row, 4, cell(detail.qualityScore ? QStringLiteral("%1 · %2").arg(*detail.qualityScore, 0, 'f', 0).arg(detail.qualityGrade)
                                                               : QStringLiteral("--")));
            details->setItem(row, 5, cell(QStringLiteral("#%1 · 快照 #%2 · %3").arg(detail.resultId).arg(detail.configSnapshotId).arg(detail.algorithmVersion)));
        }
        const QString originText="实板测量";
        condition->setText(QStringLiteral("%1 至 %2 · %3 · 每 %4 秒汇总一次")
                               .arg(from->dateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")), to->dateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                                     originText).arg(filter.bucketMs / 1000));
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
                             ? QStringLiteral("所选范围暂无处理结果。请调整时间范围或选择测量记录。")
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
    auto *header = new PageHeader(QStringLiteral("历史数据分析"),
                                  QStringLiteral("按受测者和测量时间查询记录，回看波形并比较心率与信号质量"), this,
                                  QStringLiteral("趋势查询"));
    auto *report = makeButton("按筛选条件生成异常报告", "secondary", {}, this);
    report->setObjectName("historyAlertReport");
    header->addAction(report);
    connect(report, &QPushButton::clicked, this, [this] {
        const auto filter = m_impl->currentFilter();
        QString error;
        if (!m_impl->history->validate(filter, &error)) {
            m_impl->message->setText(error);
            return;
        }
        if (openAlertReport) openAlertReport(filter);
    });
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
    m_impl->to = new QDateTimeEdit(filters);
    fillTimeRange(m_impl->from, m_impl->to);
    m_impl->from->setObjectName(QStringLiteral("historyFromEdit"));
    m_impl->to->setObjectName(QStringLiteral("historyToEdit"));
    row1->addWidget(m_impl->from);
    addCaption(QStringLiteral("结束"));
    row1->addWidget(m_impl->to);
    connect(m_impl->to,&QDateTimeEdit::dateTimeChanged,this,[this]{
        if(m_impl->to->hasFocus())m_impl->to->setProperty("edited",true);
    });
    auto *browse=makeButton("测量记录与波形","primary",{},filters);
    browse->setObjectName("browseMeasurements");
    row1->addWidget(browse);
    auto *exportSelected=makeButton("导出所选记录","secondary",{},filters);
    exportSelected->setObjectName("exportSelected");
    row1->addWidget(exportSelected);
    connect(browse,&QPushButton::clicked,this,[this]{
        auto r=chooseMeasurement(this,*m_impl->history,m_impl->subject->currentData().toLongLong());
        if(r)openSession(r->id);
    });
    row1->addStretch();
    auto *quick24 = makeButton(QStringLiteral("近24小时"), QStringLiteral("softBlue"), QString(), filters);
    m_impl->quick24 = quick24;
    quick24->setObjectName("historyQuick24");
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
    m_impl->session->setObjectName("historySession");
    exportSelected->setEnabled(false);
    connect(m_impl->session,&QSpinBox::valueChanged,exportSelected,[exportSelected](int id){exportSelected->setEnabled(id>0);});
    m_impl->session->setToolTip(QStringLiteral("会话 ID；0 表示全部"));
    m_impl->bucket = new QComboBox(filters);
    m_impl->bucket->setObjectName(QStringLiteral("historyBucketCombo"));
    m_impl->bucket->addItem(QStringLiteral("1 秒桶"), qint64(1000));
    m_impl->bucket->addItem(QStringLiteral("5 秒桶"), qint64(5000));
    m_impl->bucket->addItem(QStringLiteral("10 秒桶"), qint64(10000));
    m_impl->bucket->addItem(QStringLiteral("1 分钟桶"), qint64(60000));
    m_impl->bucket->addItem("5 分钟桶", qint64(300000));
    m_impl->bucket->addItem("1 小时桶", qint64(3600000));
    m_impl->bucket->addItem("1 天桶", qint64(86400000));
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
    detailLayout->addWidget(makeLabel(QStringLiteral("最近 100 条结果 · 双击回看波形"), QStringLiteral("cardTitle"), detailCard));
    m_impl->details = dataTable({QStringLiteral("计算时间"), QStringLiteral("受测者 · 设备"),
                                 QStringLiteral("状态"), QStringLiteral("心率 bpm"), QStringLiteral("质量"),
                                 QStringLiteral("结果 / 快照 / 算法版本")}, detailCard);
    m_impl->details->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_impl->details->verticalHeader()->setDefaultSectionSize(34);
    auto *detailColumns = m_impl->details->horizontalHeader();
    detailColumns->setSectionResizeMode(QHeaderView::Interactive);
    detailColumns->setSectionResizeMode(5, QHeaderView::Stretch);
    m_impl->details->setColumnWidth(0, 126);
    m_impl->details->setColumnWidth(1, 210);
    m_impl->details->setColumnWidth(2, 70);
    m_impl->details->setColumnWidth(3, 88);
    m_impl->details->setColumnWidth(4, 110);
    connect(m_impl->details,&QTableWidget::cellDoubleClicked,this,[this](int row,int){
        auto *item=m_impl->details->item(row,0);
        if(item)inspectWave(this,*m_impl->history,item->data(Qt::UserRole).toLongLong(),
                            item->data(Qt::UserRole+1).toLongLong());
    });
    detailLayout->addWidget(m_impl->details, 1);
    content->addWidget(detailCard, 4);
    contentLayout()->addLayout(content, 1);

    m_impl->condition = makeLabel(QString(), QStringLiteral("muted"), this);
    m_impl->condition->setWordWrap(true);
    contentLayout()->addWidget(m_impl->condition);
    m_impl->message = makeLabel(QStringLiteral("趋势和明细来自已保存的处理结果，均值按有效心率计算。"),
                                QStringLiteral("muted"), this);
    m_impl->message->setWordWrap(true);
    m_impl->message->setObjectName(QStringLiteral("historyMessage"));
    contentLayout()->addWidget(m_impl->message);

    connect(queryButton, &QPushButton::clicked, this, [this] { m_impl->query(); });
    auto quickRange = [this](int days) {
        const auto now = QDateTime::currentDateTime();
        m_impl->session->setValue(0);
        m_impl->from->setDateTime(now.addDays(-days));
        m_impl->to->setDateTime(now.addSecs(60));
        m_impl->to->setProperty("edited", false);
        m_impl->bucket->setCurrentIndex(m_impl->bucket->findData(days == 7 ? 300000 : 60000));
        m_impl->query();
    };
    auto discardRange = [this] { m_impl->clearPreviousRange(); };
    for (auto *combo : {m_impl->subject, m_impl->device, m_impl->bucket})
        connect(combo, &QComboBox::activated, this, discardRange);
    connect(m_impl->session, &QSpinBox::valueChanged, this, discardRange);
    for (auto *edit : {m_impl->from, m_impl->to})
        connect(edit, &QDateTimeEdit::dateTimeChanged, this, [edit, discardRange] {
            if (edit->hasFocus()) discardRange();
        });
    connect(quick24, &QPushButton::clicked, this, [this, quickRange] {
        auto &d = *m_impl;
        if (d.previousRange) {
            const auto saved = *d.previousRange;
            d.clearPreviousRange();
            // 默认视图与近24小时都按分钟汇总，短测量回退时优先打开单次明细。
            if (saved.bucketMs == 60000) {
                const auto filter = d.currentFilter();
                const auto records = d.history->measurements(saved.session);
                for (const auto &record : records) {
                    if ((filter.subjectId && record.subjectId != filter.subjectId)
                        || (filter.deviceId && record.deviceId != filter.deviceId)
                        || record.end < saved.from.toMSecsSinceEpoch()
                        || record.start >= saved.to.toMSecsSinceEpoch()
                        || (!saved.session && !record.valid)) continue;
                    openSession(record.id);
                    return;
                }
            }
            d.from->setDateTime(saved.from);
            d.to->setDateTime(saved.to);
            d.to->setProperty("edited", saved.edited);
            d.session->setValue(saved.session);
            d.bucket->setCurrentIndex(d.bucket->findData(saved.bucketMs));
            d.query();
            return;
        }
        const Impl::PreviousRange saved{d.from->dateTime(), d.to->dateTime(), d.session->value(),
                                        d.bucket->currentData().toLongLong(), d.to->property("edited").toBool()};
        quickRange(1);
        d.previousRange = saved;
        d.quick24->setText(QStringLiteral("返回原图"));
    });
    connect(quick7, &QPushButton::clicked, this, [quickRange, discardRange] {
        discardRange();
        quickRange(7);
    });
    m_impl->reloadDirectory();
    m_impl->query();
}

void HistoryWorkspace::browseSubject(qint64 id)
{
    const auto record=chooseMeasurement(this,*m_impl->history,id);
    if(record) openSession(record->id);
}

qint64 HistoryWorkspace::selectedSession() const {return m_impl->session->value();}

void HistoryWorkspace::openSession(qint64 id)
{
    const auto rows=m_impl->history->measurements(id);
    if(id<1 || rows.isEmpty()){m_impl->message->setText("请选择已结束的实板测量。");return;}
    const auto &r=rows.first();
    m_impl->clearPreviousRange();
    selectMeasurement(r,m_impl->from,m_impl->to,m_impl->subject,m_impl->device,m_impl->session);
    m_impl->bucket->setCurrentIndex(r.end-r.start<=4900000?0:r.end-r.start<=24500000?1:3);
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
    QComboBox *subject = nullptr;
    QComboBox *device = nullptr;
    QSpinBox *session = nullptr;
    QComboBox *format = nullptr;
    QLineEdit *exportDir = nullptr;
    QLabel *condition = nullptr;
    QLabel *message = nullptr;
    QLabel *operatorHint = nullptr;
    QLabel *preview=nullptr;
    QLabel *previewTitle=nullptr;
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
            if(item.origin=="REAL") device->addItem(item.displayName, item.id);
    }

    services::HistoryFilter filter() const
    {
        services::HistoryFilter value;
        value.fromUtcMs = from->dateTime().toMSecsSinceEpoch();
        value.toUtcMs = to->dateTime().toMSecsSinceEpoch();
        value.origin = QStringLiteral("REAL");
        value.subjectId = subject->currentData().toLongLong();
        value.deviceId = device->currentData().toLongLong();
        value.sessionId = session->value();
        // 报告覆盖整个筛选区间，较长时间范围按整分钟扩大分桶。
        const auto span = value.toUtcMs - value.fromUtcMs;
        constexpr qint64 minute = 60000;
        constexpr qint64 capacity = 5000 * minute;
        value.bucketMs = qMax<qint64>(1, (span + capacity - 1) / capacity) * minute;
        value.page = 1;
        value.pageSize = 100;
        return value;
    }

    void refreshCondition()
    {
        const auto f = filter();
        preview->clear();
        preview->hide();
        previewTitle->setText("选择一次测量可预览原始与滤波波形。");
        if(f.sessionId>0){
            const auto h=reports->history();
            const auto records=h.measurements(f.sessionId);
            previewTitle->setText("当前条件下没有对应的测量记录。");
            if(!records.isEmpty()){
                const auto &r=records.first();
                if((!f.subjectId || f.subjectId==r.subjectId) && (!f.deviceId || f.deviceId==r.deviceId)){
                    const auto t=qMax(r.start,f.fromUtcMs);
                    const auto end=qMin(f.toUtcMs,qMin(r.end+1,t+10000));
                    const auto points=h.waveform(r.id,t,end);
                    if(!points.isEmpty()){
                        previewTitle->setText(QString("波形预览  ·  %1  ·  %2 Hz  ·  %3   —   %4    原始 ADC（蓝）  /  滤波值（绿）")
                            .arg(r.alias).arg(r.hz).arg(localTime(t),localTime(end)));
                        preview->setPixmap(QPixmap::fromImage(services::waveImage(points,t,end)));
                        preview->show();
                    }
                }
            }
        }
        condition->setText(QStringLiteral("本次条件：%1 至 %2（本地时间） · %3 · %4 · %5 · %6")
                               .arg(from->dateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")), to->dateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                                    QStringLiteral("实板测量"), subject->currentText(), device->currentText(),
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
    auto *header = new PageHeader(QStringLiteral("数据与报告导出"),
                                  QStringLiteral("选择监测记录，将 PDF 报告或 CSV 数据保存到本机"), this,
                                  QStringLiteral("本机导出"));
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
    m_impl->format->addItem("CSV 原始采样","RAW");
    m_impl->format->addItem("CSV 滤波与心率","PROCESSED");
    m_impl->format->addItem("CSV 告警与设备事件","ALERTS");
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
    m_impl->subject = new QComboBox(panel);
    m_impl->device = new QComboBox(panel);
    m_impl->session = new QSpinBox(panel);
    m_impl->session->setRange(0, 2147483647);
    m_impl->session->setSpecialValueText(QStringLiteral("全部会话"));
    for (QWidget *w : {static_cast<QWidget *>(m_impl->subject),
                        static_cast<QWidget *>(m_impl->device), static_cast<QWidget *>(m_impl->session)}) field(w);
    filters->addWidget(m_impl->subject, 2);
    filters->addWidget(m_impl->device, 3);
    filters->addWidget(m_impl->session, 1);
    m_impl->session->setObjectName("exportSession");
    auto *pick=makeButton("选择测量记录","secondary",{},panel);
    pick->setObjectName("pickReportSession");
    connect(pick,&QPushButton::clicked,this,[this]{
        auto r=chooseMeasurement(this,m_impl->reports->history(),m_impl->subject->currentData().toLongLong());
        if(r)openSession(r->id);
    });
    filters->addWidget(pick);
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
    m_impl->message = makeLabel(QStringLiteral("PDF 汇总监测结果，CSV 列出数据来源、采样序号、原始值、滤波结果、信号质量和会话版本。"),
                                QStringLiteral("muted"), panel);
    m_impl->message->setWordWrap(true);
    m_impl->message->setObjectName(QStringLiteral("reportMessageLabel"));
    main->addWidget(m_impl->message);
    m_impl->previewTitle=makeLabel("","bodyDark",panel);
    m_impl->previewTitle->setWordWrap(true);
    m_impl->preview=new QLabel(panel);
    m_impl->preview->setObjectName("reportWavePreview");
    m_impl->preview->setScaledContents(true);
    m_impl->preview->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    m_impl->preview->setMaximumHeight(225);
    main->addWidget(m_impl->previewTitle);
    main->addWidget(m_impl->preview,9);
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
    for (QComboBox *combo : {m_impl->subject, m_impl->device})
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

void ReportWorkspace::openAlertReport(const services::HistoryFilter &filter)
{
    m_impl->from->setDateTime(QDateTime::fromMSecsSinceEpoch(filter.fromUtcMs));
    m_impl->to->setDateTime(QDateTime::fromMSecsSinceEpoch(filter.toUtcMs));
    m_impl->to->setProperty("edited", true);
    m_impl->subject->setCurrentIndex(m_impl->subject->findData(filter.subjectId));
    m_impl->device->setCurrentIndex(m_impl->device->findData(filter.deviceId));
    m_impl->session->setValue(int(filter.sessionId));
    m_impl->format->setCurrentIndex(m_impl->format->findData("ALERTS"));
    m_impl->message->setText("已选异常报告，点击导出可保存该范围内的心率告警和设备事件。");
    m_impl->refreshCondition();
}

void ReportWorkspace::openSession(qint64 id)
{
    const auto rows=m_impl->reports->history().measurements(id);
    if(id<1 || rows.isEmpty()){m_impl->message->setText("请选择已结束的实板测量。");return;}
    selectMeasurement(rows.first(),m_impl->from,m_impl->to,m_impl->subject,m_impl->device,m_impl->session);
    m_impl->format->setCurrentIndex(m_impl->format->findData("PDF"));
    m_impl->message->clear();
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
