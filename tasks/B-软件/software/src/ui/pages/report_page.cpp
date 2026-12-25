#include "ui/pages/report_page.h"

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

QWidget *makeReportItem(QWidget *parent,
                        const QString &iconName,
                        const QString &iconColor,
                        const QString &iconBackground,
                        const QString &title,
                        const QString &description)
{
    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    layout->addWidget(makeIconTile(iconName, iconColor, iconBackground, 33, 10, row),
                      Qt::AlignVCenter);
    auto *text = new QVBoxLayout;
    text->setContentsMargins(0, 0, 0, 0);
    text->setSpacing(2);
    text->addWidget(makeLabel(title, QStringLiteral("itemTitle"), row));
    auto *body = makeLabel(description, QStringLiteral("muted"), row);
    body->setWordWrap(true);
    text->addWidget(body);
    layout->addLayout(text, 1);
    return row;
}

} // namespace

ReportPage::ReportPage(QWidget *parent)
    : PreviewPage(QStringLiteral("page_report"), parent)
{
    auto *header = new PageHeader(
        QStringLiteral("报告导出"),
        QStringLiteral("把监测数据、趋势与告警，整理为可追溯的教学记录"),
        this);
    auto *exportButton = makeButton(QStringLiteral("导出报告"), QStringLiteral("primary"),
                                    QStringLiteral("download"), this);
    header->addAction(exportButton);
    contentLayout()->addWidget(header);

    auto *top = new QHBoxLayout;
    top->setContentsMargins(0, 0, 0, 0);
    top->setSpacing(18);

    // ---- Navy/teal hero ----------------------------------------------------
    auto *hero = new ReportHero(this);
    auto *heroLayout = new QVBoxLayout(hero);
    heroLayout->setContentsMargins(31, 27, 31, 28);
    heroLayout->setSpacing(0);
    heroLayout->addWidget(makePill(QStringLiteral("报告尚未生成"), QStringLiteral("darkGlass"), hero),
                          0, Qt::AlignLeft);
    heroLayout->addSpacing(14);
    auto *heroTitle = makeLabel(QStringLiteral("把每一次监测\n整理成清晰的报告"),
                                QStringLiteral("heroTitle"), hero);
    heroLayout->addWidget(heroTitle);
    heroLayout->addSpacing(9);
    auto *heroBody = makeLabel(
        QStringLiteral("汇总受测者、设备与心率统计，\n保留来源、质量与时间范围，\n让教学观察有据可查。"),
        QStringLiteral("heroBody"), hero);
    heroBody->setWordWrap(true);
    heroLayout->addWidget(heroBody, 0, Qt::AlignLeft);
    heroLayout->addStretch(1);
    auto *configureButton = makeButton(QStringLiteral("配置导出内容"), QStringLiteral("glass"),
                                       QStringLiteral("sliders"), hero);
    configureButton->setMinimumWidth(150);
    heroLayout->addWidget(configureButton, 0, Qt::AlignLeft);
    top->addWidget(hero, 7);

    // ---- What the report will contain -------------------------------------
    auto *contents = makeCard(QStringLiteral("card"), this);
    auto *contentsLayout = new QVBoxLayout(contents);
    contentsLayout->setContentsMargins(22, 20, 22, 19);
    contentsLayout->setSpacing(0);
    auto *contentsTop = new QHBoxLayout;
    contentsTop->setContentsMargins(0, 0, 0, 0);
    contentsTop->addWidget(makeLabel(QStringLiteral("报告内容"), QStringLiteral("cardTitle"),
                                     contents));
    contentsTop->addStretch();
    contentsTop->addWidget(makePill(QStringLiteral("未生成"), QStringLiteral("neutral"), contents));
    contentsLayout->addLayout(contentsTop);
    contentsLayout->addSpacing(13);

    const QList<QStringList> reportItems = {
        {QStringLiteral("users"), QStringLiteral("#3F76F0"), QStringLiteral("#EAF2FF"),
         QStringLiteral("基本信息"), QStringLiteral("受测者教学假名、监测时间与设备")},
        {QStringLiteral("heart-pulse"), QStringLiteral("#DB6875"), QStringLiteral("#FFEEEE"),
         QStringLiteral("心率统计"), QStringLiteral("平均、最高、最低与有效记录数")},
        {QStringLiteral("trend"), QStringLiteral("#6D67D9"), QStringLiteral("#EEEFFF"),
         QStringLiteral("趋势图示"), QStringLiteral("按时间聚合的变化趋势")},
        {QStringLiteral("bell"), QStringLiteral("#D78942"), QStringLiteral("#FFF1E0"),
         QStringLiteral("告警记录"), QStringLiteral("触发与确认处理摘要")},
        {QStringLiteral("shield"), QStringLiteral("#1396AA"), QStringLiteral("#E2F7FA"),
         QStringLiteral("数据质量"), QStringLiteral("信号质量、数据来源与处理口径")}
    };
    for (int i = 0; i < reportItems.size(); ++i) {
        const QStringList &item = reportItems.at(i);
        contentsLayout->addWidget(makeReportItem(
            contents, item.at(0), item.at(1), item.at(2), item.at(3), item.at(4)));
        if (i + 1 < reportItems.size()) {
            contentsLayout->addSpacing(8);
        }
    }
    contentsLayout->addStretch(1);
    top->addWidget(contents, 5);
    contentLayout()->addLayout(top, 1);

    // ---- Recent exports ----------------------------------------------------
    auto *recent = makeCard(QStringLiteral("card"), this);
    auto *recentLayout = new QVBoxLayout(recent);
    recentLayout->setContentsMargins(24, 20, 24, 19);
    recentLayout->setSpacing(0);
    auto *recentTop = new QHBoxLayout;
    recentTop->setContentsMargins(0, 0, 0, 0);
    recentTop->addWidget(makeLabel(QStringLiteral("最近导出"), QStringLiteral("cardTitle"), recent));
    recentTop->addSpacing(10);
    recentTop->addWidget(makeLabel(QStringLiteral("导出的文件会按时间记录在这里"),
                                   QStringLiteral("muted"), recent));
    recentTop->addStretch();
    recentTop->addWidget(makePill(QStringLiteral("暂无导出"), QStringLiteral("neutral"), recent));
    recentLayout->addLayout(recentTop);
    recentLayout->addStretch(1);

    auto *emptyRow = new QHBoxLayout;
    emptyRow->setContentsMargins(4, 2, 4, 2);
    emptyRow->setSpacing(22);
    emptyRow->addWidget(new OrbIllustration(
        QStringLiteral("file-text"), QColor(QStringLiteral("#4E7DEF")),
        QColor(QStringLiteral("#E8F0FF")), 112, recent), 0, Qt::AlignVCenter);
    auto *emptyText = new QVBoxLayout;
    emptyText->setContentsMargins(0, 0, 0, 0);
    emptyText->setSpacing(6);
    emptyText->addStretch(1);
    emptyText->addWidget(makeLabel(QStringLiteral("还没有导出的报告"),
                                   QStringLiteral("emptyTitle"), recent));
    auto *emptyBody = makeLabel(
        QStringLiteral("有可用的监测记录后，可按时间范围与数据来源生成报告；每次导出都会记录时间、范围与文件格式。"),
        QStringLiteral("emptyBody"), recent);
    emptyBody->setWordWrap(true);
    emptyBody->setMaximumWidth(640);
    emptyText->addWidget(emptyBody);
    emptyText->addStretch(1);
    emptyRow->addLayout(emptyText, 1);

    auto *privacy = makeCard(QStringLiteral("softBlueCard"), recent);
    privacy->setMaximumWidth(250);
    auto *privacyLayout = new QHBoxLayout(privacy);
    privacyLayout->setContentsMargins(12, 10, 12, 10);
    privacyLayout->setSpacing(8);
    privacyLayout->addWidget(new IconLabel(QStringLiteral("shield"),
                                           QColor(QStringLiteral("#4C75DA")), 18, privacy),
                             Qt::AlignTop);
    auto *privacyText = makeLabel(
        QStringLiteral("仅含教学假名与监测摘要，\n不写入真实身份信息。"),
        QStringLiteral("bodyDark"), privacy);
    privacyText->setWordWrap(true);
    privacyLayout->addWidget(privacyText, 1);
    emptyRow->addWidget(privacy, 0, Qt::AlignVCenter);
    recentLayout->addLayout(emptyRow);
    recentLayout->addStretch(1);
    contentLayout()->addWidget(recent);

    theme::addShadow(contents, 32, 9, 19);
    theme::addShadow(recent, 34, 9, 18);

    const auto exportNotice = [this] {
        notifyPreview(QStringLiteral("报告导出与格式选择"));
    };
    connect(exportButton, &QPushButton::clicked, this, exportNotice);
    connect(configureButton, &QPushButton::clicked, this, [this] {
        notifyPreview(QStringLiteral("导出内容配置"));
    });
}

} // namespace pulselab::ui
