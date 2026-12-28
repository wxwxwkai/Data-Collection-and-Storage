#include "ui/pages/connection_page.h"

#include "datasource/replay_source.h"
#include "datasource/simulated_data_source.h"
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

    void reset()
    {
        m_values.clear();
        update();
    }

    void appendBatch(const QVector<int> &values, bool hadGap)
    {
        if (hadGap) {
            m_values.append(-1);
        }
        for (int value : values) {
            m_values.append(value);
        }
        if (m_values.size() > 720) {
            m_values.erase(m_values.begin(), m_values.begin() + (m_values.size() - 720));
        }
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
                         QStringLiteral("RAW ADC  ·  0–4095  ·  SIMULATED"));

        const QRectF plot = bounds.adjusted(16, 34, -16, -14);
        if (m_values.size() < 2) {
            QFont emptyFont(QStringLiteral("Microsoft YaHei UI"));
            emptyFont.setPixelSize(12);
            painter.setFont(emptyFont);
            painter.setPen(QColor(217, 242, 248, 185));
            painter.drawText(plot, Qt::AlignCenter,
                             QStringLiteral("等待合成样本 · 选择数据来源并开始采集"));
            return;
        }

        const qreal slotCount = qMax(1, 720);
        auto xFor = [&](int index) {
            return plot.left() + plot.width() * (slotCount - 720 + index) / (slotCount - 1);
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

ConnectionPage::~ConnectionPage()
{
    if (m_source != nullptr) {
        m_source->disconnect(this);
        m_source->stop();
    }
}

void ConnectionPage::buildPreviewFallback()
{
    auto *header = new PageHeader(
        QStringLiteral("连接与校准"),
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
        QStringLiteral("选择模拟数据源或经授权的真实设备，\n完成连接与校准后再开始采集。"),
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
        QStringLiteral("校准用于确认信号链路可用。真实设备的校准条件与反馈，将在硬件要求确认后接入。"),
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
        QStringLiteral("模拟模式不执行真实校准；真实校准参数与通过条件待确认。"),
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
        QStringLiteral("明确使用模拟数据还是经授权的真实设备。"),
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
        QStringLiteral("连接与校准"),
        QStringLiteral("保存后，在「实时脉搏监测」选择 USB 或蓝牙串口，按提示完成信号检查。"),
        this, QStringLiteral("实板 50 / 100 Hz"));
    header->setObjectName(QStringLiteral("connectionHeader"));
    contentLayout()->addWidget(header);

    auto *columns = new QHBoxLayout;
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(16);

    // ---- Configuration and immutable snapshots -----------------------------
    auto *configCard = makeCard(QStringLiteral("card"), this);
    configCard->setObjectName(QStringLiteral("connectionConfigCard"));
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
    configLayout->addWidget(configSubtitle);

    auto *form = new QGridLayout;
    form->setContentsMargins(0, 4, 0, 0);
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(8);

    m_rate = makeConnectionSpin(QStringLiteral("samplingRateSpin"), 25, 250, 5,
                                QStringLiteral(" Hz"), configCard);
    const bool hardwareApp=QCoreApplication::applicationName()=="PulseLabHardware";
    if(hardwareApp){m_rate->setRange(50,100);m_rate->setSingleStep(50);}
    m_rate->setToolTip("实板仅接受 50 Hz 或 100 Hz。");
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
    m_hrMax->setToolTip(QStringLiteral("教学用心率上限；仅保存参数，不是测量结论。"));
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

    // ---- Source selection and session controls ------------------------------
    auto *sourceCard = makeCard(QStringLiteral("card"), this);
    sourceCard->setObjectName(QStringLiteral("sourceControlCard"));
    auto *sourceLayout = new QVBoxLayout(sourceCard);
    sourceLayout->setContentsMargins(24, 18, 24, 16);
    sourceLayout->setSpacing(8);
    auto *sourceHeader = new QHBoxLayout;
    sourceHeader->setContentsMargins(0, 0, 0, 0);
    sourceHeader->setSpacing(8);
    sourceHeader->addWidget(makeIconTile(QStringLiteral("activity"), QStringLiteral("#159DAE"),
                                         QStringLiteral("#E1F7FA"), 34, 10, sourceCard));
    sourceHeader->addWidget(makeLabel(QStringLiteral("模拟数据源与会话"), QStringLiteral("cardTitle"),
                                      sourceCard));
    sourceHeader->addStretch();
    sourceHeader->addWidget(makePill(QStringLiteral("SIMULATED · 仅合成"), QStringLiteral("cyan"),
                                     sourceCard));
    sourceLayout->addLayout(sourceHeader);
    auto *sourceSubtitle = makeLabel(
        QStringLiteral("固定种子生成原始 ADC 整数；回放保留合成属性，不伪装成真实设备。"),
        QStringLiteral("connSubtitle"), sourceCard);
    sourceSubtitle->setObjectName(QStringLiteral("sourceSubtitle"));
    sourceLayout->addWidget(sourceSubtitle);

    auto *sourceGrid = new QGridLayout;
    sourceGrid->setContentsMargins(0, 4, 0, 0);
    sourceGrid->setHorizontalSpacing(14);
    sourceGrid->setVerticalSpacing(8);
    m_sourceMode = makeConnectionCombo(QStringLiteral("sourceModeCombo"), sourceCard);
    m_sourceMode->addItem(QStringLiteral("实时模拟生成"), QStringLiteral("GENERATED"));
    m_sourceMode->addItem(QStringLiteral("合成数据回放"), QStringLiteral("REPLAY"));
    m_sourceMode->setToolTip(QStringLiteral("此区仅做模拟验证，真实串口从监测页进入。"));
    sourceGrid->addWidget(makeConnectionField(QStringLiteral("数据来源"), m_sourceMode, sourceCard),
                          0, 0);

    auto *optionsField = new QWidget(sourceCard);
    optionsField->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *optionsOuter = new QVBoxLayout(optionsField);
    optionsOuter->setContentsMargins(0, 0, 0, 0);
    optionsOuter->setSpacing(4);
    optionsOuter->addWidget(makeLabel(QStringLiteral("模拟场景 / 回放样例"),
                                      QStringLiteral("connFieldLabel"), optionsField));
    m_sourceOptions = new QStackedWidget(optionsField);
    m_sourceOptions->setObjectName(QStringLiteral("sourceOptionsStack"));
    m_sourceOptions->setFixedHeight(40);
    auto *scenarioPage = new QWidget(m_sourceOptions);
    auto *scenarioLayout = new QHBoxLayout(scenarioPage);
    scenarioLayout->setContentsMargins(0, 0, 0, 0);
    m_scenario = makeConnectionCombo(QStringLiteral("sourceScenarioCombo"), scenarioPage);
    m_scenario->addItem(QStringLiteral("正常脉搏 · 静息"), QStringLiteral("NORMAL_REST"));
    m_scenario->addItem(QStringLiteral("正常脉搏 · 较快"), QStringLiteral("NORMAL_FAST"));
    m_scenario->addItem(QStringLiteral("接触不良 · 幅值波动"), QStringLiteral("POOR_CONTACT"));
    m_scenario->addItem(QStringLiteral("有噪脉搏 · 高频扰动"), QStringLiteral("NOISY"));
    m_scenario->addItem(QStringLiteral("无信号 · 低幅底噪"), QStringLiteral("NO_SIGNAL"));
    m_scenario->addItem(QStringLiteral("缺段 · 按批次报告空洞"), QStringLiteral("DROPOUTS"));
    scenarioLayout->addWidget(m_scenario);
    m_sourceOptions->addWidget(scenarioPage);

    auto *replayPage = new QWidget(m_sourceOptions);
    auto *replayLayout = new QHBoxLayout(replayPage);
    replayLayout->setContentsMargins(0, 0, 0, 0);
    replayLayout->setSpacing(6);
    m_replay = makeConnectionCombo(QStringLiteral("sourceReplayCombo"), replayPage);
    m_replay->addItem(QStringLiteral("正常静息 · 100 Hz · 5 秒"),
                      QStringLiteral(":/replays/synthetic_rest_100hz.plr.json"));
    m_replay->addItem(QStringLiteral("接触波动 · 50 Hz · 4 秒"),
                      QStringLiteral(":/replays/synthetic_irregular_50hz.plr.json"));
    replayLayout->addWidget(m_replay, 1);
    m_chooseReplay = makeConnectionButton(QStringLiteral("选择文件…"),
                                          QStringLiteral("secondary"), QString(),
                                          QStringLiteral("chooseReplayButton"), replayPage);
    m_chooseReplay->setFixedHeight(40);
    replayLayout->addWidget(m_chooseReplay);
    m_sourceOptions->addWidget(replayPage);
    optionsOuter->addWidget(m_sourceOptions);
    sourceGrid->addWidget(optionsField, 0, 1);

    m_seed = makeConnectionSpin(QStringLiteral("simulationSeedSpin"), 1, 2147483647, 1,
                                QString(), sourceCard);
    m_seed->setValue(20261225);
    m_seed->setToolTip(QStringLiteral("固定种子让相同场景、采样率、起点的原始样本可重复。"));
    sourceGrid->addWidget(makeConnectionField(
                              QStringLiteral("模拟种子（仅实时模拟生成）"), m_seed, sourceCard),
                          1, 0);
    auto *directoryHint = new QWidget(sourceCard);
    auto *directoryLayout = new QVBoxLayout(directoryHint);
    directoryLayout->setContentsMargins(0, 0, 0, 0);
    directoryLayout->setSpacing(4);
    directoryLayout->addWidget(makeLabel(QStringLiteral("设备目录 · 只读"),
                                         QStringLiteral("connFieldLabel"), directoryHint));
    qint64 registered = 0;
    for (const auto &device : directory.devices()) {
        if (device.origin == QStringLiteral("SIMULATED") && device.isActive) {
            ++registered;
        }
    }
    auto *directoryText = makeLabel(
        QStringLiteral("已登记活动模拟设备 %1 台 · 本页不打开串口").arg(registered),
        QStringLiteral("connReadonly"), directoryHint);
    directoryText->setObjectName(QStringLiteral("sourceDirectoryHint"));
    directoryText->setMinimumHeight(40);
    directoryLayout->addWidget(directoryText);
    sourceGrid->addWidget(directoryHint, 1, 1);
    sourceLayout->addLayout(sourceGrid);

    auto *sourceActions = new QHBoxLayout;
    sourceActions->setContentsMargins(0, 2, 0, 0);
    sourceActions->setSpacing(10);
    m_startButton = makeConnectionButton(QStringLiteral("开始采集"),
                                         QStringLiteral("primary"), QStringLiteral("play"),
                                         QStringLiteral("sourceStartButton"), sourceCard);
    m_startButton->setMinimumWidth(130);
    m_pauseButton = makeConnectionButton(QStringLiteral("暂停"),
                                         QStringLiteral("secondary"), QString(),
                                         QStringLiteral("sourcePauseButton"), sourceCard);
    m_pauseButton->setMinimumWidth(84);
    m_stopButton = makeConnectionButton(QStringLiteral("停止"),
                                        QStringLiteral("warm"), QString(),
                                        QStringLiteral("sourceStopButton"), sourceCard);
    m_stopButton->setMinimumWidth(84);
    sourceActions->addWidget(m_startButton);
    sourceActions->addWidget(m_pauseButton);
    sourceActions->addWidget(m_stopButton);
    sourceActions->addStretch();
    sourceActions->addWidget(makeLabel(QStringLiteral("会话仅保留在本次运行 · 不写入原始样本"),
                                       QStringLiteral("connActionsHint"), sourceCard));
    sourceLayout->addLayout(sourceActions);
    auto *hardwarePending = makeLabel(
        QStringLiteral("真实串口与硬件校准：保存配置后前往「实时脉搏监测」"),
        QStringLiteral("hardwarePending"), sourceCard);
    hardwarePending->setObjectName(QStringLiteral("hardwarePendingLabel"));
    hardwarePending->setAlignment(Qt::AlignCenter);
    sourceLayout->addWidget(hardwarePending);
    sourceLayout->addStretch(1);

    columns->addWidget(configCard, 1);
    auto *rightColumn = new QVBoxLayout;
    rightColumn->setContentsMargins(0, 0, 0, 0);
    rightColumn->setSpacing(12);
    rightColumn->addWidget(sourceCard, 0);

    // ---- Live synthetic sample monitor --------------------------------------
    auto *monitor = new QFrame(this);
    monitor->setObjectName(QStringLiteral("sourceMonitor"));
    monitor->setFrameShape(QFrame::NoFrame);
    monitor->setAttribute(Qt::WA_StyledBackground, true);
    monitor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *monitorLayout = new QVBoxLayout(monitor);
    monitorLayout->setContentsMargins(18, 13, 18, 13);
    monitorLayout->setSpacing(4);
    auto *monitorTop = new QHBoxLayout;
    monitorTop->setContentsMargins(0, 0, 0, 0);
    monitorTop->setSpacing(8);
    monitorTop->addWidget(makeLabel(QStringLiteral("合成采样监视"),
                                    QStringLiteral("monitorTitle"), monitor));
    monitorTop->addWidget(makePill(QStringLiteral("RAW ADC · SIMULATED"), QStringLiteral("darkGlass"),
                                   monitor));
    monitorTop->addStretch();
    m_monitorState = makeLabel(QStringLiteral("待开始"), QStringLiteral("monitorState"), monitor);
    m_monitorState->setObjectName(QStringLiteral("sourceStateLabel"));
    m_monitorState->setProperty("state", QStringLiteral("idle"));
    monitorTop->addWidget(m_monitorState);
    monitorLayout->addLayout(monitorTop);
    auto *monitorSub = makeLabel(
        QStringLiteral("只展示已生成的原始整数；本页不执行滤波/心率算法，也不作医疗判断。"),
        QStringLiteral("monitorSub"), monitor);
    monitorLayout->addWidget(monitorSub);
    m_scope = new SourceScope(monitor);
    monitorLayout->addWidget(m_scope, 1);
    m_sourceIdentity = makeLabel(QStringLiteral("来源 —   ·   配置快照 尚未固化"),
                                 QStringLiteral("monitorMeta"), monitor);
    m_sourceIdentity->setObjectName(QStringLiteral("sourceIdentityLabel"));
    monitorLayout->addWidget(m_sourceIdentity);
    auto *metrics = new QHBoxLayout;
    metrics->setContentsMargins(0, 2, 0, 0);
    metrics->setSpacing(0);
    auto addMetric = [&](const QString &caption, const QString &objectName, QLabel *&value) {
        auto *cell = new QWidget(monitor);
        auto *cellLayout = new QVBoxLayout(cell);
        cellLayout->setContentsMargins(0, 0, 0, 0);
        cellLayout->setSpacing(1);
        cellLayout->addWidget(makeLabel(caption, QStringLiteral("monitorCaption"), cell));
        value = makeLabel(QStringLiteral("—"), QStringLiteral("monitorValue"), cell);
        value->setObjectName(objectName);
        cellLayout->addWidget(value);
        metrics->addWidget(cell, 1);
    };
    addMetric(QStringLiteral("原始样本（累计）"), QStringLiteral("sourceSamplesLabel"), m_samplesValue);
    addMetric(QStringLiteral("当前采样率"), QStringLiteral("sourceRateLabel"), m_rateValue);
    addMetric(QStringLiteral("报告缺段"), QStringLiteral("sourceGapsLabel"), m_gapsValue);
    addMetric(QStringLiteral("会话固化快照"), QStringLiteral("sourceFrozenVersionLabel"), m_versionValue);
    monitorLayout->addLayout(metrics);
    rightColumn->addWidget(monitor, 1);
    // 离线回放独立于实板配置页，保留原测试工具。
    auto *diagnostics=new QDialog(this);
    diagnostics->setWindowTitle("离线回放与模拟测试");
    diagnostics->setObjectName("offlineDiagnostics");
    diagnostics->resize(760,840);
    diagnostics->setLayout(rightColumn);
    auto *shortcut=new QShortcut(QKeySequence(Qt::Key_F8),this);
    shortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(shortcut,&QShortcut::activated,diagnostics,&QDialog::show);
    connect(diagnostics,&QDialog::finished,this,[this]{stopSession();});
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
    connect(m_sourceMode, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        updateSourceControls(m_source != nullptr && m_source->state() != datasource::SourceState::Stopped
                             && m_source->state() != datasource::SourceState::Finished
                             && m_source->state() != datasource::SourceState::Error);
    });
    connect(m_defaultsButton, &QPushButton::clicked, this, [this,hardwareApp] {
        auto cfg=domain::defaultAcquisitionConfig();
        if(hardwareApp){cfg.hrWindowMs=6000;cfg.filterWindowSamples=7;}
        applyConfigToEditors(cfg);
        updateDirtyState();
    });
    connect(m_saveButton, &QPushButton::clicked, this, [this] {
        const auto config = configFromEditors();
        if(QCoreApplication::applicationName()=="PulseLabHardware" && config.samplingRateHz!=50 && config.samplingRateHz!=100){
            m_configMessage->setText("实板采样率只能为 50 或 100 Hz。");return;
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
    connect(m_chooseReplay, &QPushButton::clicked, this, &ConnectionPage::chooseReplayFile);
    connect(m_startButton, &QPushButton::clicked, this, &ConnectionPage::startSession);
    connect(m_pauseButton, &QPushButton::clicked, this, &ConnectionPage::pauseOrResumeSession);
    connect(m_stopButton, &QPushButton::clicked, this, &ConnectionPage::stopSession);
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
        updateSourceControls(false);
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
    m_snapshotInfo->setText(QStringLiteral("最新快照 v%1 · 固化于 %2 · 存储层保留只读历史")
                                .arg(snapshot.versionNo)
                                .arg(savedAt));
    m_dirty = !sameConfig(configFromEditors(), m_loaded->config);

    const bool hasSession = m_source != nullptr
        && (m_source->state() == datasource::SourceState::Running
            || m_source->state() == datasource::SourceState::Paused);
    if (!prefix.isEmpty()) {
        setDynamicProperty(m_configMessage, "state", QStringLiteral("success"));
        m_configMessage->setText(QStringLiteral("%1 · 下一次开始采集将固化新快照").arg(prefix));
    } else {
        setDynamicProperty(m_configMessage, "state", QStringLiteral("info"));
        m_configMessage->setText(QStringLiteral("已从本机恢复最新快照 v%1；修改后需保存才会生成新版本。")
                                     .arg(snapshot.versionNo));
    }
    updateSourceControls(hasSession);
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
    const bool hasSession = m_source != nullptr
        && (m_source->state() == datasource::SourceState::Running
            || m_source->state() == datasource::SourceState::Paused);
    updateSourceControls(hasSession);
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
    const bool active = m_source != nullptr
        && (m_source->state() == datasource::SourceState::Running
            || m_source->state() == datasource::SourceState::Paused);
    if (active && m_frozen) {
        QString text = QStringLiteral("本会话已固化配置快照 v%1（采样率 %2 Hz）。")
                           .arg(m_frozen->versionNo)
                           .arg(m_frozen->config.samplingRateHz);
        if (m_loaded && m_loaded->snapshot.versionNo != m_frozen->versionNo) {
            text += QStringLiteral(" 最新已保存 v%1 仅用于下一次会话，不会重释已采集批次。")
                        .arg(m_loaded->snapshot.versionNo);
        } else {
            text += QStringLiteral(" 修改并保存只新增版本，不改变本次会话。");
        }
        m_notice->setText(text);
    } else if (m_loaded) {
        if (m_dirty) {
            m_notice->setText(QStringLiteral("当前有未保存的修改 · 开始采集时使用已保存快照 v%1，不使用未保存的输入。")
                                  .arg(m_loaded->snapshot.versionNo));
        } else {
            m_notice->setText(QStringLiteral("配置已保存为 v%1 · 开始采集时会固化此版本；后续新增版本不影响已开始会话。")
                                  .arg(m_loaded->snapshot.versionNo));
        }
    } else {
        m_notice->setText(QStringLiteral("尚无已保存快照 · 请先确认并保存配置，才能开始采集。"));
    }
    setDynamicProperty(m_notice, "state", QStringLiteral("normal"));
}

void ConnectionPage::updateSourceControls(bool sessionActive)
{
    if (!m_sourceMode || !m_sourceOptions || !m_startButton) {
        return;
    }
    const bool replay = m_sourceMode->currentData().toString() == QStringLiteral("REPLAY");
    m_sourceMode->setEnabled(!sessionActive);
    m_sourceOptions->setEnabled(!sessionActive);
    m_sourceOptions->setCurrentIndex(replay ? 1 : 0);
    m_seed->setEnabled(!sessionActive && !replay);
    m_chooseReplay->setEnabled(!sessionActive && replay);
    m_startButton->setEnabled(!sessionActive && m_loaded.has_value());

    const auto state = m_source != nullptr ? m_source->state() : datasource::SourceState::Stopped;
    const bool canToggle = sessionActive
        && (state == datasource::SourceState::Running
            || state == datasource::SourceState::Paused);
    m_pauseButton->setEnabled(canToggle);
    m_stopButton->setEnabled(canToggle);
    m_pauseButton->setText(state == datasource::SourceState::Paused
                               ? QStringLiteral("继续")
                               : QStringLiteral("暂停"));
}

void ConnectionPage::discardSource()
{
    if (m_source == nullptr) {
        return;
    }
    m_source->disconnect(this);
    m_source->stop();
    delete m_source;
    m_source = nullptr;
}

void ConnectionPage::chooseReplayFile()
{
    if (!m_acquisition || !m_replay) {
        return;
    }
    const QString path = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("选择合成回放文件（仅 SIMULATED）"),
        QCoreApplication::applicationDirPath(),
        QStringLiteral("PulseLab 合成回放 (*.plr.json *.json);;所有文件 (*)"));
    if (path.isEmpty()) {
        return;
    }
    QString error;
    auto parsed = datasource::ReplaySource::fromFile(path, &error, this);
    if (!parsed) {
        setDynamicProperty(m_notice, "state", QStringLiteral("error"));
        m_notice->setText(QStringLiteral("无法使用该回放文件：%1").arg(error));
        return;
    }
    const QFileInfo info(path);
    const QString absolutePath = info.absoluteFilePath();
    int index = m_replay->findData(absolutePath);
    if (index < 0) {
        m_replay->addItem(QStringLiteral("%1 · 本地合成").arg(info.fileName()), absolutePath);
        index = m_replay->count() - 1;
    }
    m_replay->setCurrentIndex(index);
    const int modeIndex = m_sourceMode->findData(QStringLiteral("REPLAY"));
    if (modeIndex >= 0) {
        m_sourceMode->setCurrentIndex(modeIndex);
    }
    updateSourceControls(false);
    setDynamicProperty(m_notice, "state", QStringLiteral("normal"));
    m_notice->setText(QStringLiteral("已选择本地合成回放 · %1 · %2 个原始样本；需匹配当前已保存采样率。")
                          .arg(info.fileName())
                          .arg(parsed->totalSamples()));
}

void ConnectionPage::startSession()
{
    if (!m_acquisition || !m_sourceMode) {
        return;
    }
    QString error;
    const auto latest = m_acquisition->latestConfig(&error);
    if (!latest) {
        setDynamicProperty(m_notice, "state", QStringLiteral("error"));
        m_notice->setText(error.isEmpty()
                              ? QStringLiteral("尚未读取到已保存配置，请先保存快照。")
                              : error);
        return;
    }
    if (!m_loaded || !sameConfig(m_loaded->config, latest->config)
        || m_loaded->snapshot.versionNo != latest->snapshot.versionNo) {
        m_loaded = latest;
        refreshSavedState();
    }
    const auto frozen = services::AcquisitionService::freeze(*latest, &error);
    if (!frozen) {
        setDynamicProperty(m_notice, "state", QStringLiteral("error"));
        m_notice->setText(error);
        return;
    }

    datasource::DataSource *newSource = nullptr;
    const bool generated = m_sourceMode->currentData().toString() == QStringLiteral("GENERATED");
    if (generated) {
        datasource::SimulationOptions options;
        options.samplingRateHz = latest->config.samplingRateHz;
        options.seed = static_cast<quint64>(m_seed->value());
        const QString wantedScenario = m_scenario->currentData().toString();
        for (const auto scenario : datasource::allScenarios()) {
            if (datasource::scenarioKey(scenario) == wantedScenario) {
                options.scenario = scenario;
                break;
            }
        }
        options.startUtcMs = 0;
        newSource = new datasource::SimulatedDataSource(options, this);
    } else {
        const QString path = m_replay->currentData().toString();
        if (path.isEmpty()) {
            setDynamicProperty(m_notice, "state", QStringLiteral("error"));
            m_notice->setText(QStringLiteral("请选择一个合成回放样例或本地文件。"));
            return;
        }
        auto replay = datasource::ReplaySource::fromFile(path, &error, this);
        if (!replay) {
            setDynamicProperty(m_notice, "state", QStringLiteral("error"));
            m_notice->setText(QStringLiteral("无法开始回放：%1").arg(error));
            return;
        }
        if (replay->samplingRateHz() != latest->config.samplingRateHz) {
            setDynamicProperty(m_notice, "state", QStringLiteral("error"));
            m_notice->setText(QStringLiteral("回放采样率 %1 Hz 与已保存配置 %2 Hz 不一致；请选择匹配的样例或保存相应配置。")
                                  .arg(replay->samplingRateHz())
                                  .arg(latest->config.samplingRateHz));
            return;
        }
        newSource = replay.release();
    }

    discardSource();
    m_source = newSource;
    m_frozen = frozen;
    m_receivedSamples = 0;
    m_receivedGaps = 0;
    m_batches = 0;
    m_scope->reset();
    m_samplesValue->setText(QStringLiteral("0"));
    m_rateValue->setText(QStringLiteral("%1 Hz").arg(latest->config.samplingRateHz));
    m_gapsValue->setText(QStringLiteral("0"));
    m_versionValue->setText(QStringLiteral("v%1").arg(m_frozen->versionNo));
    m_sourceIdentity->setText(
        QStringLiteral("来源 %1 / %2 · 固化快照 v%3")
            .arg(m_source->origin(), m_source->inputMode())
            .arg(m_frozen->versionNo));
    m_sourceIdentity->setToolTip(m_source->sourceLabel());

    connect(m_source, &datasource::DataSource::batchGenerated, this,
            [this](const datasource::DataBatch &batch) {
        if (m_source == nullptr || !batch.synthetic
            || batch.origin != QStringLiteral("SIMULATED")) {
            return;
        }
        ++m_batches;
        m_receivedSamples += static_cast<qint64>(batch.samples.size());
        m_receivedGaps += static_cast<qint64>(batch.gaps.size());
        QVector<int> rawValues;
        rawValues.reserve(batch.samples.size());
        for (const auto &sample : batch.samples) {
            rawValues.append(static_cast<int>(sample.rawAdc));
        }
        m_scope->appendBatch(rawValues, !batch.gaps.isEmpty());
        m_samplesValue->setText(QString::number(m_receivedSamples));
        m_rateValue->setText(QStringLiteral("%1 Hz").arg(batch.samplingRateHz));
        m_gapsValue->setText(QString::number(m_receivedGaps));
    });
    connect(m_source, &datasource::DataSource::stateChanged, this,
            [this](datasource::SourceState state, const QString &reason) {
        handleSourceState(state, reason);
    });
    connect(m_source, &datasource::DataSource::sourceError, this,
            [this](const QString &message) {
        m_monitorState->setText(QStringLiteral("错误"));
        setDynamicProperty(m_monitorState, "state", QStringLiteral("error"));
        setDynamicProperty(m_notice, "state", QStringLiteral("error"));
        m_notice->setText(QStringLiteral("数据源错误：%1").arg(message));
    });
    updateSourceControls(true);
    m_monitorState->setText(generated ? QStringLiteral("准备中") : QStringLiteral("准备回放"));
    setDynamicProperty(m_monitorState, "state", QStringLiteral("idle"));
    if (!m_source->start()) {
        if (m_source->state() != datasource::SourceState::Error) {
            handleSourceState(datasource::SourceState::Error,
                              QStringLiteral("数据源未能启动"));
        }
    }
}

void ConnectionPage::pauseOrResumeSession()
{
    if (m_source == nullptr) {
        return;
    }
    if (m_source->state() == datasource::SourceState::Running) {
        m_source->pause();
    } else if (m_source->state() == datasource::SourceState::Paused) {
        m_source->resume();
    }
}

void ConnectionPage::stopSession()
{
    if (m_source != nullptr) {
        m_source->stop();
    }
}

void ConnectionPage::handleSourceState(datasource::SourceState state, const QString &reason)
{
    QString label;
    QString property;
    switch (state) {
    case datasource::SourceState::Stopped:
        label = QStringLiteral("已停止");
        property = QStringLiteral("idle");
        break;
    case datasource::SourceState::Running:
        label = m_source != nullptr && m_source->inputMode() == QStringLiteral("REPLAY")
            ? QStringLiteral("回放中")
            : QStringLiteral("采集中");
        property = QStringLiteral("running");
        break;
    case datasource::SourceState::Paused:
        label = QStringLiteral("已暂停");
        property = QStringLiteral("paused");
        break;
    case datasource::SourceState::Finished:
        label = QStringLiteral("回放完成");
        property = QStringLiteral("finished");
        break;
    case datasource::SourceState::Error:
        label = QStringLiteral("错误");
        property = QStringLiteral("error");
        break;
    }
    m_monitorState->setText(label);
    setDynamicProperty(m_monitorState, "state", property);
    if (state == datasource::SourceState::Error) {
        setDynamicProperty(m_notice, "state", QStringLiteral("error"));
        m_notice->setText(QStringLiteral("数据源错误：%1").arg(reason));
    } else {
        updateNotice();
    }
    updateSourceControls(state == datasource::SourceState::Running
                         || state == datasource::SourceState::Paused);
}

} // namespace pulselab::ui
