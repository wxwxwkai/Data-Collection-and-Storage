#include "ui/pages/history_page.h"

#include "ui/theme.h"
#include "ui/widgets/icon_label.h"
#include "ui/widgets/page_header.h"
#include "ui/widgets/ui_kit.h"
#include "ui/widgets/visual_widgets.h"

#include <QButtonGroup>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSizePolicy>
#include <QVBoxLayout>

namespace pulselab::ui {

HistoryPage::HistoryPage(QWidget *parent)
    : PreviewPage(QStringLiteral("page_history"), parent)
{
    auto *header = new PageHeader(
        QStringLiteral("历史趋势分析"),
        QStringLiteral("按时间回看每一次有效监测，理解脉搏变化"),
        this);
    auto *queryButton = makeButton(QStringLiteral("查询数据"), QStringLiteral("primary"),
                                   QStringLiteral("search"), this);
    header->addAction(queryButton);
    contentLayout()->addWidget(header);

    // ---- Filter bar --------------------------------------------------------
    auto *filter = makeCard(QStringLiteral("card"), this);
    auto *filterLayout = new QHBoxLayout(filter);
    filterLayout->setContentsMargins(17, 13, 17, 13);
    filterLayout->setSpacing(9);
    auto *timeFilter = makeButton(QStringLiteral("近 7 天"), QStringLiteral("filter"),
                                  QStringLiteral("calendar"), filter);
    timeFilter->setMinimumWidth(112);
    auto *subjectFilter = makeButton(QStringLiteral("全部受测者"), QStringLiteral("filter"),
                                     QStringLiteral("users"), filter);
    subjectFilter->setMinimumWidth(132);
    filterLayout->addWidget(timeFilter);
    filterLayout->addWidget(subjectFilter);
    filterLayout->addSpacing(5);

    auto *segments = makeCard(QStringLiteral("segmentHost"), filter);
    segments->setFixedHeight(40);
    auto *segmentLayout = new QHBoxLayout(segments);
    segmentLayout->setContentsMargins(3, 3, 3, 3);
    segmentLayout->setSpacing(1);
    const QStringList originNames = {
        QStringLiteral("全部来源"),
        QStringLiteral("模拟"),
        QStringLiteral("真实设备")
    };
    for (int i = 0; i < originNames.size(); ++i) {
        auto *segment = makeButton(originNames.at(i), QStringLiteral("segment"), QString(), segments);
        segment->setCheckable(true);
        segment->setAutoExclusive(true);
        if (i == 0) {
            segment->setChecked(true);
        }
        segmentLayout->addWidget(segment);
        connect(segment, &QPushButton::clicked, this, [this] {
            notifyPreview(QStringLiteral("数据来源筛选"));
        });
    }
    filterLayout->addWidget(segments);
    filterLayout->addStretch();
    filterLayout->addWidget(makeLabel(QStringLiteral("按时间范围查询 · 后续支持聚合"),
                                      QStringLiteral("muted"), filter));
    contentLayout()->addWidget(filter);

    // ---- Four summary placeholders ---------------------------------------
    auto *stats = new QHBoxLayout;
    stats->setContentsMargins(0, 0, 0, 0);
    stats->setSpacing(14);
    stats->addWidget(makeSummaryCard(
        QStringLiteral("heart-pulse"), QStringLiteral("#346FF4"), QStringLiteral("#EAF2FF"),
        QStringLiteral("平均心率"), QStringLiteral("--"), QStringLiteral("bpm"), this), 1);
    stats->addWidget(makeSummaryCard(
        QStringLiteral("trend"), QStringLiteral("#149BAC"), QStringLiteral("#E1F7FA"),
        QStringLiteral("最高心率"), QStringLiteral("--"), QStringLiteral("bpm"), this), 1);
    stats->addWidget(makeSummaryCard(
        QStringLiteral("activity"), QStringLiteral("#6A66DB"), QStringLiteral("#EEEFFF"),
        QStringLiteral("最低心率"), QStringLiteral("--"), QStringLiteral("bpm"), this), 1);
    stats->addWidget(makeSummaryCard(
        QStringLiteral("database"), QStringLiteral("#10A184"), QStringLiteral("#E1F9F1"),
        QStringLiteral("有效记录"), QStringLiteral("--"), QStringLiteral("条"), this), 1);
    contentLayout()->addLayout(stats);

    // ---- Trend + insight ---------------------------------------------------
    auto *columns = new QHBoxLayout;
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(18);

    auto *chartCard = makeCard(QStringLiteral("card"), this);
    auto *chartLayout = new QVBoxLayout(chartCard);
    chartLayout->setContentsMargins(24, 21, 24, 18);
    chartLayout->setSpacing(0);
    auto *chartTop = new QHBoxLayout;
    chartTop->setContentsMargins(0, 0, 0, 0);
    auto *chartTitles = new QVBoxLayout;
    chartTitles->setContentsMargins(0, 0, 0, 0);
    chartTitles->setSpacing(4);
    chartTitles->addWidget(makeLabel(QStringLiteral("心率趋势"), QStringLiteral("cardTitle"),
                                     chartCard));
    chartTitles->addWidget(makeLabel(QStringLiteral("按时间聚合的心率变化 · 仅展示有效记录"),
                                     QStringLiteral("muted"), chartCard));
    chartTop->addLayout(chartTitles);
    chartTop->addStretch();
    chartTop->addWidget(makePill(QStringLiteral("等待记录"), QStringLiteral("neutral"), chartCard),
                        0, Qt::AlignTop);
    chartLayout->addLayout(chartTop);
    chartLayout->addSpacing(14);
    chartLayout->addWidget(new TrendPreview(chartCard), 1);
    chartLayout->addSpacing(11);
    auto *chartFooter = new QHBoxLayout;
    chartFooter->setContentsMargins(2, 0, 2, 0);
    chartFooter->setSpacing(8);
    chartFooter->addWidget(new IconLabel(QStringLiteral("info"),
                                         QColor(QStringLiteral("#8098BF")), 16, chartCard));
    chartFooter->addWidget(makeLabel(QStringLiteral("趋势、阈值参考与统计会随有效记录逐步生成"),
                                     QStringLiteral("muted"), chartCard));
    chartFooter->addStretch();
    chartFooter->addWidget(makeLabel(QStringLiteral("教学观察 · 非诊断"),
                                     QStringLiteral("muted"), chartCard));
    chartLayout->addLayout(chartFooter);
    columns->addWidget(chartCard, 7);

    auto *insight = makeCard(QStringLiteral("softVioletCard"), this);
    auto *insightLayout = new QVBoxLayout(insight);
    insightLayout->setContentsMargins(24, 21, 24, 20);
    insightLayout->setSpacing(0);
    auto *insightTop = new QHBoxLayout;
    insightTop->setContentsMargins(0, 0, 0, 0);
    insightTop->setSpacing(8);
    insightTop->addWidget(new IconLabel(QStringLiteral("sparkle"),
                                        QColor(QStringLiteral("#7168E0")), 20, insight));
    insightTop->addWidget(makeLabel(QStringLiteral("趋势小结"), QStringLiteral("cardTitle"), insight));
    insightTop->addStretch();
    insightTop->addWidget(makePill(QStringLiteral("待生成"), QStringLiteral("violet"), insight),
                          0, Qt::AlignTop);
    insightLayout->addLayout(insightTop);
    insightLayout->addStretch(1);
    insightLayout->addWidget(new OrbIllustration(
        QStringLiteral("sparkle"), QColor(QStringLiteral("#7168E0")),
        QColor(QStringLiteral("#E5E6FF")), 124, insight), 0, Qt::AlignHCenter);
    insightLayout->addSpacing(6);
    auto *insightTitle = makeLabel(QStringLiteral("暂无趋势小结"), QStringLiteral("emptyTitle"), insight);
    insightTitle->setAlignment(Qt::AlignHCenter);
    insightLayout->addWidget(insightTitle);
    insightLayout->addSpacing(7);
    auto *insightBody = makeLabel(
        QStringLiteral("汇总平均心率、变化范围与信号质量，\n帮助你回看一段时间内的变化。"),
        QStringLiteral("emptyBody"), insight);
    insightBody->setWordWrap(false);
    insightBody->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    insightLayout->addWidget(insightBody, 0, Qt::AlignHCenter);
    insightLayout->addStretch(1);
    auto *insightNote = makeCard(QStringLiteral("softBlueCard"), insight);
    auto *insightNoteLayout = new QHBoxLayout(insightNote);
    insightNoteLayout->setContentsMargins(12, 9, 12, 9);
    insightNoteLayout->setSpacing(7);
    insightNoteLayout->addWidget(new IconLabel(QStringLiteral("shield"),
                                               QColor(QStringLiteral("#5A76D6")), 17, insightNote));
    auto *noteText = makeLabel(QStringLiteral("只呈现有效记录，结论仅用于教学观察。"),
                               QStringLiteral("bodyDark"), insightNote);
    noteText->setWordWrap(true);
    insightNoteLayout->addWidget(noteText, 1);
    insightLayout->addWidget(insightNote);
    columns->addWidget(insight, 4);
    contentLayout()->addLayout(columns, 1);

    theme::addShadow(chartCard, 34, 9, 20);
    theme::addShadow(insight, 30, 9, 18);

    const auto queryNotice = [this] {
        notifyPreview(QStringLiteral("历史范围查询与聚合"));
    };
    connect(queryButton, &QPushButton::clicked, this, queryNotice);
    connect(timeFilter, &QPushButton::clicked, this, [this] {
        notifyPreview(QStringLiteral("时间范围筛选"));
    });
    connect(subjectFilter, &QPushButton::clicked, this, [this] {
        notifyPreview(QStringLiteral("受测者筛选"));
    });
}

} // namespace pulselab::ui
