#include "ui/pages/connection_page.h"

#include "services/monitoring_service.h"
#include <QSettings>
#include <QTimer>
#include <QSignalBlocker>
#include "services/acquisition_service.h"
#include "services/subject_device_service.h"
#include "ui/theme.h"
#include "ui/widgets/icon_label.h"
#include "ui/widgets/page_header.h"
#include "ui/widgets/ui_kit.h"
#include "ui/widgets/visual_widgets.h"

#include <QComboBox>
#include <QDialog>
#include <QShortcut>
#include <QCoreApplication>
#include <QDateTime>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSizePolicy>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyle>
#include <QTimeZone>
#include <QVBoxLayout>

namespace pulselab::ui {

class SourceScope final : public QWidget {
public:
    explicit SourceScope(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setObjectName(QStringLiteral("sourceScope"));
        setMinimumHeight(132);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
    }

    void display(const QVector<services::MonitorPoint> &points)
    {
        m_values.clear();
        for(const auto &p:points) m_values.append(int(p.rawAdc));
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath clip;
        clip.addRoundedRect(bounds, 16, 16);
        painter.setClipPath(clip);
        QLinearGradient background(0, 0, width(), height());
        background.setColorAt(0.0, QColor(QStringLiteral("#102B50")));
        background.setColorAt(0.55, QColor(QStringLiteral("#0E465A")));
        background.setColorAt(1.0, QColor(QStringLiteral("#0D6970")));
        painter.fillPath(clip, background);

        QPen gridPen(QColor(194, 236, 246, 30));
        gridPen.setWidthF(1.0);
        painter.setPen(gridPen);
        for (int line = 1; line < 6; ++line) {
            const qreal x = bounds.width() * line / 6.0;
            painter.drawLine(QPointF(x, 0), QPointF(x, height()));
        }
        for (int line = 1; line < 4; ++line) {
            const qreal y = bounds.height() * line / 4.0;
            painter.drawLine(QPointF(0, y), QPointF(width(), y));
        }

        QFont captionFont(QStringLiteral("Segoe UI"));
        captionFont.setPixelSize(10);
        captionFont.setWeight(QFont::DemiBold);
        painter.setFont(captionFont);
        painter.setPen(QColor(206, 239, 247, 158));
        painter.drawText(QRectF(16, 10, width() - 32, 18), Qt::AlignLeft | Qt::AlignVCenter,
                         QStringLiteral("原始 ADC  ·  0–4095"));

        const QRectF plot = bounds.adjusted(16, 34, -16, -14);
        if (m_values.size() < 2) {
            QFont emptyFont(QStringLiteral("Microsoft YaHei UI"));
            emptyFont.setPixelSize(12);
            painter.setFont(emptyFont);
            painter.setPen(QColor(217, 242, 248, 185));
            painter.drawText(plot, Qt::AlignCenter,
                             QStringLiteral("连接设备后显示实时波形"));
            return;
        }

        const qreal slotCount = m_values.size();
        auto xFor = [&](int index) {
            return plot.left() + plot.width() * index / (slotCount - 1);
        };
        auto yFor = [&](int value) {
            return plot.bottom() - plot.height() * (static_cast<qreal>(value) / 4095.0);
        };

        QPainterPath line;
        bool hasPoint = false;
        QPointF previous;
        for (int index = 0; index < m_values.size(); ++index) {
            const int value = m_values.at(index);
            if (value < 0) {
                hasPoint = false;
                continue;
            }
            const QPointF point(xFor(index), yFor(value));
            if (!hasPoint) {
                line.moveTo(point);
                hasPoint = true;
            } else {
                line.lineTo(point);
            }
            previous = point;
        }
        Q_UNUSED(previous);
        QPen glow(QColor(QStringLiteral("#6CE6EE")));
        glow.setWidthF(5.0);
        glow.setColor(QColor(108, 230, 238, 42));
        painter.setPen(glow);
        painter.drawPath(line);
        QPen trace(QColor(QStringLiteral("#7DF1F0")));
        trace.setWidthF(1.8);
        trace.setJoinStyle(Qt::RoundJoin);
        trace.setCapStyle(Qt::RoundCap);
        painter.setPen(trace);
        painter.drawPath(line);
    }

private:
    QVector<int> m_values;
};

namespace {

QFrame *makeStepCard(QWidget *parent,
                     const QString &number,
                     const QString &foreground,
                     const QString &background,
                     const QString &title,
                     const QString &description,
                     const QString &tone)
{
    auto *card = makeCard(QStringLiteral("card"), parent);
    card->setMinimumHeight(108);
    auto *layout = new QHBoxLayout(card);
    layout->setContentsMargins(20, 17, 20, 17);
    layout->setSpacing(13);
    layout->addWidget(makeNumberBadge(number, foreground, background, 38, card), 0, Qt::AlignTop);

    auto *text = new QVBoxLayout;
    text->setContentsMargins(0, 0, 0, 0);
    text->setSpacing(6);
    auto *titleRow = new QHBoxLayout;
    titleRow->setContentsMargins(0, 0, 0, 0);
    titleRow->setSpacing(8);
    titleRow->addWidget(makeLabel(title, QStringLiteral("itemTitle"), card));
    titleRow->addStretch();
    titleRow->addWidget(makePill(QStringLiteral("待开始"), tone, card));
    text->addLayout(titleRow);
    auto *body = makeLabel(description, QStringLiteral("body"), card);
    body->setWordWrap(true);
    text->addWidget(body);
    text->addStretch();
    layout->addLayout(text, 1);
    return card;
}

} // namespace

ConnectionPage::ConnectionPage(QWidget *parent)
    : PreviewPage(QStringLiteral("page_connection"), parent)
{
    buildPreviewFallback();
}

ConnectionPage::ConnectionPage(services::AcquisitionService &acquisition,
                               services::SubjectDeviceService &directory,
                               QWidget *parent)
    : PreviewPage(QStringLiteral("page_connection"), parent)
    , m_acquisition(&acquisition)
    , m_directory(&directory)
{
    buildWorkspace(acquisition, directory);
}

ConnectionPage::~ConnectionPage() = default;

void ConnectionPage::buildPreviewFallback()
{
    auto *header = new PageHeader(
        QStringLiteral("设备连接与校准"),
        QStringLiteral("先确认数据来源与设备状态，完成校准后再开始采集"),
        this);
    contentLayout()->addWidget(header);

    auto *top = new QHBoxLayout;
    top->setContentsMargins(0, 0, 0, 0);
    top->setSpacing(18);

    // ---- Blue/teal hero ----------------------------------------------------
    auto *hero = new ConnectionHero(this);
    auto *heroLayout = new QVBoxLayout(hero);
    heroLayout->setContentsMargins(31, 28, 31, 29);
    heroLayout->setSpacing(0);
    heroLayout->addWidget(makePill(QStringLiteral("等待连接"), QStringLiteral("glass"), hero),
                          0, Qt::AlignLeft);
    heroLayout->addSpacing(15);
    auto *heroTitle = makeLabel(QStringLiteral("让每一次测量\n从可靠的连接开始"),
                                QStringLiteral("heroTitle"), hero);
    heroLayout->addWidget(heroTitle);
    heroLayout->addSpacing(10);
    auto *heroBody = makeLabel(
        QStringLiteral("选择 USB 或蓝牙串口，\n完成连接与校准后再开始采集。"),
        QStringLiteral("heroBody"), hero);
    heroLayout->addWidget(heroBody);
    heroLayout->addStretch(1);
    auto *connectButton = makeButton(QStringLiteral("开始连接"), QStringLiteral("hero"),
                                     QStringLiteral("arrow-right"), hero);
    connectButton->setMinimumWidth(144);
    heroLayout->addWidget(connectButton, 0, Qt::AlignLeft);
    top->addWidget(hero, 7);

    // ---- Calibration status ------------------------------------------------
    auto *calibration = makeCard(QStringLiteral("card"), this);
    auto *calLayout = new QVBoxLayout(calibration);
    calLayout->setContentsMargins(24, 22, 24, 21);
    calLayout->setSpacing(0);
    auto *calTop = new QHBoxLayout;
    calTop->setContentsMargins(0, 0, 0, 0);
    calTop->addWidget(makeLabel(QStringLiteral("校准状态"), QStringLiteral("cardTitle"),
                                calibration));
    calTop->addStretch();
    calTop->addWidget(makePill(QStringLiteral("未校准"), QStringLiteral("amber"), calibration));
    calLayout->addLayout(calTop);
    calLayout->addStretch(1);
    auto *dial = new OrbIllustration(QStringLiteral("sliders"),
                                     QColor(QStringLiteral("#E2A038")),
                                     QColor(QStringLiteral("#FFF0D2")), 136, calibration);
    calLayout->addWidget(dial, 0, Qt::AlignHCenter);
    calLayout->addSpacing(7);
    auto *calTitle = makeLabel(QStringLiteral("开始监测前，请先完成校准"),
                               QStringLiteral("emptyTitle"), calibration);
    calTitle->setAlignment(Qt::AlignHCenter);
    calLayout->addWidget(calTitle);
    calLayout->addSpacing(6);
    auto *calBody = makeLabel(
        QStringLiteral("校准时请保持手指稳定，信号检查通过后再确认波形。"),
        QStringLiteral("emptyBody"), calibration);
    calBody->setWordWrap(true);
    calBody->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    calLayout->addWidget(calBody, 0, Qt::AlignHCenter);
    calLayout->addStretch(1);
    auto *calNote = makeCard(QStringLiteral("softWarmCard"), calibration);
    auto *noteLayout = new QHBoxLayout(calNote);
    noteLayout->setContentsMargins(13, 10, 13, 10);
    noteLayout->setSpacing(8);
    noteLayout->addWidget(new IconLabel(QStringLiteral("info"),
                                        QColor(QStringLiteral("#C98B35")), 18, calNote),
                          Qt::AlignTop);
    auto *noteText = makeLabel(
        QStringLiteral("连接实板后检查波形和采样频率。"),
        QStringLiteral("warnBody"), calNote);
    noteText->setWordWrap(true);
    noteLayout->addWidget(noteText, 1);
    calLayout->addWidget(calNote);
    top->addWidget(calibration, 5);
    contentLayout()->addLayout(top, 1);

    // ---- Three preparation steps ------------------------------------------
    auto *stepsHeader = new QHBoxLayout;
    stepsHeader->setContentsMargins(0, 0, 0, 0);
    stepsHeader->setSpacing(10);
    stepsHeader->addWidget(makeLabel(QStringLiteral("准备流程"), QStringLiteral("sectionTitle"), this));
    stepsHeader->addStretch();
    stepsHeader->addWidget(makeLabel(QStringLiteral("按顺序完成，再进入实时脉搏监测"),
                                     QStringLiteral("muted"), this));
    contentLayout()->addLayout(stepsHeader);

    auto *steps = new QHBoxLayout;
    steps->setContentsMargins(0, 0, 0, 0);
    steps->setSpacing(11);
    steps->addWidget(makeStepCard(
        this, QStringLiteral("01"), QStringLiteral("#2E6FEA"), QStringLiteral("#EAF2FF"),
        QStringLiteral("选择数据源"),
        QStringLiteral("核对设备编号和串口。"),
        QStringLiteral("blue")), 1);
    auto *arrow1 = new IconLabel(QStringLiteral("arrow-right"),
                                QColor(QStringLiteral("#A7B8D0")), 18, this);
    steps->addWidget(arrow1);
    steps->addWidget(makeStepCard(
        this, QStringLiteral("02"), QStringLiteral("#159DAE"), QStringLiteral("#E1F7FA"),
        QStringLiteral("核对设备与连接"),
        QStringLiteral("确认设备登记信息与通信链路状态。"),
        QStringLiteral("cyan")), 1);
    auto *arrow2 = new IconLabel(QStringLiteral("arrow-right"),
                                QColor(QStringLiteral("#A7B8D0")), 18, this);
    steps->addWidget(arrow2);
    steps->addWidget(makeStepCard(
        this, QStringLiteral("03"), QStringLiteral("#6A66DB"), QStringLiteral("#EEEFFF"),
        QStringLiteral("完成校准并开始"),
        QStringLiteral("校准通过后，再开启一次教学监测。"),
        QStringLiteral("violet")), 1);
    contentLayout()->addLayout(steps);

    // ---- Readiness strip ---------------------------------------------------
    auto *checklist = makeCard(QStringLiteral("softBlueCard"), this);
    auto *checkLayout = new QHBoxLayout(checklist);
    checkLayout->setContentsMargins(17, 11, 17, 11);
    checkLayout->setSpacing(9);
    checkLayout->addWidget(new IconLabel(QStringLiteral("shield"),
                                         QColor(QStringLiteral("#4778DF")), 19, checklist));
    checkLayout->addWidget(makeLabel(QStringLiteral("开始前检查"), QStringLiteral("bodyDark"),
                                     checklist));
    checkLayout->addSpacing(10);
    const QList<QPair<QString, QString>> checks = {
        {QStringLiteral("设备登记"), QStringLiteral("待完成")},
        {QStringLiteral("通信链路"), QStringLiteral("未连接")},
        {QStringLiteral("校准状态"), QStringLiteral("未校准")}
    };
    for (const auto &check : checks) {
        checkLayout->addWidget(makeLabel(check.first, QStringLiteral("muted"), checklist));
        checkLayout->addWidget(makePill(check.second, QStringLiteral("neutral"), checklist));
        if (check.first != checks.last().first) {
            checkLayout->addSpacing(10);
        }
    }
    checkLayout->addStretch();
    checkLayout->addWidget(makeLabel(QStringLiteral("数据源尚未选择"), QStringLiteral("muted"),
                                     checklist));
    contentLayout()->addWidget(checklist);

    connect(connectButton, &QPushButton::clicked, this, [this] {
        notifyPreview(QStringLiteral("连接与校准流程"));
    });
}

namespace {

bool sameConfig(const domain::AcquisitionConfig &left,
                const domain::AcquisitionConfig &right)
{
    return left.samplingRateHz == right.samplingRateHz
        && left.filterMethod == right.filterMethod
        && left.filterWindowSamples == right.filterWindowSamples
        && left.hrWindowMs == right.hrWindowMs
        && left.hrLowerBpm == right.hrLowerBpm
        && left.hrUpperBpm == right.hrUpperBpm
        && left.settleSeconds==right.settleSeconds && left.checkSeconds==right.checkSeconds
        && left.minSpan==right.minSpan && left.rateTolerance==right.rateTolerance;
}

QSpinBox *makeConnectionSpin(const QString &objectName,
                             int minimum,
                             int maximum,
                             int step,
                             const QString &suffix,
                             QWidget *parent)
{
    auto *spin = new QSpinBox(parent);
    spin->setObjectName(objectName);
    spin->setRange(minimum, maximum);
    spin->setSingleStep(step);
    spin->setSuffix(suffix);
    spin->setFixedHeight(40);
    spin->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    spin->setProperty("connectionField", true);
    spin->setCursor(Qt::IBeamCursor);
    return spin;
}

QComboBox *makeConnectionCombo(const QString &objectName, QWidget *parent)
{
    auto *combo = new QComboBox(parent);
    combo->setObjectName(objectName);
    combo->setFixedHeight(40);
    combo->setProperty("connectionField", true);
    combo->setCursor(Qt::PointingHandCursor);
    return combo;
}

QWidget *makeConnectionField(const QString &caption, QWidget *control, QWidget *parent)
{
    auto *field = new QWidget(parent);
    field->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *layout = new QVBoxLayout(field);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    layout->addWidget(makeLabel(caption, QStringLiteral("connFieldLabel"), field));
    layout->addWidget(control);
    return field;
}

QPushButton *makeConnectionButton(const QString &text,
                                  const QString &variant,
                                  const QString &iconName,
                                  const QString &objectName,
                                  QWidget *parent,
                                  int fixedHeight = 40)
{
    auto *button = makeButton(text, variant, iconName, parent);
    button->setObjectName(objectName);
    button->setFixedHeight(fixedHeight);
    button->setCursor(Qt::PointingHandCursor);
    return button;
}

void setDynamicProperty(QWidget *widget, const char *name, const QVariant &value)
{
    widget->setProperty(name, value);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

} // namespace

void ConnectionPage::buildWorkspace(services::AcquisitionService &acquisition,
                                    services::SubjectDeviceService &directory)
{
    auto *header = new PageHeader(
        QStringLiteral("设备连接与校准"),
        QStringLiteral("保存参数，连接 USB 或蓝牙串口，检查波形后开始记录。"),
        this, QStringLiteral("实板 50 / 100 Hz"));
    header->setObjectName(QStringLiteral("connectionHeader"));
    contentLayout()->addWidget(header);

    auto *columns = new QHBoxLayout;
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(16);

    // ---- Configuration and immutable snapshots -----------------------------
    auto *configCard = makeCard(QStringLiteral("card"), this);
    configCard->setObjectName(QStringLiteral("connectionConfigCard"));
    configCard->setStyleSheet("QFrame#connectionConfigCard{background:white;border:1px solid #DFEBF7;border-radius:22px;}");
    auto *configLayout = new QVBoxLayout(configCard);
    configLayout->setContentsMargins(24, 18, 24, 17);
    configLayout->setSpacing(8);

    auto *configHeader = new QHBoxLayout;
    configHeader->setContentsMargins(0, 0, 0, 0);
    configHeader->setSpacing(8);
    auto *configMark = makeIconTile(QStringLiteral("sliders"), QStringLiteral("#2E6FEA"),
                                    QStringLiteral("#EAF2FF"), 34, 10, configCard);
    configHeader->addWidget(configMark);
    configHeader->addWidget(makeLabel(QStringLiteral("采集配置"), QStringLiteral("cardTitle"),
                                      configCard));
    configHeader->addStretch();
    m_versionPill = makePill(QStringLiteral("未保存 v0"), QStringLiteral("amber"), configCard);
    m_versionPill->setObjectName(QStringLiteral("connectionVersionPill"));
    configHeader->addWidget(m_versionPill);
    configLayout->addLayout(configHeader);

    auto *configSubtitle = makeLabel(
        QStringLiteral("实板支持 50 或 100 Hz。脉率范围用于判断读数是否可用，告警阈值在「异常告警」页设置。"),
        QStringLiteral("connSubtitle"), configCard);
    configSubtitle->setObjectName(QStringLiteral("connectionConfigSubtitle"));
    configSubtitle->setWordWrap(true);
    configLayout->addWidget(configSubtitle);

    auto *form = new QGridLayout;
    form->setContentsMargins(0, 4, 0, 0);
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(8);

    m_rate = makeConnectionSpin(QStringLiteral("samplingRateSpin"), 50, 100, 50,
                                QStringLiteral(" Hz"), configCard);
    m_rate->setToolTip("实板支持 50 Hz 和 100 Hz 两种采样率。");
    m_filter = makeConnectionCombo(QStringLiteral("filterMethodCombo"), configCard);
    m_filter->addItem(QStringLiteral("不使用滤波"), static_cast<int>(domain::FilterMethod::None));
    m_filter->addItem(QStringLiteral("移动平均 · 滑动均值"),
                      static_cast<int>(domain::FilterMethod::MovingAverage));
    m_filter->addItem(QStringLiteral("移动中位值 · 抗尖峰"),
                      static_cast<int>(domain::FilterMethod::MovingMedian));
    m_filter->setToolTip(QStringLiteral("选择平滑方式，原始采样值保持不变。"));
    m_window = makeConnectionSpin(QStringLiteral("filterWindowSpin"), 1, 51, 2,
                                  QStringLiteral(" 个采样点"), configCard);
    m_window->setToolTip(QStringLiteral("移动平均/中位值使用 3–51 的奇数窗口；不滤波固定为 1。"));
    m_hrWindow = makeConnectionSpin(QStringLiteral("hrWindowSpin"), 4000, 30000, 500,
                                    QStringLiteral(" ms"), configCard);
    m_hrWindow->setToolTip(QStringLiteral("预热需要连续积累一个完整分析窗，断流后重新计时。"));
    m_hrMin = makeConnectionSpin(QStringLiteral("hrMinSpin"), 30, 100, 1,
                                 QStringLiteral(" bpm"), configCard);
    m_hrMax = makeConnectionSpin(QStringLiteral("hrMaxSpin"), 120, 240, 1,
                                 QStringLiteral(" bpm"), configCard);
    m_hrMin->setToolTip(QStringLiteral("教学用心率下限；必须比上限至少低 20 bpm。"));
    m_hrMax->setToolTip(QStringLiteral("心率上限需比下限至少高 20 bpm。"));
    form->addWidget(makeConnectionField(QStringLiteral("采样率"), m_rate, configCard), 0, 0);
    form->addWidget(makeConnectionField(QStringLiteral("滤波方法"), m_filter, configCard), 0, 1);
    form->addWidget(makeConnectionField("滤波窗口长度", m_window, configCard), 0, 2);
    form->addWidget(makeConnectionField("脉率分析窗 / 预热", m_hrWindow, configCard), 1, 0);
    form->addWidget(makeConnectionField(QStringLiteral("脉率下限"), m_hrMin, configCard), 1, 1);
    form->addWidget(makeConnectionField(QStringLiteral("脉率上限"), m_hrMax, configCard), 1, 2);
    configLayout->addLayout(form);
    configLayout->addSpacing(8);
    auto *checkTitle=new QHBoxLayout;
    checkTitle->addWidget(makeIconTile("heart-pulse","#008F86","#E2F7F2",34,10,configCard));
    checkTitle->addWidget(makeLabel("实板校准与信号判定","cardTitle",configCard));
    checkTitle->addStretch();
    checkTitle->addWidget(makePill("12 位 ADC   /   0 – 4095","cyan",configCard));
    configLayout->addLayout(checkTitle);
    auto *checks=new QGridLayout;
    checks->setHorizontalSpacing(14);
    m_settle=makeConnectionSpin("settleSeconds",1,10,1," 秒",configCard);
    m_check=makeConnectionSpin("checkSeconds",5,30,1," 秒",configCard);
    m_span=makeConnectionSpin("minAdcSpan",20,2048,5," ADC",configCard);
    m_tolerance=makeConnectionSpin("rateTolerance",1,5,1," %",configCard);
    checks->addWidget(makeConnectionField("稳定等待",m_settle,configCard),0,0);
    checks->addWidget(makeConnectionField("连续检查时长",m_check,configCard),0,1);
    checks->addWidget(makeConnectionField("最小峰峰值",m_span,configCard),0,2);
    checks->addWidget(makeConnectionField("采样率允许偏差",m_tolerance,configCard),0,3);
    configLayout->addLayout(checks);
    for(auto *spin:{m_settle,m_check,m_span,m_tolerance})
        connect(spin,&QSpinBox::valueChanged,this,[this]{updateDirtyState();});
    m_plan=new QLabel(configCard);
    m_plan->setObjectName("calibrationPlan");
    m_plan->setStyleSheet("QLabel#calibrationPlan {background:#0D3049;color:#D1F6EF;border-radius:12px;padding:14px 18px;font-size:14px;}");
    m_plan->setWordWrap(true);
    configLayout->addWidget(m_plan);
    auto *guide=makeLabel("若出现缺样、削顶或幅度不足，请先检查接线和手指位置。通过信号检查后仍需人工确认波形。","connSubtitle",configCard);
    guide->setWordWrap(true);
    configLayout->addWidget(guide);

    auto *configActions = new QHBoxLayout;
    configActions->setContentsMargins(0, 4, 0, 0);
    configActions->setSpacing(10);
    m_defaultsButton = makeConnectionButton(QStringLiteral("恢复默认值"),
                                            QStringLiteral("secondary"), QStringLiteral("refresh"),
                                            QStringLiteral("configDefaultsButton"), configCard);
    m_saveButton = makeConnectionButton(QStringLiteral("保存为新版本"),
                                        QStringLiteral("primary"), QStringLiteral("check"),
                                        QStringLiteral("configSaveButton"), configCard);
    auto *preset=makeConnectionButton("实板预设 · 6 秒","secondary","sliders","hardwarePreset",configCard);
    connect(preset,&QPushButton::clicked,this,[this]{
        domain::AcquisitionConfig cfg;
        cfg.hrWindowMs=6000;cfg.filterWindowSamples=7;
        if(m_rate->value()==50)cfg.samplingRateHz=50;
        applyConfigToEditors(cfg);updateDirtyState();
    });
    configActions->addWidget(preset);
    configActions->addWidget(m_defaultsButton);
    configActions->addWidget(m_saveButton);
    configActions->addStretch();
    configLayout->addLayout(configActions);

    m_configMessage = makeLabel(QString(), QStringLiteral("connMessage"), configCard);
    m_configMessage->setObjectName(QStringLiteral("configMessageLabel"));
    m_configMessage->setTextFormat(Qt::PlainText);
    m_configMessage->setWordWrap(false);
    m_configMessage->setMinimumHeight(22);
    configLayout->addWidget(m_configMessage);
    m_snapshotInfo = makeLabel(QString(), QStringLiteral("connSnapshot"), configCard);
    m_snapshotInfo->setObjectName(QStringLiteral("snapshotInfoLabel"));
    m_snapshotInfo->setTextFormat(Qt::PlainText);
    configLayout->addWidget(m_snapshotInfo);
    configLayout->addStretch(1);

    columns->addWidget(configCard, 6);
    auto *panel=makeCard("card",this);
    columns->addWidget(panel,5);
    auto *body=new QVBoxLayout(panel);
    body->setContentsMargins(20,18,20,18);
    body->setSpacing(10);
    body->addWidget(makeLabel("ESP32  ·  设备连接","cardTitle",panel));
    auto *ports=new QHBoxLayout;
    m_port=makeConnectionCombo("connectionPort",panel);
    m_port->setEditable(true);
    auto *refresh=makeButton("刷新串口","secondary",{},panel);
    refresh->setObjectName("refreshHardwarePorts");
    ports->addWidget(m_port,1);
    ports->addWidget(refresh);
    body->addLayout(ports);
    auto scan=[this]{
        const QString current=m_port->currentText();
        QSettings ports("HKEY_LOCAL_MACHINE\\HARDWARE\\DEVICEMAP\\SERIALCOMM",QSettings::NativeFormat);
        QStringList names;
        for(const auto &key:ports.allKeys()){
            const auto value=ports.value(key).toString();
            if(value.startsWith("COM",Qt::CaseInsensitive)) names<<value.toUpper();
        }
        names.removeDuplicates();
        names.sort();
        QSignalBlocker block(m_port);
        m_port->clear();
        m_port->addItems(names);
        m_port->setCurrentText(current.isEmpty()?"COM5":current);
        m_port->setToolTip(names.isEmpty()?"未发现串口，可输入端口号":"系统串口："+names.join("、"));
    };
    connect(refresh,&QPushButton::clicked,this,scan);
    scan();
    body->addWidget(makeLabel("USB 常用 COM5  ·  蓝牙常用 COM7  ·  115200 bps","muted",panel));
    auto *buttons=new QHBoxLayout;
    m_preview=makeButton("连接并预览","primary","play",panel);
    m_preview->setObjectName("connectPreview");
    m_disconnect=makeButton("断开连接","secondary",{},panel);
    buttons->addWidget(m_preview);
    buttons->addWidget(m_disconnect);
    body->addLayout(buttons);
    m_status=makeLabel("等待连接","bodyDark",panel);
    m_status->setWordWrap(true);
    body->addWidget(m_status);
    m_scope=new SourceScope(panel);
    body->addWidget(m_scope,1);
    for(auto *button:{m_preview,m_disconnect})button->setStyleSheet("QPushButton:disabled{background:#EDF1F6;color:#7889A0;border:1px solid #D8E0EB;}");
    m_metrics=makeLabel("等待采样","muted",panel);
    m_metrics->setWordWrap(true);
    body->addWidget(m_metrics);
    auto *record=new QHBoxLayout;
    m_subject=makeConnectionCombo("connectionSubject",panel);
    m_subject->setPlaceholderText("请先登记受测者");
    m_duration=makeConnectionSpin("connectionDuration",0,86400,1," 秒",panel);
    m_duration->setSpecialValueText("连续记录");
    record->addWidget(makeConnectionField("受测者",m_subject,panel),3);
    record->addWidget(makeConnectionField("记录时长",m_duration,panel),2);
    body->addLayout(record);
    auto *actions=new QHBoxLayout;
    m_record=makeButton("开始校准","primary",{},panel);
    m_record->setObjectName("connectionCalibrate");
    m_record->setStyleSheet(m_preview->styleSheet());
    auto *go=makeButton("进入实时监测","secondary",{},panel);
    go->setObjectName("openMonitoring");
    actions->addWidget(m_record);
    actions->addWidget(go);
    body->addLayout(actions);
    for(auto *b:{m_preview,m_record,m_disconnect}) b->setEnabled(false);
    theme::addShadow(panel,34,9,20);
    theme::addShadow(configCard,34,9,20);
    contentLayout()->addLayout(columns, 1);

    auto *noticeCard = makeCard(QStringLiteral("softBlueCard"), this);
    noticeCard->setObjectName(QStringLiteral("connectionNoticeCard"));
    noticeCard->setMinimumHeight(46);
    auto *noticeLayout = new QHBoxLayout(noticeCard);
    noticeLayout->setContentsMargins(15, 9, 15, 9);
    noticeLayout->setSpacing(9);
    noticeLayout->addWidget(new IconLabel(QStringLiteral("info"),
                                          QColor(QStringLiteral("#4778DF")), 18, noticeCard));
    m_notice = makeLabel(QString(), QStringLiteral("connNotice"), noticeCard);
    m_notice->setObjectName(QStringLiteral("connectionNoticeLabel"));
    m_notice->setTextFormat(Qt::PlainText);
    noticeLayout->addWidget(m_notice, 1);
    contentLayout()->addWidget(noticeCard);

    // ---- Events --------------------------------------------------------------
    connect(m_rate, qOverload<int>(&QSpinBox::valueChanged), this, [this](int) { updateDirtyState(); });
    connect(m_window, qOverload<int>(&QSpinBox::valueChanged), this, [this](int) { updateDirtyState(); });
    connect(m_hrWindow, qOverload<int>(&QSpinBox::valueChanged), this, [this](int) { updateDirtyState(); });
    connect(m_hrMin, qOverload<int>(&QSpinBox::valueChanged), this, [this](int) { updateDirtyState(); });
    connect(m_hrMax, qOverload<int>(&QSpinBox::valueChanged), this, [this](int) { updateDirtyState(); });
    connect(m_filter, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        if (m_loading) {
            return;
        }
        const auto method = static_cast<domain::FilterMethod>(m_filter->currentData().toInt());
        m_loading = true;
        if (method == domain::FilterMethod::None) {
            m_window->setRange(1, 1);
            m_window->setValue(1);
            m_window->setEnabled(false);
        } else {
            m_window->setRange(3, 51);
            m_window->setSingleStep(2);
            if (m_window->value() < 5) {
                m_window->setValue(5);
            }
            m_window->setEnabled(true);
        }
        m_loading = false;
        updateDirtyState();
    });
    connect(m_defaultsButton, &QPushButton::clicked, this, [this] {
        auto cfg=domain::defaultAcquisitionConfig();
        cfg.hrWindowMs=6000;cfg.filterWindowSamples=7;
        applyConfigToEditors(cfg);
        updateDirtyState();
    });
    connect(m_saveButton, &QPushButton::clicked, this, [this] {
        const auto config = configFromEditors();
        if(config.samplingRateHz!=50 && config.samplingRateHz!=100){
            m_configMessage->setText("请将实板采样率设为 50 或 100 Hz。");return;
        }
        const auto result = m_acquisition->saveConfig(config);
        if (!result.ok) {
            setDynamicProperty(m_configMessage, "state", QStringLiteral("error"));
            m_configMessage->setText(result.message);
            return;
        }
        m_loaded = services::LoadedAcquisitionConfig{config, result.snapshot};
        refreshSavedState(QStringLiteral("已保存 v%1").arg(result.snapshot.versionNo));
    });
    connect(m_saveButton, &QPushButton::clicked, this, &ConnectionPage::updateNotice);

    // ---- Initial state from persisted snapshot --------------------------------
    QString error;
    const auto latest = acquisition.latestConfig(&error);
    if (latest) {
        m_loaded = latest;
        applyConfigToEditors(latest->config);
        refreshSavedState();
    } else {
        applyConfigToEditors(domain::defaultAcquisitionConfig());
        setDynamicProperty(m_configMessage, "state",
                           error.isEmpty() ? QStringLiteral("info") : QStringLiteral("error"));
        m_configMessage->setText(error.isEmpty()
            ? QStringLiteral("尚无已保存快照 · 确认参数后点击“保存为新版本”。")
            : error);
        m_snapshotInfo->setText(QStringLiteral("尚无快照可固化；开始采集前请先保存配置。"));
        m_dirty = true;
        updateNotice();
    }
}

domain::AcquisitionConfig ConnectionPage::configFromEditors() const
{
    domain::AcquisitionConfig config;
    config.samplingRateHz = m_rate->value();
    config.filterMethod = static_cast<domain::FilterMethod>(m_filter->currentData().toInt());
    config.filterWindowSamples = m_window->value();
    config.hrWindowMs = m_hrWindow->value();
    config.hrLowerBpm = m_hrMin->value();
    config.hrUpperBpm = m_hrMax->value();
    config.settleSeconds=m_settle->value();config.checkSeconds=m_check->value();
    config.minSpan=m_span->value();config.rateTolerance=m_tolerance->value();
    return config;
}

void ConnectionPage::applyConfigToEditors(const domain::AcquisitionConfig &config)
{
    m_loading = true;
    m_rate->setValue(config.samplingRateHz);
    const int filterIndex = m_filter->findData(static_cast<int>(config.filterMethod));
    if (filterIndex >= 0) {
        m_filter->setCurrentIndex(filterIndex);
    }
    if (config.filterMethod == domain::FilterMethod::None) {
        m_window->setRange(1, 1);
    } else {
        m_window->setRange(3, 51);
    }
    m_window->setSingleStep(2);
    m_window->setEnabled(config.filterMethod != domain::FilterMethod::None);
    m_window->setValue(config.filterWindowSamples);
    m_hrWindow->setValue(config.hrWindowMs);
    m_hrMin->setValue(config.hrLowerBpm);
    m_hrMax->setValue(config.hrUpperBpm);
    m_settle->setValue(config.settleSeconds);m_check->setValue(config.checkSeconds);
    m_span->setValue(config.minSpan);m_tolerance->setValue(config.rateTolerance);
    m_loading = false;
}

void ConnectionPage::refreshSavedState(const QString &prefix)
{
    if (!m_loaded) {
        return;
    }
    const auto &snapshot = m_loaded->snapshot;
    m_versionPill->setText(QStringLiteral("已保存 v%1").arg(snapshot.versionNo));
    setDynamicProperty(m_versionPill, "tone", QStringLiteral("blue"));
    const QString savedAt = QDateTime::fromMSecsSinceEpoch(snapshot.createdAtUtcMs, QTimeZone::UTC)
                                .toLocalTime()
                                .toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    m_snapshotInfo->setText(QStringLiteral("最新配置 v%1 · 保存于 %2")
                                .arg(snapshot.versionNo)
                                .arg(savedAt));
    m_dirty = !sameConfig(configFromEditors(), m_loaded->config);

    if (!prefix.isEmpty()) {
        setDynamicProperty(m_configMessage, "state", QStringLiteral("success"));
        m_configMessage->setText(QStringLiteral("%1 · 下一次开始采集将固化新快照").arg(prefix));
    } else {
        setDynamicProperty(m_configMessage, "state", QStringLiteral("info"));
        m_configMessage->setText(QStringLiteral("已从本机恢复最新快照 v%1；修改后需保存才会生成新版本。")
                                     .arg(snapshot.versionNo));
    }
    updateNotice();
}

void ConnectionPage::updateDirtyState()
{
    if (m_loading || !m_configMessage) {
        return;
    }
    if (!m_loaded) {
        m_dirty = true;
        setDynamicProperty(m_configMessage, "state", QStringLiteral("info"));
        m_configMessage->setText(QStringLiteral("尚无已保存快照 · 确认参数后点击“保存为新版本”。"));
    } else if (sameConfig(configFromEditors(), m_loaded->config)) {
        m_dirty = false;
        setDynamicProperty(m_configMessage, "state", QStringLiteral("info"));
        m_configMessage->setText(QStringLiteral("当前输入与已保存 v%1 一致 · 开始采集时将固化此版本。")
                                     .arg(m_loaded->snapshot.versionNo));
    } else {
        m_dirty = true;
        setDynamicProperty(m_configMessage, "state", QStringLiteral("warning"));
        m_configMessage->setText(QStringLiteral("有未保存修改 · 仍将使用已保存 v%1，保存后才形成新版本。")
                                     .arg(m_loaded->snapshot.versionNo));
    }
    updateNotice();
}

void ConnectionPage::updateNotice()
{
    if(m_plan){
        const auto c=configFromEditors();
        m_plan->setText(QStringLiteral("检查 %1 点    ·    允许频率 %2 – %3 Hz    ·    采样周期 %4 ms\n"
            "预热 %5 秒    ·    连续 %6 点后判断脉率    ·    峰峰值至少 %7 ADC")
            .arg(c.samplingRateHz*c.checkSeconds+1)
            .arg(c.samplingRateHz*(100-c.rateTolerance)/100.,0,'f',1)
            .arg(c.samplingRateHz*(100+c.rateTolerance)/100.,0,'f',1)
            .arg(1000./c.samplingRateHz,0,'f',1).arg(c.hrWindowMs/1000.,0,'f',1)
            .arg((c.hrWindowMs*c.samplingRateHz+500)/1000).arg(c.minSpan));
    }
    if (!m_notice) {
        return;
    }
    m_notice->setText(m_dirty ? "请先保存采集参数，再连接设备。" : "预览和记录共用当前串口。确认波形后开始记录。");
}

void ConnectionPage::bindMonitor(services::MonitoringService &monitor, QComboBox &port,
    QComboBox &subject, QSpinBox &duration, QComboBox &mode,
    QPushButton &start, QPushButton &stop, QLabel &message)
{
    // 两页共用监测页的启动校验、设备登记和采集线程。
    connect(m_port,&QComboBox::currentTextChanged,&port,&QComboBox::setCurrentText);
    connect(&port,&QComboBox::currentTextChanged,m_port,&QComboBox::setCurrentText);
    connect(m_duration,&QSpinBox::valueChanged,&duration,&QSpinBox::setValue);
    connect(&duration,&QSpinBox::valueChanged,m_duration,&QSpinBox::setValue);
    m_duration->setValue(duration.value());
    m_subject->setModel(subject.model());
    connect(m_subject,&QComboBox::activated,&subject,&QComboBox::setCurrentIndex);
    connect(m_disconnect,&QPushButton::clicked,&stop,&QPushButton::click);
    connect(m_preview,&QPushButton::clicked,this,[&mode,&start]{
        mode.setCurrentIndex(mode.findData("PREVIEW"));
        start.click();
    });
    connect(m_record,&QPushButton::clicked,this,[&mode,&start,&monitor]{
        if(monitor.snapshot().state!="REVIEW"){
            mode.setCurrentIndex(mode.findData("MEASURE"));
        }
        start.click();
    });
    auto *timer=new QTimer(this);
    connect(timer,&QTimer::timeout,this,[this,&monitor,&subject,&message,&stop,&start]{
        if(!isVisible()) return;
        const auto snap=monitor.snapshot();
        const bool busy=monitor.monitoringActive() || monitor.isRunning();
        const bool review=snap.state=="REVIEW";
        const bool edit=!busy || snap.state=="PREVIEW";
        {
            QSignalBlocker guard(m_subject);
            m_subject->setCurrentIndex(subject.currentIndex());
        }
        findChild<QFrame*>("connectionConfigCard")->setEnabled(!busy);
        m_port->setEnabled(!busy);
        findChild<QPushButton*>("refreshHardwarePorts")->setEnabled(!busy);
        m_duration->setEnabled(edit);
        m_subject->setEnabled(edit);
        m_preview->setEnabled(!busy && !m_dirty && m_loaded.has_value());
        m_disconnect->setEnabled(stop.isEnabled());
        m_disconnect->setText(snap.sessionId>0 && busy?"结束记录":review || snap.state=="CHECKING"?"取消校准":"断开连接");
        m_record->setText(review?"确认并采集":snap.state=="CHECKING"?"校准中…":"开始校准");
        m_record->setEnabled(review ? start.isEnabled() : edit && (!m_dirty || busy) && subject.currentIndex()>=0);
        m_scope->display(snap.recentPoints);
        m_status->setText(busy ? snap.deviceName+"  ·  "+snap.message : message.text());
        const auto rate=snap.measuredHz>0?QString::number(snap.measuredHz,'f',1):QString("—");
        m_metrics->setText(QString("采样率 %1 Hz  ·  峰峰值 %2 ADC  ·  缺口 %3 处\n%4")
            .arg(rate,snap.adcMin<0?QString("—"):QString::number(snap.adcMax-snap.adcMin))
            .arg(snap.gapsDetected).arg(review?"检查通过，请核对波形":snap.state=="CHECKING"?QString("正在检查 %1 / %2 点").arg(snap.collected).arg(snap.windowSamples):
                snap.recentPoints.isEmpty()?snap.qualityMessage:QString("ADC %1   ·   %2").arg(snap.recentPoints.last().rawAdc).arg(snap.qualityMessage)));
    });
    timer->start(150);
}

} // namespace pulselab::ui
