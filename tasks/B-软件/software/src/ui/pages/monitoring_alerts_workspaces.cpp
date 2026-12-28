#include "ui/pages/workspaces.h"

#include "services/acquisition_service.h"
#include "services/monitoring_analytics.h"
#include "services/monitoring_service.h"
#include "services/subject_device_service.h"
#include "ui/theme.h"
#include "ui/widgets/page_header.h"
#include "ui/widgets/ui_kit.h"

#include <QComboBox>
#include <QShowEvent>
#include <QCheckBox>
#include <QDateTime>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QMouseEvent>
#include <QPainterPath>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>
#include <QSignalBlocker>
#include <QProgressBar>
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
    if (state == QStringLiteral("RUNNING")) return QStringLiteral("采集中");
    if (state == QStringLiteral("PAUSED")) return QStringLiteral("已暂停");
    if (state == QStringLiteral("STARTING")) return QStringLiteral("正在启动");
    if (state == QStringLiteral("COMPLETED")) return QStringLiteral("采集完成");
    if (state == QStringLiteral("ABORTED") || state == QStringLiteral("ERROR")) return QStringLiteral("采集中止");
    if (state=="PREVIEW") return "实时预览";
    if (state=="PREVIEW_PAUSED") return "预览已暂停";
    if (state=="CHECKING") return "实板检查";
    if (state=="REVIEW") return "请确认";
    if (state == QStringLiteral("STOPPED")) return QStringLiteral("已停止");
    return QStringLiteral("等待测量");
}

class MonitorWave final : public QWidget {
public:
    explicit MonitorWave(QWidget *parent = nullptr) : QWidget(parent)
    {
        setMinimumHeight(260);
        setMouseTracking(true);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    void setPoints(const QVector<services::MonitorPoint> &points, const QString &origin, bool rawOnly)
    {
        m_points = points;
        m_origin = origin;
        m_rawOnly=rawOnly;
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
        const QRectF plot = QRectF(rect()).adjusted(59,54,-26,-64);
        p.setFont(QFont(QStringLiteral("Microsoft YaHei UI"),9));
        p.setPen(QColor("#C8E0ED"));
        p.drawText(16,26,QStringLiteral("幅度 / ADC   ·   ")+m_origin);
        auto legend=[&](int x,const QString &label,QColor color){
            p.setPen(QPen(color,2));
            p.drawLine(x,21,x+18,21);
            p.setPen(QColor("#C8E0ED"));
            p.drawText(x+24,26,label);
        };
        legend(width()-214,"原始 ADC",QColor("#8FB7FF"));
        if(!m_rawOnly)legend(width()-102,"滤波后",QColor("#4DE3D3"));
        int lo=0,hi=4095;
        if(!m_fullScale && !m_points.isEmpty()){
            double low=4095,high=0;
            for(const auto &q:m_points){
                low=qMin(low,qMin(q.rawAdc,q.filteredAdc));
                high=qMax(high,qMax(q.rawAdc,q.filteredAdc));
            }
            const double pad=qMax(50.,(high-low)*0.1);
            lo=qMax(0,int((low-pad)/50)*50);
            hi=qMin(4095,(int((high+pad)/50)+1)*50);
        }
        auto yAt=[&](double value){return plot.bottom()-(value-lo)/(hi-lo)*plot.height();};
        const auto end=m_points.isEmpty()?0:m_points.last().timeMs;
        auto xAt=[&](const services::MonitorPoint &q){return plot.right()-plot.width()*(end-q.timeMs)/8000.;};
        const QColor muted("#ABD0E0");
        const QPen grid(QColor(155,217,236,40),1);
        for(int i=0;i<=4;++i){
            const int v=qRound(lo+(hi-lo)*i/4.);
            const double y=yAt(v);
            p.setPen(grid);p.drawLine(QPointF(plot.left(),y),QPointF(plot.right(),y));
            p.setPen(muted);
            p.drawText(QRectF(1,y-11,plot.left()-10,22),Qt::AlignRight|Qt::AlignVCenter,QString::number(v));
        }
        for(int i=0;i<=8;++i){
            const double x=plot.left()+plot.width()*i/8.;
            p.setPen(grid);p.drawLine(QPointF(x,plot.top()),QPointF(x,plot.bottom()));
            p.setPen(muted);
            p.drawText(QRectF(x-24,plot.bottom()+5,48,21),Qt::AlignCenter,
                i==8?QStringLiteral("现在"):QString::number(i-8)+" s");
        }
        p.drawText(QRectF(15,height()-31,width()-30,21),Qt::AlignCenter,
            m_fullScale?"最近 8 秒   ·   全量程 0 – 4095   ·   双击自动缩放":"最近 8 秒   ·   悬停读数   ·   双击显示全量程");
        if(m_points.isEmpty()){
            p.drawText(plot,Qt::AlignCenter,"等待采样");
            return;
        }
        auto drawCurve=[&](bool filtered,QColor color,qreal weight){
            QPainterPath path;
            for(int i=0;i<m_points.size();++i){
                const auto &q=m_points[i];
                const QPointF pt(xAt(q),yAt(filtered?q.filteredAdc:q.rawAdc));
                if(!i || q.timeMs-m_points[i-1].timeMs>50)path.moveTo(pt);
                else path.lineTo(pt);
            }
            p.setPen(QPen(color,weight));p.drawPath(path);
        };
        drawCurve(false,QColor(143,183,255,m_rawOnly?255:160),1.4);
        if(!m_rawOnly)drawCurve(true,QColor("#4DE3D3"),2.1);
        if(plot.contains(m_mouse) && m_mouse.x()>=xAt(m_points.first())-1){
            auto nearest=std::min_element(m_points.cbegin(),m_points.cend(),[&](const auto &a,const auto &b){
                return qAbs(xAt(a)-m_mouse.x())<qAbs(xAt(b)-m_mouse.x());
            });
            const double x=xAt(*nearest),y=yAt(nearest->rawAdc);
            p.setPen(QPen(QColor("#FFE293"),1,Qt::DashLine));
            p.drawLine(QPointF(x,plot.top()),QPointF(x,plot.bottom()));
            p.drawLine(QPointF(plot.left(),y),QPointF(plot.right(),y));
            p.setBrush(QColor("#FFE293"));p.drawEllipse(QPointF(x,y),4,4);
            QString text=QStringLiteral("%1 s    ADC %2").arg((nearest->timeMs-end)/1000.,0,'f',3).arg(int(nearest->rawAdc));
            if(!m_rawOnly)text+=QStringLiteral("    滤波 %1").arg(nearest->filteredAdc,0,'f',1);
            const int tw=p.fontMetrics().horizontalAdvance(text)+20;
            QRectF box(qBound(plot.left(),x-tw/2,plot.right()-tw),y<plot.center().y()?plot.bottom()-36:plot.top()+6,tw,30);
            p.setPen(Qt::NoPen);p.setBrush(QColor("#F4FAFF"));p.drawRoundedRect(box,5,5);
            p.setPen(QColor("#123953"));p.drawText(box,Qt::AlignCenter,text);
        }
    }

    void mouseMoveEvent(QMouseEvent *e) override {m_mouse=e->position();update();}
    void leaveEvent(QEvent *) override {m_mouse={-1,-1};update();}
    void mouseDoubleClickEvent(QMouseEvent *) override {m_fullScale=!m_fullScale;update();}

private:
    QPointF m_mouse{-1,-1};
    bool m_fullScale=false;
    QString m_origin;
    bool m_rawOnly=false;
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
    QComboBox *port = nullptr;
    QSpinBox *duration = nullptr;
    QCheckBox *consent = nullptr;
    QComboBox *mode = nullptr;
    QLabel *modeHint = nullptr;
    bool previewMode() const { return real() && mode->currentData()=="PREVIEW"; }
    QFormLayout *form = nullptr;
    QComboBox *subjectCombo = nullptr;
    bool real() const { return deviceCombo->currentData().toLongLong()==-2; }
    void showSource() {
        const bool hw=real();
        form->setRowVisible(port,hw);
        form->setRowVisible(scenarioCombo,!hw);
        form->setRowVisible(seedSpin,!hw);
        form->setRowVisible(mode,hw);
        form->setRowVisible(duration,!previewMode());
        form->setRowVisible(subjectCombo,!previewMode());
        consent->setVisible(hw && !previewMode());
        ruleLabel->setVisible(!previewMode());
        if (!monitoring->monitoringActive()) {
            messageLabel->setProperty("validation",QString());
            refreshControls(monitoring->snapshot().state);
        }
    }
    QComboBox *deviceCombo = nullptr;
    QComboBox *scenarioCombo = nullptr;
    QSpinBox *seedSpin = nullptr;
    QPushButton *startButton = nullptr;
    QPushButton *pauseButton = nullptr;
    QPushButton *stopButton = nullptr;
    QLabel *statePill = nullptr;
    QLabel *bpmLabel = nullptr;

    QLabel *qualityLabel = nullptr;
    QLabel *rawLabel = nullptr;
    QLabel *rateLabel = nullptr;
    QLabel *windowLabel = nullptr;
    QLabel *detailLabel = nullptr;
    QProgressBar *progress = nullptr;
    int windowMs = 6000;
    int configuredHz = 100;
    QLabel *messageLabel = nullptr;
    QLabel *configLabel = nullptr;
    QLabel *ruleLabel = nullptr;
    QLabel *countersLabel = nullptr;
    MonitorWave *wave = nullptr;
    QTimer *timer = nullptr;
    QString previousState = QStringLiteral("IDLE");

    void refreshDirectory()
    {
        const QSignalBlocker blockDevices(deviceCombo);
        const QSignalBlocker blockSubjects(subjectCombo);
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
        deviceCombo->addItem("实板 · PLS00001",-2);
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
            windowMs=c.hrWindowMs;configuredHz=c.samplingRateHz;
            configLabel->setText(QStringLiteral("配置 v%1 · %2 Hz · %3 · %4 ms 窗口 · %5–%6 BPM%7")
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
        const bool review=state=="REVIEW";
        const bool checking=state=="CHECKING" || review;
        const bool paused=state=="PAUSED" || state=="PREVIEW_PAUSED";
        const bool active=state=="RUNNING" || state=="PREVIEW" || paused;
        const bool busy=active || checking || state=="STARTING" || monitoring->monitoringActive() || monitoring->isRunning();
        const bool preview=previewMode();
        const bool authorized=!real() || preview || consent->isChecked();
        startButton->setEnabled(review || (!busy && authorized));
        startButton->setText(review?"确认并采集":checking?"校准中…":state=="STARTING"?"连接中…":
                             preview?"开始预览":real()?"开始校准":"开始监测");
        startButton->setToolTip(!authorized?"请先勾选下方教学授权确认":
                                preview?"连接设备，实时计算脉率，不写入测量数据":"检查波形后开始正式测量");
        port->setEnabled(!busy);
        mode->setEnabled(!busy);
        consent->setEnabled(!busy);
        duration->setEnabled(!busy);
        pauseButton->setEnabled(active);
        pauseButton->setText(paused?"继续采集":"暂停采集");
        pauseButton->setToolTip(active?"暂停时停止产生新样本，继续时重新预热":"开始预览或正式采集后可暂停");
        stopButton->setEnabled(busy);
        stopButton->setText(checking?"取消校准":preview?"结束预览":"结束监测");
        modeHint->setText(!real()?"模拟数据写入本机教学库，不访问实板。":
            review?"请核对波形。确认后开始计时并保存，取消则不创建测量会话。":
            checking?"正在检查波形，检查段不写入正式会话。":
            preview?"只看波形与脉率，不保存测量数据。需要保存请先结束预览，切换为正式测量。":
            !authorized?"请先勾选上方确认项，再点击「开始校准」。":
            "校准完成后点击「确认并采集」。测量结果保存在本机。");
        const bool editable=!busy;
        subjectCombo->setEnabled(editable);
        deviceCombo->setEnabled(editable);
        scenarioCombo->setEnabled(editable);
        seedSpin->setEnabled(editable);
    }

    void poll()
    {
        const services::MonitorSnapshot snap = monitoring->snapshot();
        if (snap.state != previousState) {
            if(snap.state=="STOPPED" || snap.state=="COMPLETED" || snap.state=="ERROR")
                consent->setChecked(false);
            previousState = snap.state;
            refreshControls(snap.state);
            refreshConfigHint();
        }
        if(!monitoring->monitoringActive() && !monitoring->isRunning() && !deviceCombo->isEnabled())refreshControls(snap.state);
        QString tag=monitoringStateText(snap.state);
        if(snap.origin=="REAL" && monitoring->monitoringActive())tag+=" · "+snap.deviceName;
        statePill->setText(tag);
        bpmLabel->setText(snap.heartRateBpm ? QString::number(*snap.heartRateBpm, 'f', 0) : QStringLiteral("--"));
        const bool previewing=snap.state=="PREVIEW" || snap.state=="PREVIEW_PAUSED";
        const bool checking=snap.state=="CHECKING" || snap.state=="REVIEW";
        const bool running=snap.state=="PREVIEW" || snap.state=="RUNNING";
        const bool missing=snap.heartRateStatus=="NO_DATA";
        const int hz=snap.samplingRateHz>0 && (running||checking)?snap.samplingRateHz:configuredHz;
        const int total=(running||checking) && snap.windowSamples>0?snap.windowSamples:(windowMs*hz+500)/1000;
        const int count=(running||checking)?qBound(0,snap.collected,total):0;
        const bool ready=running && count==total && total>0;
        const bool valid=ready && snap.heartRateBpm.has_value();
        const bool rejected=running && !missing && !snap.resetReason.isEmpty();
        const QString label=snap.state=="PAUSED" || snap.state=="PREVIEW_PAUSED"?"已暂停":missing?"已断流":rejected?(snap.resetReason.size()<=6?snap.resetReason:"信号异常"):snap.state=="REVIEW"?"待确认":checking?"检查中":!running?"待测":!ready?"预热中":
            valid?(snap.qualityGrade=="GOOD"?"良好":"可用"):"信号不足";
        qualityLabel->setText(label+(ready && snap.qualityScore?QStringLiteral("  %1 分").arg(*snap.qualityScore,0,'f',0):QString()));
        qualityLabel->setStyleSheet(QStringLiteral("font-size:18px;font-weight:600;color:%1;")
            .arg(valid?"#067866":missing||rejected||(ready&&!valid)?"#AE521B":"#285579"));
        if(!valid)bpmLabel->setText("—");
        rawLabel->setText((running||checking)&&!snap.recentPoints.isEmpty()?QString::number(int(snap.recentPoints.last().rawAdc)):"—");
        rateLabel->setText(snap.measuredHz>0?QString::number(snap.measuredHz,'f',1)+" Hz":"—");
        windowLabel->setText(QStringLiteral("%1   %2 / %3 秒     ·     %4 / %5 点")
            .arg(ready?"分析窗":rejected && !count?"已重置":"预热").arg(double(count)/hz,0,'f',1).arg(double(total)/hz,0,'f',1).arg(count).arg(total));
        if(checking)windowLabel->setText(QStringLiteral("校准检查    %1 / %2 点    ·    %3")
            .arg(count).arg(total).arg(snap.state=="REVIEW"?"等待确认":"校准数据不计入测量"));
        progress->setRange(0,total);progress->setValue(count);
        detailLabel->setText(QStringLiteral("幅度（峰峰值）    %2 ADC\n原码范围    %1\n检测主峰    %3     ·     采样缺口    %4 处")
            .arg(snap.adcMin<0?"—":QStringLiteral("%1 – %2").arg(snap.adcMin).arg(snap.adcMax))
            .arg(snap.adcMin<0?"—":QString::number(snap.adcMax-snap.adcMin))
            .arg(ready?QString::number(snap.detectedBeats):"—").arg(snap.gapsDetected));
        countersLabel->setText(previewing?QStringLiteral("实时预览    ·    已接收 %1 点    ·    不保存测量数据").arg(snap.samplesReceived):
            snap.sessionId<0?QStringLiteral("信号质量分反映波形可用性，不能用于判断医学准确率。"):
            QStringLiteral("会话 #%1    ·    原始 %2    ·    滤波 %3    ·    结果 %4    ·    告警 %5")
            .arg(snap.sessionId).arg(snap.rawPersisted).arg(snap.filteredPersisted).arg(snap.resultsPersisted).arg(snap.alertsTriggered));
        QString status = snap.summary.isEmpty()?snap.message:snap.summary;
        if(snap.state=="RUNNING" || snap.state=="PAUSED"){
            status=QStringLiteral("%1 秒 · %2 · 缺口 %3 处").arg(snap.elapsedMs/1000)
                .arg(snap.durationSeconds ? QStringLiteral("剩余 %1 秒").arg(qMax<qint64>(0,snap.durationSeconds-snap.elapsedMs/1000)) : QStringLiteral("连续监测"))
                .arg(snap.gapsDetected);
            if(snap.measuredHz>0)status+=QStringLiteral(" · 实测 %1 Hz").arg(snap.measuredHz,0,'f',1);
            if(snap.heartRateStatus=="NO_DATA")status=snap.message;
            else if(!snap.heartRateBpm)status+=" · "+snap.qualityMessage;
        }
        if(snap.state=="PREVIEW" && !missing)status=!ready?"正在积累连续样本，请保持手指静止。":snap.qualityMessage;
        if(snap.state=="PAUSED" || snap.state=="PREVIEW_PAUSED")status=snap.message;
        if(rejected)status=snap.resetReason+(count?" · 已重置，正在重新预热":" · 已重置，等待稳定信号");
        if (!snap.alertNotice.isEmpty()) status += QStringLiteral(" · ") + snap.alertNotice;
        if(!messageLabel->property("validation").toString().isEmpty())status=messageLabel->property("validation").toString();
        messageLabel->setText(status.isEmpty() ? QStringLiteral("选择来源与测量时长，实板测量前请确认接线并保持手指静止。") : status);
        wave->setPoints(snap.recentPoints,snap.state=="IDLE"?(real()?"REAL":"SIMULATED"):snap.origin,checking);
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
        QStringLiteral("USB 与蓝牙串口 · 原始波形、信号质量与脉率估算"),
        this, QString());
    m_impl->startButton = makeButton(QStringLiteral("开始监测"), QStringLiteral("primary"), QStringLiteral("play"), this);
    m_impl->startButton->setObjectName(QStringLiteral("monitoringStartButton"));
    setStyleSheet("QPushButton#monitoringStartButton:disabled,QPushButton#monitoringPauseButton:disabled,"
                  "QPushButton#monitoringStopButton:disabled{background:#EDF1F6;color:#7889A0;border:1px solid #D8E0EB;}");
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
    top->addWidget(makeLabel(QStringLiteral("实时脉率与信号质量"), QStringLiteral("cardTitle"), summary));
    top->addStretch();
    m_impl->statePill = makePill(QStringLiteral("等待测量"), QStringLiteral("neutral"), summary);
    top->addWidget(m_impl->statePill);
    summaryLayout->addLayout(top);
    auto *readings=new QHBoxLayout;
    readings->setSpacing(15);
    auto metric=[&](const QString &caption,const QString &name,int size,int stretch){
        auto *column=new QVBoxLayout;
        column->setSpacing(3);
        column->addWidget(makeLabel(caption,"muted",summary));
        auto *value=new QLabel("—",summary);
        value->setObjectName(name);
        value->setMinimumHeight(44);
        value->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#075E73;").arg(size));
        column->addWidget(value);
        readings->addLayout(column,stretch);
        return value;
    };
    m_impl->bpmLabel=metric("光学脉率 / BPM","monitoringBpmLabel",36,5);
    m_impl->qualityLabel=metric("信号判定","signalVerdict",18,6);
    m_impl->rawLabel=metric("原始 ADC","currentAdc",24,4);
    m_impl->rateLabel=metric("实测采样率","observedRate",22,5);
    summaryLayout->addLayout(readings);
    m_impl->windowLabel=makeLabel("等待采集","bodyDark",summary);
    m_impl->windowLabel->setObjectName("warmupText");
    summaryLayout->addWidget(m_impl->windowLabel);
    m_impl->progress=new QProgressBar(summary);
    m_impl->progress->setTextVisible(false);
    m_impl->progress->setFixedHeight(7);
    m_impl->progress->setStyleSheet("QProgressBar{border:0;background:#D5E4F6;border-radius:3px;}QProgressBar::chunk{background:#0BAA95;border-radius:3px;}");
    summaryLayout->addWidget(m_impl->progress);
    m_impl->messageLabel = makeLabel(QStringLiteral("选择来源与测量时长，实板测量前请确认接线并保持手指静止。"),
                                     QStringLiteral("muted"), summary);
    m_impl->messageLabel->setObjectName("monitoringMessage");
    m_impl->messageLabel->setWordWrap(true);
    m_impl->messageLabel->setMinimumHeight(24);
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
    auto *form = m_impl->form = new QFormLayout;
    m_impl->port=new QComboBox(setup);
    m_impl->port->setEditable(true);
    m_impl->port->setObjectName("hardwarePort");
    m_impl->port->addItems({"COM5","COM7"});
    m_impl->port->setToolTip("USB 常用 COM5，蓝牙传出常用 COM7。可输入其他端口。");
    m_impl->duration=new QSpinBox(setup);
    m_impl->duration->setRange(0,86400);
    m_impl->duration->setSpecialValueText("连续监测");
    m_impl->duration->setSuffix(" 秒");
    m_impl->duration->setValue(60);
    m_impl->duration->setObjectName("durationSeconds");
    for(auto *field : {static_cast<QWidget*>(m_impl->port),static_cast<QWidget*>(m_impl->duration)})prepareField(field);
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
    for(auto *field:setup->findChildren<QWidget*>()){
        if(qobject_cast<QComboBox*>(field)||qobject_cast<QSpinBox*>(field))field->setMinimumHeight(34);
    }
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
    form->addRow(makeLabel(QStringLiteral("采集设备"), QStringLiteral("muted"), setup), m_impl->deviceCombo);
    form->addRow(makeLabel(QStringLiteral("模拟场景"), QStringLiteral("muted"), setup), m_impl->scenarioCombo);
    form->addRow(makeLabel(QStringLiteral("随机种子"), QStringLiteral("muted"), setup), m_impl->seedSpin);
    m_impl->mode=new QComboBox(setup);
    prepareField(m_impl->mode);
    m_impl->mode->setObjectName("hardwareMode");
    m_impl->mode->setMinimumHeight(36);
    m_impl->mode->addItem("实时预览 · 不保存","PREVIEW");
    m_impl->mode->addItem("正式测量 · 校准后保存","MEASURE");
    form->insertRow(0,"工作模式",m_impl->mode);
    form->addRow("实板串口",m_impl->port);
    form->addRow("时长 · 0 为连续",m_impl->duration);
    setupLayout->addLayout(form);
    m_impl->consent=new QCheckBox("教师指导下已确认接线与教学授权",setup);
    m_impl->consent->setObjectName("hardwareConsent");
    setupLayout->addWidget(m_impl->consent);
    m_impl->consent->setStyleSheet("QCheckBox#hardwareConsent{spacing:9px;padding:6px;color:#20476D;}"
        "QCheckBox#hardwareConsent::indicator{width:18px;height:18px;background:white;border:2px solid #547395;border-radius:4px;}"
        "QCheckBox#hardwareConsent::indicator:checked{background:#087868;border:3px solid #96E2D9;}");
    m_impl->modeHint=makeLabel("","bodyDark",setup);
    m_impl->modeHint->setObjectName("modeHint");
    m_impl->modeHint->setWordWrap(true);
    setupLayout->addWidget(m_impl->modeHint);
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
    auto *note = makeLabel(QStringLiteral("USB 常用 COM5，蓝牙传出常用 COM7。请先关闭独立波形工具。仅用于教学观察。"),
                           QStringLiteral("bodyDark"), notice);
    note->setWordWrap(true);
    noticeLayout->addWidget(note);
    setupLayout->addWidget(notice);
    right->addWidget(setup);
    auto *signalCard=makeCard("card",this);
    auto *details=new QVBoxLayout(signalCard);
    details->setContentsMargins(20,14,20,16);
    details->addWidget(makeLabel("采样详情 · 近 1 秒幅度","cardTitle",signalCard));
    m_impl->detailLabel=makeLabel("等待采集","bodyDark",signalCard);
    m_impl->detailLabel->setWordWrap(true);
    details->addWidget(m_impl->detailLabel);
    right->addWidget(signalCard);
    right->addStretch();
    columns->addLayout(right, 4);
    contentLayout()->addLayout(columns, 1);
    theme::addShadow(summary, 30, 8, 18);

    auto launch = [this]() {
        Impl &d = *m_impl;
        const bool preview=d.previewMode();
        if (d.monitoring->monitoringActive()){
            if(d.monitoring->snapshot().state=="REVIEW"){d.startButton->setEnabled(false);d.monitoring->confirmSignal();}
            return;
        }
        auto report=[&d](const QString &reason){
            d.messageLabel->setText(reason);
            d.messageLabel->setProperty("validation",reason);
        };
        d.messageLabel->setProperty("validation",QString());
        if(d.real() && !preview && !d.consent->isChecked()){
            report("请先确认教师指导、探头接线和教学授权。");return;
        }
        const auto selected=d.deviceCombo->currentData();
        const auto subject=d.subjectCombo->currentData();
        d.refreshDirectory();
        if(selected!=d.deviceCombo->currentData() || (!preview && subject!=d.subjectCombo->currentData())){
            report("目录已变化，请重新选择设备和受测者。");return;
        }
        const int si = d.subjectCombo->currentIndex();
        const int di = d.deviceCombo->currentIndex();
        if ((!preview && (si < 0 || si >= d.subjects.size())) || di < 0 || (!d.real() && di >= d.devices.size())) {
            report("请先在受测者与设备管理中启用教学假名与设备。");
            return;
        }
        QString error;
        const auto loaded = d.acquisition->latestConfig(&error);
        if (!loaded) {
            report(QStringLiteral("无法开始：请先在“连接与校准”保存有效配置。 ") + error);
            return;
        }
        services::MonitorRequest request;
        if(!preview)request.subject = d.subjects.at(si);
        if(d.real()){
            auto registered=d.directory->registerPulseDevice(QDateTime::currentMSecsSinceEpoch());
            if(!registered){report(registered.message);return;}
            for(const auto &item:d.directory->devices())
                if(item.origin=="REAL" && item.deviceCode=="PLS00001")request.device=item;
            request.port=d.port->currentText().trimmed().toUpper();
            request.checkOnly=preview;
        } else request.device = d.devices.at(di);
        request.durationSeconds=preview?0:d.duration->value();
        request.config = loaded->config;
        request.configSnapshotId = loaded->snapshot.id;
        request.scenario = d.scenarioCombo->currentData().toString();
        request.seed = static_cast<quint32>(d.seedSpin->value());
        if (!d.monitoring->startMonitoring(request, &error)) {
            report(QStringLiteral("无法开始：") + error);
            return;
        }
        d.previousState = QStringLiteral("FORCE");
        d.poll();
    };
    connect(m_impl->startButton,&QPushButton::clicked,this,launch);
    auto changeMode=[this]{
        m_impl->consent->setChecked(false);
        m_impl->showSource();
    };
    connect(m_impl->deviceCombo,&QComboBox::currentIndexChanged,this,changeMode);
    connect(m_impl->mode,&QComboBox::currentIndexChanged,this,changeMode);
    connect(m_impl->port,&QComboBox::currentTextChanged,this,changeMode);
    connect(m_impl->subjectCombo,&QComboBox::currentIndexChanged,this,changeMode);
    connect(m_impl->consent,&QCheckBox::toggled,this,[this](bool checked){
        m_impl->consent->setText(checked?"已确认接线与教学授权":"教师指导下已确认接线与教学授权");
        m_impl->showSource();
    });
    connect(m_impl->pauseButton, &QPushButton::clicked, this, [this] {
        const QString state = m_impl->monitoring->snapshot().state;
        if (state=="PAUSED" || state=="PREVIEW_PAUSED") m_impl->monitoring->requestResume();
        else if (state=="RUNNING" || state=="PREVIEW") m_impl->monitoring->requestPause();
    });
    connect(m_impl->stopButton, &QPushButton::clicked, this, [this] { m_impl->monitoring->requestStop(); });
    m_impl->timer = new QTimer(this);
    m_impl->timer->setInterval(50);
    connect(m_impl->timer, &QTimer::timeout, this, [this] { m_impl->poll(); });
    m_impl->timer->start();
    m_impl->refreshDirectory();
    m_impl->showSource();
    m_impl->refreshConfigHint();
    m_impl->refreshControls(QStringLiteral("IDLE"));
}

void MonitoringWorkspace::showEvent(QShowEvent *event)
{
    PreviewPage::showEvent(event);
    if(!m_impl->monitoring->monitoringActive()){
        m_impl->refreshDirectory();
        m_impl->refreshConfigHint();
        m_impl->showSource();
    }
}

MonitoringWorkspace::~MonitoringWorkspace() = default;

} // namespace pulselab::ui
