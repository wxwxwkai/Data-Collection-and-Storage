#include "ui/pages/connection_page.h"

#include "ui/theme.h"
#include "ui/widgets/icon_label.h"
#include "ui/widgets/page_header.h"
#include "ui/widgets/ui_kit.h"
#include "ui/widgets/visual_widgets.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSizePolicy>
#include <QVBoxLayout>

namespace pulselab::ui {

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

} // namespace pulselab::ui
