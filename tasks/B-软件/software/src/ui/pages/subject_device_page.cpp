#include "ui/pages/subject_device_page.h"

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

struct EmptyBlock {
    QWidget *widget = nullptr;
    QPushButton *button = nullptr;
};

EmptyBlock makeEmptyBlock(QWidget *parent,
                          const QString &iconName,
                          const QColor &accent,
                          const QColor &softBackground,
                          const QString &title,
                          const QString &description,
                          const QString &buttonText,
                          const QString &buttonVariant)
{
    auto *block = new QWidget(parent);
    block->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *layout = new QVBoxLayout(block);
    layout->setContentsMargins(8, 6, 8, 6);
    layout->setSpacing(0);
    layout->addStretch(1);

    auto *orb = new OrbIllustration(iconName, accent, softBackground, 132, block);
    layout->addWidget(orb, 0, Qt::AlignHCenter);
    layout->addSpacing(10);

    auto *heading = makeLabel(title, QStringLiteral("emptyTitle"), block);
    heading->setAlignment(Qt::AlignHCenter);
    layout->addWidget(heading);
    layout->addSpacing(7);

    auto *body = makeLabel(description, QStringLiteral("emptyBody"), block);
    body->setWordWrap(false);
    body->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    body->setMaximumWidth(365);
    layout->addWidget(body, 0, Qt::AlignHCenter);
    layout->addSpacing(18);

    auto *button = makeButton(buttonText, buttonVariant, QStringLiteral("plus"), block);
    button->setMinimumWidth(148);
    layout->addWidget(button, 0, Qt::AlignHCenter);
    layout->addStretch(1);
    return {block, button};
}

} // namespace

SubjectDevicePage::SubjectDevicePage(QWidget *parent)
    : PreviewPage(QStringLiteral("page_subject_device"), parent)
{
    auto *header = new PageHeader(
        QStringLiteral("受测者与设备管理"),
        QStringLiteral("以教学假名管理档案与采集设备，让每一次观察都有据可查"),
        this);
    auto *headerAdd = makeButton(QStringLiteral("新增受测者"), QStringLiteral("primary"),
                                 QStringLiteral("user-plus"), this);
    header->addAction(headerAdd);
    contentLayout()->addWidget(header);

    auto *stats = new QHBoxLayout;
    stats->setContentsMargins(0, 0, 0, 0);
    stats->setSpacing(16);
    stats->addWidget(makeSummaryCard(
        QStringLiteral("users"), QStringLiteral("#346FF4"), QStringLiteral("#EAF2FF"),
        QStringLiteral("受测者档案"), QStringLiteral("--"), QStringLiteral("人"), this), 1);
    stats->addWidget(makeSummaryCard(
        QStringLiteral("watch"), QStringLiteral("#169FB2"), QStringLiteral("#E2F8FB"),
        QStringLiteral("已登记设备"), QStringLiteral("--"), QStringLiteral("台"), this), 1);
    stats->addWidget(makeSummaryCard(
        QStringLiteral("link"), QStringLiteral("#6A66DB"), QStringLiteral("#EEEFFF"),
        QStringLiteral("采集链路"), QStringLiteral("未连接"), QString(), this), 1);
    contentLayout()->addLayout(stats);

    auto *columns = new QHBoxLayout;
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(18);

    // ---- Teaching-nickname archive ----------------------------------------
    auto *subjects = makeCard(QStringLiteral("card"), this);
    auto *subjectsLayout = new QVBoxLayout(subjects);
    subjectsLayout->setContentsMargins(24, 22, 24, 21);
    subjectsLayout->setSpacing(0);

    auto *subjectsTop = new QHBoxLayout;
    subjectsTop->setContentsMargins(0, 0, 0, 0);
    subjectsTop->setSpacing(10);
    auto *subjectsHeading = new QVBoxLayout;
    subjectsHeading->setContentsMargins(0, 0, 0, 0);
    subjectsHeading->setSpacing(4);
    subjectsHeading->addWidget(makeLabel(QStringLiteral("受测者档案"),
                                         QStringLiteral("cardTitle"), subjects));
    subjectsHeading->addWidget(makeLabel(QStringLiteral("只保存教学假名与必要的观察信息"),
                                         QStringLiteral("muted"), subjects));
    subjectsTop->addLayout(subjectsHeading);
    subjectsTop->addStretch();
    subjectsTop->addWidget(makePill(QStringLiteral("暂无档案"), QStringLiteral("neutral"),
                                    subjects), 0, Qt::AlignTop);
    subjectsLayout->addLayout(subjectsTop);

    EmptyBlock subjectEmpty = makeEmptyBlock(
        subjects, QStringLiteral("users"),
        QColor(QStringLiteral("#4B7DF2")), QColor(QStringLiteral("#E7F0FF")),
        QStringLiteral("还没有受测者档案"),
        QStringLiteral("登记教学假名与必要的观察信息，\n开始一次新的监测。"),
        QStringLiteral("新增受测者"), QStringLiteral("softBlue"));
    subjectsLayout->addWidget(subjectEmpty.widget, 1);

    auto *privacy = makeCard(QStringLiteral("softBlueCard"), subjects);
    auto *privacyLayout = new QHBoxLayout(privacy);
    privacyLayout->setContentsMargins(14, 10, 14, 10);
    privacyLayout->setSpacing(10);
    privacyLayout->addWidget(new IconLabel(QStringLiteral("shield"),
                                           QColor(QStringLiteral("#3E77EB")), 19, privacy));
    auto *privacyText = makeLabel(
        QStringLiteral("隐私边界  ·  仅使用教学假名，不采集真实身份证号、病历或人脸信息。"),
        QStringLiteral("bodyDark"), privacy);
    privacyText->setWordWrap(true);
    privacyLayout->addWidget(privacyText, 1);
    subjectsLayout->addSpacing(12);
    subjectsLayout->addWidget(privacy);

    // ---- Device registry ---------------------------------------------------
    auto *devices = makeCard(QStringLiteral("card"), this);
    auto *devicesLayout = new QVBoxLayout(devices);
    devicesLayout->setContentsMargins(24, 22, 24, 21);
    devicesLayout->setSpacing(0);

    auto *devicesTop = new QHBoxLayout;
    devicesTop->setContentsMargins(0, 0, 0, 0);
    devicesTop->setSpacing(10);
    auto *devicesHeading = new QVBoxLayout;
    devicesHeading->setContentsMargins(0, 0, 0, 0);
    devicesHeading->setSpacing(4);
    devicesHeading->addWidget(makeLabel(QStringLiteral("采集设备"),
                                        QStringLiteral("cardTitle"), devices));
    devicesHeading->addWidget(makeLabel(QStringLiteral("在连接前先登记设备身份与来源"),
                                        QStringLiteral("muted"), devices));
    devicesTop->addLayout(devicesHeading);
    devicesTop->addStretch();
    devicesTop->addWidget(makePill(QStringLiteral("暂无设备"), QStringLiteral("neutral"),
                                   devices), 0, Qt::AlignTop);
    devicesLayout->addLayout(devicesTop);

    EmptyBlock deviceEmpty = makeEmptyBlock(
        devices, QStringLiteral("watch"),
        QColor(QStringLiteral("#13A1B3")), QColor(QStringLiteral("#DDF7FA")),
        QStringLiteral("尚未登记采集设备"),
        QStringLiteral("登记后可在此查看设备编号与接入方式。\n真实采集设备与通信链路留待后续步骤接入。"),
        QStringLiteral("登记采集设备"), QStringLiteral("softMint"));
    devicesLayout->addWidget(deviceEmpty.widget, 1);

    auto *sourceStrip = makeCard(QStringLiteral("softMintCard"), devices);
    auto *sourceLayout = new QHBoxLayout(sourceStrip);
    sourceLayout->setContentsMargins(15, 10, 15, 10);
    sourceLayout->setSpacing(8);
    sourceLayout->addWidget(makeLabel(QStringLiteral("数据来源"), QStringLiteral("metricLabel"),
                                      sourceStrip));
    sourceLayout->addSpacing(2);
    sourceLayout->addWidget(makePill(QStringLiteral("模拟数据"), QStringLiteral("blue"), sourceStrip));
    sourceLayout->addWidget(makePill(QStringLiteral("真实设备"), QStringLiteral("mint"), sourceStrip));
    sourceLayout->addStretch();
    sourceLayout->addWidget(makeLabel(QStringLiteral("全程区分来源"), QStringLiteral("muted"),
                                      sourceStrip));
    devicesLayout->addSpacing(12);
    devicesLayout->addWidget(sourceStrip);

    columns->addWidget(subjects, 1);
    columns->addWidget(devices, 1);
    contentLayout()->addLayout(columns, 1);

    theme::addShadow(subjects, 34, 9, 20);
    theme::addShadow(devices, 34, 9, 20);

    connect(headerAdd, &QPushButton::clicked, this, [this] {
        notifyPreview(QStringLiteral("受测者档案新增"));
    });
    connect(subjectEmpty.button, &QPushButton::clicked, this, [this] {
        notifyPreview(QStringLiteral("受测者档案新增"));
    });
    connect(deviceEmpty.button, &QPushButton::clicked, this, [this] {
        notifyPreview(QStringLiteral("采集设备登记"));
    });
}

} // namespace pulselab::ui
