#include "ui/pages/alerts_page.h"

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

QWidget *makeFlowRow(QWidget *parent,
                     const QString &number,
                     const QString &foreground,
                     const QString &background,
                     const QString &title,
                     const QString &description)
{
    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(11);
    layout->addWidget(makeNumberBadge(number, foreground, background, 32, row), 0, Qt::AlignTop);
    auto *text = new QVBoxLayout;
    text->setContentsMargins(0, 0, 0, 0);
    text->setSpacing(3);
    text->addWidget(makeLabel(title, QStringLiteral("itemTitle"), row));
    auto *body = makeLabel(description, QStringLiteral("body"), row);
    body->setWordWrap(true);
    text->addWidget(body);
    layout->addLayout(text, 1);
    return row;
}

} // namespace

AlertsPage::AlertsPage(QWidget *parent)
    : PreviewPage(QStringLiteral("page_alerts"), parent)
{
    auto *header = new PageHeader(
        QStringLiteral("异常告警"),
        QStringLiteral("关注超出教学阈值的脉搏变化，让每次触发与处理都有记录"),
        this);
    auto *addRule = makeButton(QStringLiteral("新增规则"), QStringLiteral("primary"),
                               QStringLiteral("plus"), this);
    header->addAction(addRule);
    contentLayout()->addWidget(header);

    auto *stats = new QHBoxLayout;
    stats->setContentsMargins(0, 0, 0, 0);
    stats->setSpacing(16);
    stats->addWidget(makeSummaryCard(
        QStringLiteral("sliders"), QStringLiteral("#D4863F"), QStringLiteral("#FFF0E1"),
        QStringLiteral("当前有效规则"), QStringLiteral("未配置"), QString(), this), 1);
    stats->addWidget(makeSummaryCard(
        QStringLiteral("bell"), QStringLiteral("#E06470"), QStringLiteral("#FFEEEE"),
        QStringLiteral("待确认告警"), QStringLiteral("--"), QStringLiteral("条"), this), 1);
    stats->addWidget(makeSummaryCard(
        QStringLiteral("shield"), QStringLiteral("#10A184"), QStringLiteral("#E1F9F1"),
        QStringLiteral("已确认记录"), QStringLiteral("--"), QStringLiteral("条"), this), 1);
    contentLayout()->addLayout(stats);

    auto *columns = new QHBoxLayout;
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(18);

    // ---- Alert history empty state ----------------------------------------
    auto *historyCard = makeCard(QStringLiteral("card"), this);
    auto *historyLayout = new QVBoxLayout(historyCard);
    historyLayout->setContentsMargins(24, 22, 24, 21);
    historyLayout->setSpacing(0);
    auto *historyTop = new QHBoxLayout;
    historyTop->setContentsMargins(0, 0, 0, 0);
    auto *historyTitles = new QVBoxLayout;
    historyTitles->setContentsMargins(0, 0, 0, 0);
    historyTitles->setSpacing(4);
    historyTitles->addWidget(makeLabel(QStringLiteral("告警记录"), QStringLiteral("cardTitle"),
                                       historyCard));
    historyTitles->addWidget(makeLabel(QStringLiteral("触发、确认与复核都会在这里留痕"),
                                       QStringLiteral("muted"), historyCard));
    historyTop->addLayout(historyTitles);
    historyTop->addStretch();
    historyTop->addWidget(makePill(QStringLiteral("尚无记录"), QStringLiteral("neutral"), historyCard),
                          0, Qt::AlignTop);
    historyLayout->addLayout(historyTop);

    auto *empty = new QWidget(historyCard);
    auto *emptyLayout = new QVBoxLayout(empty);
    emptyLayout->setContentsMargins(8, 6, 8, 6);
    emptyLayout->setSpacing(0);
    emptyLayout->addStretch(1);
    emptyLayout->addWidget(new OrbIllustration(
        QStringLiteral("shield-alert"), QColor(QStringLiteral("#E5767C")),
        QColor(QStringLiteral("#FFEAE8")), 140, empty), 0, Qt::AlignHCenter);
    emptyLayout->addSpacing(11);
    auto *emptyTitle = makeLabel(QStringLiteral("还没有告警记录"), QStringLiteral("emptyTitle"), empty);
    emptyTitle->setAlignment(Qt::AlignHCenter);
    emptyLayout->addWidget(emptyTitle);
    emptyLayout->addSpacing(7);
    auto *emptyBody = makeLabel(
        QStringLiteral("规则触发后的时间、触发信息与确认状态，\n会按时间顺序记录在这里。"),
        QStringLiteral("emptyBody"), empty);
    emptyBody->setWordWrap(false);
    emptyBody->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    emptyBody->setMaximumWidth(395);
    emptyLayout->addWidget(emptyBody, 0, Qt::AlignHCenter);
    emptyLayout->addSpacing(19);
    auto *emptyButton = makeButton(QStringLiteral("配置告警规则"), QStringLiteral("warm"),
                                   QStringLiteral("sliders"), empty);
    emptyButton->setMinimumWidth(150);
    emptyLayout->addWidget(emptyButton, 0, Qt::AlignHCenter);
    emptyLayout->addStretch(1);
    historyLayout->addWidget(empty, 1);

    auto *footer = makeCard(QStringLiteral("softBlueCard"), historyCard);
    auto *footerLayout = new QHBoxLayout(footer);
    footerLayout->setContentsMargins(14, 10, 14, 10);
    footerLayout->setSpacing(9);
    footerLayout->addWidget(new IconLabel(QStringLiteral("info"),
                                          QColor(QStringLiteral("#4778DF")), 18, footer));
    auto *footerText = makeLabel(
        QStringLiteral("告警只作教学提示，不构成医疗诊断；所有阈值与判定口径均待确认。"),
        QStringLiteral("bodyDark"), footer);
    footerText->setWordWrap(true);
    footerLayout->addWidget(footerText, 1);
    historyLayout->addWidget(footer);
    columns->addWidget(historyCard, 7);

    // ---- Right stack: teaching threshold + handling flow -------------------
    auto *rightColumn = new QVBoxLayout;
    rightColumn->setContentsMargins(0, 0, 0, 0);
    rightColumn->setSpacing(18);

    auto *threshold = makeCard(QStringLiteral("softWarmCard"), this);
    auto *thresholdLayout = new QVBoxLayout(threshold);
    thresholdLayout->setContentsMargins(23, 21, 23, 20);
    thresholdLayout->setSpacing(0);
    auto *thresholdTop = new QHBoxLayout;
    thresholdTop->setContentsMargins(0, 0, 0, 0);
    thresholdTop->addWidget(makeLabel(QStringLiteral("教学阈值提醒"),
                                      QStringLiteral("cardTitle"), threshold));
    thresholdTop->addStretch();
    thresholdTop->addWidget(makePill(QStringLiteral("未配置"), QStringLiteral("amber"), threshold));
    thresholdLayout->addLayout(thresholdTop);
    thresholdLayout->addStretch(1);
    thresholdLayout->addWidget(new OrbIllustration(
        QStringLiteral("sliders"), QColor(QStringLiteral("#DD9048")),
        QColor(QStringLiteral("#FFE6CE")), 116, threshold), 0, Qt::AlignHCenter);
    thresholdLayout->addSpacing(5);
    auto *thresholdTitle = makeLabel(QStringLiteral("尚未配置教学阈值"),
                                     QStringLiteral("emptyTitle"), threshold);
    thresholdTitle->setAlignment(Qt::AlignHCenter);
    thresholdLayout->addWidget(thresholdTitle);
    thresholdLayout->addSpacing(6);
    auto *thresholdBody = makeLabel(
        QStringLiteral("暂无默认规则或具体数值。阈值与触发条件需在指导范围内确认后再启用。"),
        QStringLiteral("emptyBody"), threshold);
    thresholdBody->setWordWrap(true);
    thresholdBody->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    thresholdLayout->addWidget(thresholdBody, 0, Qt::AlignHCenter);
    thresholdLayout->addSpacing(13);

    auto *ruleList = new QWidget(threshold);
    auto *ruleListLayout = new QVBoxLayout(ruleList);
    ruleListLayout->setContentsMargins(0, 0, 0, 0);
    ruleListLayout->setSpacing(7);
    const QList<QPair<QString, QString>> rules = {
        {QStringLiteral("低心率提醒"), QStringLiteral("#5A8AF4")},
        {QStringLiteral("高心率提醒"), QStringLiteral("#E19752")}
    };
    for (const auto &rule : rules) {
        auto *row = new QWidget(ruleList);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(7);
        auto *dot = new QLabel(QStringLiteral("●"), row);
        dot->setStyleSheet(QStringLiteral("color: %1; font-size: 9px;").arg(rule.second));
        rowLayout->addWidget(dot);
        rowLayout->addWidget(makeLabel(rule.first, QStringLiteral("bodyDark"), row));
        rowLayout->addStretch();
        rowLayout->addWidget(makePill(QStringLiteral("待配置"), QStringLiteral("neutral"), row));
        ruleListLayout->addWidget(row);
    }
    thresholdLayout->addWidget(ruleList);
    thresholdLayout->addStretch(1);
    rightColumn->addWidget(threshold, 5);

    auto *flow = makeCard(QStringLiteral("card"), this);
    auto *flowLayout = new QVBoxLayout(flow);
    flowLayout->setContentsMargins(23, 20, 23, 19);
    flowLayout->setSpacing(0);
    auto *flowTop = new QHBoxLayout;
    flowTop->setContentsMargins(0, 0, 0, 0);
    flowTop->setSpacing(8);
    flowTop->addWidget(new IconLabel(QStringLiteral("bell"),
                                     QColor(QStringLiteral("#D86A74")), 19, flow));
    flowTop->addWidget(makeLabel(QStringLiteral("处理流程"), QStringLiteral("cardTitle"), flow));
    flowTop->addStretch();
    flowLayout->addLayout(flowTop);
    flowLayout->addSpacing(13);
    flowLayout->addWidget(makeFlowRow(
        flow, QStringLiteral("01"), QStringLiteral("#D66B70"), QStringLiteral("#FFECE9"),
        QStringLiteral("触发并记录"),
        QStringLiteral("保存触发信息、来源与对应会话。")));
    flowLayout->addSpacing(10);
    flowLayout->addWidget(makeFlowRow(
        flow, QStringLiteral("02"), QStringLiteral("#D78A42"), QStringLiteral("#FFF0DF"),
        QStringLiteral("人工确认"),
        QStringLiteral("在界面中确认告警并记录处理状态。")));
    flowLayout->addSpacing(10);
    flowLayout->addWidget(makeFlowRow(
        flow, QStringLiteral("03"), QStringLiteral("#6B7FE8"), QStringLiteral("#EDF0FF"),
        QStringLiteral("留痕复核"),
        QStringLiteral("保留确认结果，供历史查询与报告引用。")));
    flowLayout->addStretch(1);
    rightColumn->addWidget(flow, 4);
    columns->addLayout(rightColumn, 5);

    contentLayout()->addLayout(columns, 1);
    theme::addShadow(historyCard, 34, 9, 20);
    theme::addShadow(threshold, 28, 8, 18);
    theme::addShadow(flow, 28, 8, 18);

    const auto showRuleNotice = [this] {
        notifyPreview(QStringLiteral("告警规则配置"));
    };
    connect(addRule, &QPushButton::clicked, this, showRuleNotice);
    connect(emptyButton, &QPushButton::clicked, this, showRuleNotice);
}

} // namespace pulselab::ui
