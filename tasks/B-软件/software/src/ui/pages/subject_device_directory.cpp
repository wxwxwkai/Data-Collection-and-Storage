#include "ui/pages/subject_device_page.h"

#include "services/auth_service.h"
#include "services/subject_device_service.h"
#include "ui/theme.h"
#include "ui/widgets/icon_label.h"
#include "ui/widgets/page_header.h"
#include "ui/widgets/ui_kit.h"
#include "ui/widgets/visual_widgets.h"

#include <QDateTime>
#include <QDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QFormLayout>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QHash>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QStyle>
#include <QVBoxLayout>

namespace pulselab::ui {
namespace {

constexpr int kDirectoryAliasLimit = 32;
constexpr int kDirectoryDeviceNameLimit = 64;
constexpr int kDirectoryNameWidth = 164;

QString tooltipTimestamp(qint64 utcMs)
{
    return QDateTime::fromMSecsSinceEpoch(utcMs).toLocalTime()
        .toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}

QString displayZoneTimestamp(qint64 utcMs)
{
    return QDateTime::fromMSecsSinceEpoch(utcMs).toLocalTime()
        .toString(QStringLiteral("MM-dd HH:mm"));
}

void repolish(QWidget *widget)
{
    if (!widget) {
        return;
    }
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

void setLabelState(QLabel *label, const QString &state)
{
    if (!label) {
        return;
    }
    label->setProperty("state", state);
    repolish(label);
}

QLabel *metricValueLabel(QFrame *card, const QString &objectName)
{
    const QList<QLabel *> labels = card->findChildren<QLabel *>();
    for (QLabel *label : labels) {
        if (label->property("role").toString() == QStringLiteral("metricValue")) {
            label->setObjectName(objectName);
            return label;
        }
    }
    return nullptr;
}

QLabel *elidedNameLabel(const QString &text, const QString &objectName, QWidget *parent)
{
    auto *label = makeLabel(QString(), QStringLiteral("directoryName"), parent);
    label->setObjectName(objectName);
    label->setTextFormat(Qt::PlainText);
    label->setMaximumWidth(kDirectoryNameWidth);
    label->ensurePolished();
    label->setText(QFontMetrics(label->font()).elidedText(
        text, Qt::ElideRight, kDirectoryNameWidth));
    label->setToolTip(text);
    return label;
}

QLineEdit *makeDirectoryInput(const QString &objectName, const QString &placeholder,
                              QWidget *parent)
{
    auto *input = new QLineEdit(parent);
    input->setObjectName(objectName);
    input->setProperty("directoryField", true);
    input->setPlaceholderText(placeholder);
    input->setFixedHeight(44);
    input->setClearButtonEnabled(false);
    input->setMaxLength(128);
    return input;
}

QPushButton *makeCompactButton(const QString &text, const QString &variant,
                               const QString &objectName, QWidget *parent)
{
    auto *button = makeButton(text, variant, QString(), parent);
    button->setObjectName(objectName);
    button->setFixedHeight(32);
    button->setFixedWidth(64);
    return button;
}

QScrollArea *makeListScroll(const QString &objectName, QWidget *parent)
{
    auto *scroll = new QScrollArea(parent);
    scroll->setObjectName(objectName);
    scroll->setProperty("directoryList", true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    scroll->setFocusPolicy(Qt::NoFocus);
    return scroll;
}

QWidget *makeDirectoryEmpty(const QString &iconName, const QColor &accent,
                            const QColor &softBackground, const QString &title,
                            const QString &description, QWidget *parent)
{
    auto *empty = new QWidget(parent);
    empty->setObjectName(QStringLiteral("directoryEmptyState"));
    auto *layout = new QVBoxLayout(empty);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(0);
    layout->addStretch(1);
    layout->addWidget(new OrbIllustration(iconName, accent, softBackground, 94, empty),
                      0, Qt::AlignHCenter);
    layout->addSpacing(9);
    auto *heading = makeLabel(title, QStringLiteral("directoryEmptyTitle"), empty);
    heading->setAlignment(Qt::AlignHCenter);
    layout->addWidget(heading);
    layout->addSpacing(5);
    auto *body = makeLabel(description, QStringLiteral("directoryEmptyBody"), empty);
    body->setAlignment(Qt::AlignHCenter);
    body->setWordWrap(true);
    body->setMaximumWidth(350);
    layout->addWidget(body, 0, Qt::AlignHCenter);
    layout->addStretch(1);
    return empty;
}

QWidget *makeDirectoryListHost(QScrollArea *scroll, const QString &objectName)
{
    if (QWidget *old = scroll->takeWidget()) {
        old->hide();
        old->deleteLater();
    }
    auto *host = new QWidget;
    host->setObjectName(objectName);
    host->setProperty("directoryListHost", true);
    auto *layout = new QVBoxLayout(host);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(7);
    scroll->setWidget(host);
    return host;
}

void addLoadFailure(QWidget *host, QVBoxLayout *layout, const QString &message)
{
    auto *label = makeLabel(message, QStringLiteral("directoryLoadError"), host);
    label->setWordWrap(true);
    label->setAlignment(Qt::AlignCenter);
    layout->addStretch(1);
    layout->addWidget(label);
    layout->addStretch(1);
}

} // namespace

SubjectDevicePage::SubjectDevicePage(services::SubjectDeviceService &service, QWidget *parent,
                                     services::AuthService *auth, qint64 actorAccountId,
                                     bool memberMode)
    : PreviewPage(QStringLiteral("page_subject_device"), parent)
    , m_service(&service)
    , m_auth(auth)
    , m_actorAccountId(actorAccountId)
    , m_memberMode(memberMode && auth != nullptr && actorAccountId > 0)
{
    auto *header = new PageHeader(
        QStringLiteral("受测者与设备管理"),
        m_memberMode
            ? QStringLiteral("查看当前账号的个人档案与采集设备，信息仅保存在本机数据库")
            : QStringLiteral("管理教学假名与本地设备，所有有效变更即时保存到本机数据库"),
        this, m_memberMode ? QStringLiteral("个人中心") : QStringLiteral("本机档案"));
    auto *headerAdd = makeButton(QStringLiteral("新增受测者"), QStringLiteral("primary"),
                                 QStringLiteral("user-plus"), this);
    headerAdd->setObjectName(QStringLiteral("headerAddSubjectButton"));
    header->addAction(headerAdd);
    contentLayout()->addWidget(header);

    auto *stats = new QHBoxLayout;
    stats->setContentsMargins(0, 0, 0, 0);
      stats->setSpacing(16);
    const QString firstTitle = m_memberMode ? QStringLiteral("个人档案") : QStringLiteral("受测者档案");
    const QString firstValue = m_memberMode ? QStringLiteral("—") : QStringLiteral("0");
    const QString firstUnit = m_memberMode ? QStringLiteral("BMI") : QStringLiteral("人");
    auto *subjectStat = makeSummaryCard(
        QStringLiteral("users"), QStringLiteral("#346FF4"), QStringLiteral("#EAF2FF"),
        firstTitle, firstValue, firstUnit, this);
    m_subjectCountValue = metricValueLabel(subjectStat, QStringLiteral("subjectCountValue"));
    stats->addWidget(subjectStat, 1);
    auto *deviceStat = makeSummaryCard(
        QStringLiteral("watch"), QStringLiteral("#169FB2"), QStringLiteral("#E2F8FB"),
        QStringLiteral("已登记设备"), QStringLiteral("0"), QStringLiteral("台"), this);
    m_deviceCountValue = metricValueLabel(deviceStat, QStringLiteral("deviceCountValue"));
    stats->addWidget(deviceStat, 1);
    auto *storageStat = makeSummaryCard(
        QStringLiteral("database"), QStringLiteral("#6A66DB"), QStringLiteral("#EEEFFF"),
        QStringLiteral("本地存储"), QStringLiteral("正常"), QStringLiteral("SQLite"), this);
    m_storageValue = metricValueLabel(storageStat, QStringLiteral("directoryStorageValue"));
    stats->addWidget(storageStat, 1);
    contentLayout()->addLayout(stats);

    auto *columns = new QHBoxLayout;
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(18);

    // ------------------------------------------------------- subjects card --
    auto *subjects = makeCard(QStringLiteral("card"), this);
    auto *subjectsLayout = new QVBoxLayout(subjects);
    subjectsLayout->setContentsMargins(24, 20, 24, 18);
    subjectsLayout->setSpacing(0);

    auto *subjectsTop = new QHBoxLayout;
    subjectsTop->setContentsMargins(0, 0, 0, 0);
    subjectsTop->setSpacing(10);
    auto *subjectsHeading = new QVBoxLayout;
    subjectsHeading->setContentsMargins(0, 0, 0, 0);
    subjectsHeading->setSpacing(3);
    auto *subjectsTitleRow = new QHBoxLayout;
    subjectsTitleRow->setContentsMargins(0, 0, 0, 0);
    subjectsTitleRow->setSpacing(9);
    subjectsTitleRow->addWidget(makeLabel(QStringLiteral("受测者档案"),
                                           QStringLiteral("cardTitle"), subjects));
    m_subjectStatusPill = makePill(QStringLiteral("0 位"), QStringLiteral("neutral"),
                                    subjects);
    m_subjectStatusPill->setObjectName(QStringLiteral("subjectDirectoryCountPill"));
    subjectsTitleRow->addWidget(m_subjectStatusPill, 0, Qt::AlignVCenter);
    subjectsTitleRow->addStretch(1);
    subjectsHeading->addLayout(subjectsTitleRow);
    subjectsHeading->addWidget(makeLabel(
        QStringLiteral("使用教学假名登记。停用后保留记录，可随时重新启用"),
        QStringLiteral("muted"), subjects));
    subjectsTop->addLayout(subjectsHeading, 1);
    subjectsLayout->addLayout(subjectsTop);
    subjectsLayout->addSpacing(9);

    m_subjectFieldLabel = makeLabel(QStringLiteral("新增教学假名"),
                                    QStringLiteral("directoryFieldLabel"), subjects);
    m_subjectCounter = makeLabel(QStringLiteral("0 / 32"),
                                 QStringLiteral("directoryCounter"), subjects);
    m_subjectCounter->setObjectName(QStringLiteral("subjectAliasCounter"));
    auto *subjectLabelRow = new QHBoxLayout;
    subjectLabelRow->setContentsMargins(0, 0, 0, 0);
    subjectLabelRow->setSpacing(8);
    subjectLabelRow->addWidget(m_subjectFieldLabel);
    subjectLabelRow->addStretch(1);
    subjectLabelRow->addWidget(m_subjectCounter);
    subjectsLayout->addLayout(subjectLabelRow);
    subjectsLayout->addSpacing(5);

    auto *subjectInputRow = new QHBoxLayout;
    subjectInputRow->setContentsMargins(0, 0, 0, 0);
    subjectInputRow->setSpacing(8);
    m_subjectInput = makeDirectoryInput(QStringLiteral("subjectAliasInput"),
                                        QStringLiteral("例如：教学受测者 A"), subjects);
    m_subjectInput->setAccessibleName(QStringLiteral("教学假名"));
    subjectInputRow->addWidget(m_subjectInput, 1);
    m_subjectSubmit = makeButton(QStringLiteral("新增受测者"), QStringLiteral("softBlue"),
                                 QStringLiteral("plus"), subjects);
    m_subjectSubmit->setObjectName(QStringLiteral("subjectSubmitButton"));
    m_subjectSubmit->setMinimumWidth(118);
    subjectInputRow->addWidget(m_subjectSubmit);
    m_subjectCancel = makeButton(QStringLiteral("取消"), QStringLiteral("secondary"),
                                 QString(), subjects);
    m_subjectCancel->setObjectName(QStringLiteral("subjectCancelButton"));
    m_subjectCancel->setFixedWidth(64);
    m_subjectCancel->hide();
    subjectInputRow->addWidget(m_subjectCancel);
    subjectsLayout->addLayout(subjectInputRow);
    subjectsLayout->addSpacing(4);
    m_subjectMessage = makeLabel(QString(), QStringLiteral("directoryMessage"), subjects);
    m_subjectMessage->setObjectName(QStringLiteral("subjectFormMessage"));
    m_subjectMessage->setMinimumHeight(20);
    m_subjectMessage->setTextFormat(Qt::PlainText);
    subjectsLayout->addWidget(m_subjectMessage);
    subjectsLayout->addSpacing(5);

    m_subjectScroll = makeListScroll(QStringLiteral("subjectListScroll"), subjects);
    subjectsLayout->addWidget(m_subjectScroll, 1);
    subjectsLayout->addSpacing(10);

    auto *privacy = makeCard(QStringLiteral("softBlueCard"), subjects);
    auto *privacyLayout = new QHBoxLayout(privacy);
    privacyLayout->setContentsMargins(13, 12, 13, 12);
    privacyLayout->setSpacing(9);
    privacyLayout->addWidget(new IconLabel(QStringLiteral("shield"),
                                           QColor(QStringLiteral("#3E77EB")), 18, privacy));
    auto *privacyText = makeLabel(
        QStringLiteral("请使用教学假名登记受测者，保护个人隐私。"),
        QStringLiteral("bodyDark"), privacy);
    privacyText->setWordWrap(true);
    privacyLayout->addWidget(privacyText, 1);
    subjectsLayout->addWidget(privacy);

    // -------------------------------------------------------- devices card --
    auto *devices = makeCard(QStringLiteral("card"), this);
    auto *devicesLayout = new QVBoxLayout(devices);
    devicesLayout->setContentsMargins(24, 20, 24, 18);
    devicesLayout->setSpacing(0);

    auto *devicesTop = new QHBoxLayout;
    devicesTop->setContentsMargins(0, 0, 0, 0);
    devicesTop->setSpacing(10);
    auto *devicesHeading = new QVBoxLayout;
    devicesHeading->setContentsMargins(0, 0, 0, 0);
    devicesHeading->setSpacing(3);
    auto *devicesTitleRow = new QHBoxLayout;
    devicesTitleRow->setContentsMargins(0, 0, 0, 0);
    devicesTitleRow->setSpacing(9);
    devicesTitleRow->addWidget(makeLabel(QStringLiteral("采集设备"),
                                          QStringLiteral("cardTitle"), devices));
    m_deviceStatusPill = makePill(QStringLiteral("0 台"), QStringLiteral("neutral"), devices);
    m_deviceStatusPill->setObjectName(QStringLiteral("deviceDirectoryCountPill"));
    devicesTitleRow->addWidget(m_deviceStatusPill, 0, Qt::AlignVCenter);
    devicesTitleRow->addStretch(1);
    devicesHeading->addLayout(devicesTitleRow);
    devicesHeading->addWidget(makeLabel(
        QStringLiteral("连接时自动登记，USB 与蓝牙共用设备编号"),
        QStringLiteral("muted"), devices));
    devicesTop->addLayout(devicesHeading, 1);
    devicesLayout->addLayout(devicesTop);
    devicesLayout->addSpacing(9);

    m_deviceFieldLabel = makeLabel(QStringLiteral("设备显示名称"),
                                   QStringLiteral("directoryFieldLabel"), devices);
    m_deviceCounter = makeLabel(QStringLiteral("0 / 64"),
                                QStringLiteral("directoryCounter"), devices);
    m_deviceCounter->setObjectName(QStringLiteral("deviceNameCounter"));
    auto *deviceLabelRow = new QHBoxLayout;
    deviceLabelRow->setContentsMargins(0, 0, 0, 0);
    deviceLabelRow->setSpacing(8);
    deviceLabelRow->addWidget(m_deviceFieldLabel);
    deviceLabelRow->addStretch(1);
    deviceLabelRow->addWidget(m_deviceCounter);
    devicesLayout->addLayout(deviceLabelRow);
    devicesLayout->addSpacing(5);

    auto *deviceInputRow = new QHBoxLayout;
    deviceInputRow->setContentsMargins(0, 0, 0, 0);
    deviceInputRow->setSpacing(8);
    m_deviceInput = makeDirectoryInput(QStringLiteral("deviceDisplayNameInput"),
                                       QStringLiteral("点击下方设备的「编辑」修改名称"), devices);
    m_deviceInput->setAccessibleName(QStringLiteral("设备显示名称"));
    deviceInputRow->addWidget(m_deviceInput, 1);
    m_deviceSubmit = makeButton(QStringLiteral("保存名称"), QStringLiteral("softMint"),
                                QStringLiteral("check"), devices);
    m_deviceSubmit->setObjectName(QStringLiteral("deviceSubmitButton"));
    m_deviceSubmit->setMinimumWidth(118);
    deviceInputRow->addWidget(m_deviceSubmit);
    m_deviceCancel = makeButton(QStringLiteral("取消"), QStringLiteral("secondary"),
                                QString(), devices);
    m_deviceCancel->setObjectName(QStringLiteral("deviceCancelButton"));
    m_deviceCancel->setFixedWidth(64);
    m_deviceCancel->hide();
    deviceInputRow->addWidget(m_deviceCancel);
    devicesLayout->addLayout(deviceInputRow);
    devicesLayout->addSpacing(4);
    m_deviceMessage = makeLabel(QString(), QStringLiteral("directoryMessage"), devices);
    m_deviceMessage->setObjectName(QStringLiteral("deviceFormMessage"));
    m_deviceMessage->setMinimumHeight(20);
    m_deviceMessage->setTextFormat(Qt::PlainText);
    devicesLayout->addWidget(m_deviceMessage);
    devicesLayout->addSpacing(5);

    m_deviceScroll = makeListScroll(QStringLiteral("deviceListScroll"), devices);
    devicesLayout->addWidget(m_deviceScroll, 1);
    devicesLayout->addSpacing(10);

    auto *sourceStrip = makeCard(QStringLiteral("softMintCard"), devices);
    auto *sourceLayout = new QHBoxLayout(sourceStrip);
    sourceLayout->setContentsMargins(13, 10, 13, 10);
    sourceLayout->setSpacing(8);
    sourceLayout->addWidget(makeLabel(QStringLiteral("当前来源"), QStringLiteral("metricLabel"),
                                      sourceStrip));
    sourceLayout->addWidget(makePill(QStringLiteral("USB / 蓝牙"), QStringLiteral("blue"),
                                     sourceStrip));
    sourceLayout->addWidget(makePill(QStringLiteral("支持 ESP32 串口"), QStringLiteral("neutral"),
                                     sourceStrip));
    sourceLayout->addStretch();
    devicesLayout->addWidget(sourceStrip);

    columns->addWidget(subjects, 1);
    columns->addWidget(devices, 1);
    if (m_memberMode) {
        headerAdd->hide();
        subjects->hide();
        QWidget *profile = buildMemberProfileCard();
        columns->insertWidget(0, profile, 1);
        theme::addShadow(profile, 34, 9, 20);
    }
    contentLayout()->addLayout(columns, 1);

    theme::addShadow(subjects, 34, 9, 20);
    theme::addShadow(devices, 34, 9, 20);

    connect(headerAdd, &QPushButton::clicked, this, [this] {
        cancelSubjectEdit();
        setSubjectMessage(QString(), QString());
        m_subjectInput->setFocus(Qt::ShortcutFocusReason);
        m_subjectInput->selectAll();
    });
    connect(m_subjectInput, &QLineEdit::textChanged, this, [this] {
        updateSubjectCounter();
    });
    connect(m_subjectInput, &QLineEdit::returnPressed, this, [this] {
        submitSubject();
    });
    connect(m_subjectSubmit, &QPushButton::clicked, this, [this] {
        submitSubject();
    });
    connect(m_subjectCancel, &QPushButton::clicked, this, [this] {
        cancelSubjectEdit();
        setSubjectMessage(QString(), QString());
        m_subjectInput->setFocus(Qt::ShortcutFocusReason);
    });
    connect(m_deviceInput, &QLineEdit::textChanged, this, [this] {
        updateDeviceCounter();
    });
    connect(m_deviceInput, &QLineEdit::returnPressed, this, [this] {
        submitDevice();
    });
    connect(m_deviceSubmit, &QPushButton::clicked, this, [this] {
        submitDevice();
    });
    connect(m_deviceCancel, &QPushButton::clicked, this, [this] {
        cancelDeviceEdit();
        setDeviceMessage(QString(), QString());
        m_deviceInput->setFocus(Qt::ShortcutFocusReason);
    });

    updateSubjectCounter();
    cancelDeviceEdit();
    refreshDirectory();
}

QWidget *SubjectDevicePage::buildMemberProfileCard()
{
    auto *card = makeCard(QStringLiteral("card"), this);
    card->setObjectName(QStringLiteral("memberProfileCard"));
    auto *layout = new QVBoxLayout(card);
    layout->setContentsMargins(24, 20, 24, 18);
    layout->setSpacing(10);

    auto *heading = new QHBoxLayout;
    heading->addWidget(makeLabel(QStringLiteral("我的个人档案"), QStringLiteral("cardTitle"), card));
    heading->addWidget(makePill(QStringLiteral("普通用户"), QStringLiteral("blue"), card));
    heading->addStretch(1);
    layout->addLayout(heading);
    layout->addWidget(makeLabel(
        QStringLiteral("一个账号只对应一份受测者档案。资料保存在本机，仅用于教学观察。"),
        QStringLiteral("muted"), card));

    auto *accountCard = makeCard(QStringLiteral("softBlueCard"), card);
    auto *accountLayout = new QHBoxLayout(accountCard);
    accountLayout->setContentsMargins(14, 12, 14, 12);
    accountLayout->setSpacing(10);
    accountLayout->addWidget(new IconLabel(QStringLiteral("users"), QColor(QStringLiteral("#346FF4")),
                                           22, accountCard));
    auto *accountText = new QVBoxLayout;
    accountText->setSpacing(2);
    m_memberAccount = makeLabel(QString(), QStringLiteral("bodyDark"), accountCard);
    m_memberAccount->setObjectName(QStringLiteral("memberAccountDisplay"));
    m_memberAccount->setTextFormat(Qt::PlainText);
    m_memberAccount->setWordWrap(true);
    m_memberProfileAlias = makeLabel(QString(), QStringLiteral("directoryMeta"), accountCard);
    m_memberProfileAlias->setObjectName(QStringLiteral("memberProfileAlias"));
    m_memberProfileAlias->setTextFormat(Qt::PlainText);
    accountText->addWidget(m_memberAccount);
    accountText->addWidget(m_memberProfileAlias);
    accountLayout->addLayout(accountText, 1);
    layout->addWidget(accountCard);

    auto *form = new QGridLayout;
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(5);
    form->setColumnStretch(0, 1);
    form->setColumnStretch(1, 1);
    m_memberAge = new QSpinBox(card);
    m_memberAge->setObjectName(QStringLiteral("memberAgeSpin"));
    m_memberAge->setRange(0, 130);
    m_memberAge->setSpecialValueText(QStringLiteral("未填写"));
    m_memberAge->setProperty("workspaceField", true);
    m_memberAge->setMinimumHeight(40);
    m_memberGender = new QComboBox(card);
    m_memberGender->setObjectName(QStringLiteral("memberGenderCombo"));
    m_memberGender->addItems({QStringLiteral("未填写"), QStringLiteral("男"), QStringLiteral("女"),
                              QStringLiteral("其他")});
    m_memberGender->setProperty("workspaceField", true);
    m_memberGender->setMinimumHeight(40);
    m_memberHeight = new QDoubleSpinBox(card);
    m_memberHeight->setObjectName(QStringLiteral("memberHeightInput"));
    m_memberHeight->setRange(0.0, 250.0);
    m_memberHeight->setDecimals(1);
    m_memberHeight->setSingleStep(0.5);
    m_memberHeight->setSpecialValueText(QStringLiteral("未填写"));
    m_memberHeight->setSuffix(QStringLiteral(" cm"));
    m_memberHeight->setProperty("workspaceField", true);
    m_memberHeight->setMinimumHeight(40);
    m_memberWeight = new QDoubleSpinBox(card);
    m_memberWeight->setObjectName(QStringLiteral("memberWeightInput"));
    m_memberWeight->setRange(0.0, 300.0);
    m_memberWeight->setDecimals(1);
    m_memberWeight->setSingleStep(0.5);
    m_memberWeight->setSpecialValueText(QStringLiteral("未填写"));
    m_memberWeight->setSuffix(QStringLiteral(" kg"));
    m_memberWeight->setProperty("workspaceField", true);
    m_memberWeight->setMinimumHeight(40);

    form->addWidget(makeLabel(QStringLiteral("年龄"), QStringLiteral("directoryFieldLabel"), card), 0, 0);
    form->addWidget(makeLabel(QStringLiteral("性别"), QStringLiteral("directoryFieldLabel"), card), 0, 1);
    form->addWidget(m_memberAge, 1, 0);
    form->addWidget(m_memberGender, 1, 1);
    form->addWidget(makeLabel(QStringLiteral("身高"), QStringLiteral("directoryFieldLabel"), card), 2, 0);
    form->addWidget(makeLabel(QStringLiteral("体重"), QStringLiteral("directoryFieldLabel"), card), 2, 1);
    form->addWidget(m_memberHeight, 3, 0);
    form->addWidget(m_memberWeight, 3, 1);
    form->addWidget(makeLabel(QStringLiteral("个人备注"), QStringLiteral("directoryFieldLabel"), card), 4, 0, 1, 2);
    m_memberNote = new QLineEdit(card);
    m_memberNote->setObjectName(QStringLiteral("memberNoteInput"));
    m_memberNote->setPlaceholderText(QStringLiteral("选填，最多 240 个字符"));
    m_memberNote->setMaxLength(240);
    m_memberNote->setProperty("workspaceField", true);
    m_memberNote->setMinimumHeight(40);
    form->addWidget(m_memberNote, 5, 0, 1, 2);
    layout->addLayout(form);

    auto *bmiCard = makeCard(QStringLiteral("softMintCard"), card);
    bmiCard->setObjectName(QStringLiteral("memberBmiCard"));
    auto *bmiLayout = new QHBoxLayout(bmiCard);
    bmiLayout->setContentsMargins(16, 12, 16, 12);
    bmiLayout->setSpacing(12);
    auto *bmiText = new QVBoxLayout;
    bmiText->setSpacing(2);
    bmiText->addWidget(makeLabel(QStringLiteral("BMI 身体质量指数"), QStringLiteral("directoryFieldLabel"),
                                 bmiCard));
    m_memberBmiHint = makeLabel(
        QStringLiteral("填写身高和体重后自动计算；仅作教学参考，不作医学诊断。"),
        QStringLiteral("muted"), bmiCard);
    m_memberBmiHint->setObjectName(QStringLiteral("memberBmiHint"));
    m_memberBmiHint->setWordWrap(true);
    m_memberBmiHint->setTextFormat(Qt::PlainText);
    bmiText->addWidget(m_memberBmiHint);
    bmiLayout->addLayout(bmiText, 1);
    auto *bmiResult = new QVBoxLayout;
    bmiResult->setSpacing(2);
    m_memberBmiValue = makeLabel(QStringLiteral("—"), QStringLiteral("profileBmiValue"), bmiCard);
    m_memberBmiValue->setObjectName(QStringLiteral("memberBmiValue"));
    m_memberBmiValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    bmiResult->addWidget(m_memberBmiValue);
    m_memberBmiCategory = makePill(QStringLiteral("待计算"), QStringLiteral("neutral"), bmiCard);
    m_memberBmiCategory->setObjectName(QStringLiteral("memberBmiCategory"));
    bmiResult->addWidget(m_memberBmiCategory, 0, Qt::AlignRight);
    bmiLayout->addLayout(bmiResult);
    layout->addWidget(bmiCard);

    m_memberMessage = makeLabel(QString(), QStringLiteral("directoryMessage"), card);
    m_memberMessage->setObjectName(QStringLiteral("memberProfileMessage"));
    m_memberMessage->setMinimumHeight(22);
    m_memberMessage->setWordWrap(true);
    m_memberMessage->setTextFormat(Qt::PlainText);
    layout->addWidget(m_memberMessage);
    m_memberSave = makeButton(QStringLiteral("保存个人信息"), QStringLiteral("primary"),
                              QStringLiteral("check"), card);
    m_memberSave->setObjectName(QStringLiteral("memberProfileSaveButton"));
    m_memberSave->setMinimumHeight(42);
    layout->addWidget(m_memberSave);
    layout->addStretch(1);

    connect(m_memberHeight, &QDoubleSpinBox::valueChanged, this,
            [this](double) { updateMemberBmi(); });
    connect(m_memberWeight, &QDoubleSpinBox::valueChanged, this,
            [this](double) { updateMemberBmi(); });
    connect(m_memberSave, &QPushButton::clicked, this, [this] { saveMemberProfile(); });
    return card;
}

void SubjectDevicePage::reloadMemberProfile()
{
    if (!m_memberMode || !m_service || !m_auth) {
        return;
    }
    const auto account = m_auth->accountProfile(m_actorAccountId);
    if (!account || account->subjectId <= 0) {
        m_memberSubjectId = -1;
        if (m_memberAccount) {
            m_memberAccount->setText(QStringLiteral("未能读取当前账号"));
        }
        if (m_memberSave) {
            m_memberSave->setEnabled(false);
        }
        if (m_memberMessage) {
            m_memberMessage->setText(QStringLiteral("账号未关联个人受测者档案，请联系管理员检查数据。"));
            setLabelState(m_memberMessage, QStringLiteral("error"));
        }
        return;
    }
    const auto profile = m_service->profile(account->subjectId);
    if (!profile) {
        if (m_memberMessage) {
            m_memberMessage->setText(QStringLiteral("读取个人档案失败，请稍后重试。"));
            setLabelState(m_memberMessage, QStringLiteral("error"));
        }
        return;
    }
    m_memberSubjectId = account->subjectId;
    m_memberSave->setEnabled(true);
    m_memberAccount->setText(QStringLiteral("登录 ID：%1   ·   昵称：%2")
                                 .arg(account->loginId, account->nickname));
    m_memberProfileAlias->setText(QStringLiteral("关联受测者档案：#%1 · %2")
                                      .arg(account->subjectId).arg(account->loginId));
    m_memberAge->setValue(profile->age);
    const int genderIndex = m_memberGender->findText(profile->gender);
    m_memberGender->setCurrentIndex(genderIndex >= 0 ? genderIndex : 0);
    m_memberNote->setText(profile->note);
    {
        const QSignalBlocker heightBlocker(m_memberHeight);
        const QSignalBlocker weightBlocker(m_memberWeight);
        m_memberHeight->setValue(profile->heightCm);
        m_memberWeight->setValue(profile->weightKg);
    }
    updateMemberBmi();
}

void SubjectDevicePage::updateMemberBmi()
{
    if (!m_memberHeight || !m_memberWeight || !m_memberBmiValue || !m_memberBmiCategory) {
        return;
    }
    const double height = m_memberHeight->value();
    const double weight = m_memberWeight->value();
    if (height == 0.0 && weight == 0.0) {
        m_memberBmiValue->setText(QStringLiteral("—"));
        m_memberBmiCategory->setText(QStringLiteral("待计算"));
        m_memberBmiCategory->setProperty("tone", QStringLiteral("neutral"));
        m_memberBmiHint->setText(
            QStringLiteral("填写身高和体重后自动计算；仅作教学参考，不作医学诊断。"));
        if (m_subjectCountValue) {
            m_subjectCountValue->setText(QStringLiteral("—"));
        }
    } else if (height == 0.0 || weight == 0.0) {
        m_memberBmiValue->setText(QStringLiteral("—"));
        m_memberBmiCategory->setText(QStringLiteral("待完善"));
        m_memberBmiCategory->setProperty("tone", QStringLiteral("warm"));
        m_memberBmiHint->setText(QStringLiteral("请同时填写身高和体重，才能计算 BMI。"));
        if (m_subjectCountValue) {
            m_subjectCountValue->setText(QStringLiteral("—"));
        }
    } else if (height < 80.0 || height > 250.0 || weight < 20.0 || weight > 300.0) {
        m_memberBmiValue->setText(QStringLiteral("—"));
        m_memberBmiCategory->setText(QStringLiteral("范围有误"));
        m_memberBmiCategory->setProperty("tone", QStringLiteral("coral"));
        m_memberBmiHint->setText(QStringLiteral("身高需在 80–250 cm，体重需在 20–300 kg 之内。"));
        if (m_subjectCountValue) {
            m_subjectCountValue->setText(QStringLiteral("—"));
        }
    } else {
        const services::BmiAssessment result = services::assessAdultBmi(height, weight);
        m_memberBmiValue->setText(QString::number(result.bmi, 'f', 1));
        m_memberBmiCategory->setText(result.label);
        const QString tone = result.category == services::BmiCategory::Normal
            ? QStringLiteral("mint")
            : (result.category == services::BmiCategory::Obese
                   ? QStringLiteral("coral")
                   : (result.category == services::BmiCategory::Overweight
                          ? QStringLiteral("warm") : QStringLiteral("blue")));
        m_memberBmiCategory->setProperty("tone", tone);
        m_memberBmiHint->setText(result.rangeHint);
        if (m_subjectCountValue) {
            m_subjectCountValue->setText(QString::number(result.bmi, 'f', 1));
        }
    }
    repolish(m_memberBmiCategory);
}

void SubjectDevicePage::saveMemberProfile()
{
    if (!m_memberMode || !m_service || m_memberSubjectId <= 0) {
        return;
    }
    const double height = m_memberHeight->value();
    const double weight = m_memberWeight->value();
    if ((height > 0.0) != (weight > 0.0)) {
        m_memberMessage->setText(QStringLiteral("请同时填写身高和体重，或两者都留空。"));
        setLabelState(m_memberMessage, QStringLiteral("error"));
        return;
    }
    if (height > 0.0 && (height < 80.0 || height > 250.0)) {
        m_memberMessage->setText(QStringLiteral("身高需在 80–250 cm 之间。"));
        setLabelState(m_memberMessage, QStringLiteral("error"));
        return;
    }
    if (weight > 0.0 && (weight < 20.0 || weight > 300.0)) {
        m_memberMessage->setText(QStringLiteral("体重需在 20–300 kg 之间。"));
        setLabelState(m_memberMessage, QStringLiteral("error"));
        return;
    }
    auto current = m_service->profile(m_memberSubjectId);
    if (!current) {
        m_memberMessage->setText(QStringLiteral("读取个人档案失败，未保存。"));
        setLabelState(m_memberMessage, QStringLiteral("error"));
        return;
    }
    current->age = m_memberAge->value();
    current->gender = m_memberGender->currentIndex() > 0 ? m_memberGender->currentText() : QString();
    current->heightCm = height;
    current->weightKg = weight;
    current->note = m_memberNote->text();
    if (!m_service->saveProfile(m_memberSubjectId, *current)) {
        m_memberMessage->setText(QStringLiteral("保存失败，请检查身体数据范围或本地数据库。"));
        setLabelState(m_memberMessage, QStringLiteral("error"));
        return;
    }
    m_memberMessage->setText(
        weight > 0.0
            ? QStringLiteral("个人信息已保存，身高、体重和 BMI 已更新到本机。")
            : QStringLiteral("个人信息已保存到本机。"));
    setLabelState(m_memberMessage, QStringLiteral("success"));
    emit previewRequested(QStringLiteral("个人信息已保存。"));
    reloadMemberProfile();
}

void SubjectDevicePage::updateSubjectCounter()
{
    if (!m_subjectCounter || !m_subjectInput) {
        return;
    }
    const int length = m_subjectInput->text().trimmed().toUcs4().size();
    m_subjectCounter->setText(QStringLiteral("%1 / %2").arg(length).arg(kDirectoryAliasLimit));
    setLabelState(m_subjectCounter, length > kDirectoryAliasLimit
                     ? QStringLiteral("error") : QString());
}

void SubjectDevicePage::updateDeviceCounter()
{
    if (!m_deviceCounter || !m_deviceInput) {
        return;
    }
    const int length = m_deviceInput->text().trimmed().toUcs4().size();
    m_deviceCounter->setText(QStringLiteral("%1 / %2").arg(length).arg(kDirectoryDeviceNameLimit));
    setLabelState(m_deviceCounter, length > kDirectoryDeviceNameLimit
                     ? QStringLiteral("error") : QString());
}

void SubjectDevicePage::setSubjectMessage(const QString &text, const QString &state)
{
    if (!m_subjectMessage) {
        return;
    }
    m_subjectMessage->setText(text);
    m_subjectMessage->setToolTip(text);
    setLabelState(m_subjectMessage, state);
}

void SubjectDevicePage::setDeviceMessage(const QString &text, const QString &state)
{
    if (!m_deviceMessage) {
        return;
    }
    m_deviceMessage->setText(text);
    m_deviceMessage->setToolTip(text);
    setLabelState(m_deviceMessage, state);
}

void SubjectDevicePage::beginSubjectEdit(qint64 id, const QString &alias)
{
    m_editingSubjectId = id;
    m_subjectInput->setText(alias);
    m_subjectInput->setFocus(Qt::ShortcutFocusReason);
    m_subjectInput->selectAll();
    m_subjectFieldLabel->setText(QStringLiteral("编辑教学假名"));
    m_subjectSubmit->setText(QStringLiteral("保存修改"));
    m_subjectCancel->show();
    setSubjectMessage(QStringLiteral("正在编辑已有档案，保存后立即生效。"),
                      QStringLiteral("info"));
    updateSubjectCounter();
}

void SubjectDevicePage::beginDeviceEdit(qint64 id, const QString &displayName)
{
    m_deviceInput->setEnabled(true);
    m_deviceSubmit->setEnabled(true);
    m_editingDeviceId = id;
    m_deviceInput->setText(displayName);
    m_deviceInput->setFocus(Qt::ShortcutFocusReason);
    m_deviceInput->selectAll();
    m_deviceFieldLabel->setText(QStringLiteral("编辑设备显示名称"));
    m_deviceSubmit->setText(QStringLiteral("保存修改"));
    m_deviceCancel->show();
    setDeviceMessage(QStringLiteral("正在编辑已有设备，保存后立即生效。"),
                     QStringLiteral("info"));
    updateDeviceCounter();
}

void SubjectDevicePage::cancelSubjectEdit()
{
    m_editingSubjectId = -1;
    m_subjectFieldLabel->setText(QStringLiteral("新增教学假名"));
    m_subjectSubmit->setText(QStringLiteral("新增受测者"));
    m_subjectCancel->hide();
    m_subjectInput->clear();
    updateSubjectCounter();
}

void SubjectDevicePage::cancelDeviceEdit()
{
    m_deviceInput->setEnabled(false);
    m_deviceSubmit->setEnabled(false);
    m_editingDeviceId = -1;
    m_deviceFieldLabel->setText(QStringLiteral("设备显示名称"));
    m_deviceSubmit->setText(QStringLiteral("保存名称"));
    m_deviceCancel->hide();
    m_deviceInput->clear();
    updateDeviceCounter();
}

void SubjectDevicePage::submitSubject()
{
    if (!m_service) {
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_editingSubjectId > 0) {
        const services::DirectoryResult result = m_service->renameSubject(
            m_editingSubjectId, m_subjectInput->text(), now);
        if (!result) {
            setSubjectMessage(result.message, QStringLiteral("error"));
            return;
        }
        cancelSubjectEdit();
        setSubjectMessage(QStringLiteral("教学假名已更新并保存到本机。"),
                          QStringLiteral("success"));
        emit previewRequested(QStringLiteral("教学假名已更新并保存。"));
    } else {
        const services::DirectoryResult result = m_service->createSubject(
            m_subjectInput->text(), now);
        if (!result) {
            setSubjectMessage(result.message, QStringLiteral("error"));
            return;
        }
        m_subjectInput->clear();
        setSubjectMessage(QStringLiteral("受测者档案已新增并保存到本机。"),
                          QStringLiteral("success"));
        emit previewRequested(QStringLiteral("受测者档案已新增并保存。"));
    }
    refreshDirectory();
}

void SubjectDevicePage::submitDevice()
{
    if (!m_service) {
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_editingDeviceId > 0) {
        const services::DirectoryResult result = m_service->renameDevice(
            m_editingDeviceId, m_deviceInput->text(), now);
        if (!result) {
            setDeviceMessage(result.message, QStringLiteral("error"));
            return;
        }
        cancelDeviceEdit();
        setDeviceMessage(QStringLiteral("设备显示名称已更新并保存到本机。"),
                         QStringLiteral("success"));
        emit previewRequested(QStringLiteral("设备名称已更新并保存。"));
    }
    refreshDirectory();
}

void SubjectDevicePage::refreshDirectory()
{
    if (!m_service) {
        return;
    }
    if (m_storageValue) {
        m_storageValue->setText(QStringLiteral("正常"));
    }
    if (m_memberMode) {
        reloadMemberProfile();
    } else {
        reloadSubjectRows();
    }
    reloadDeviceRows();
}

void SubjectDevicePage::reloadSubjectRows()
{
    if (!m_service || !m_subjectScroll || !m_subjectCountValue || !m_subjectStatusPill) {
        return;
    }
    QString error;
    const QVector<storage::Subject> rows = m_service->subjects(&error);
    QWidget *host = makeDirectoryListHost(m_subjectScroll, QStringLiteral("subjectDirectoryList"));
    auto *layout = qobject_cast<QVBoxLayout *>(host->layout());
    QHash<qint64, services::AccountProfile> linkedAccounts;
    if (m_auth) {
        for (const services::AccountProfile &account : m_auth->userAccounts()) {
            if (account.subjectId > 0) {
                linkedAccounts.insert(account.subjectId, account);
            }
        }
    }
    if (!error.isEmpty()) {
        if (m_storageValue) {
            m_storageValue->setText(QStringLiteral("需检查"));
        }
        m_subjectCountValue->setText(QStringLiteral("--"));
        m_subjectStatusPill->setText(QStringLiteral("读取失败"));
        m_subjectStatusPill->setProperty("tone", QStringLiteral("coral"));
        repolish(m_subjectStatusPill);
        addLoadFailure(host, layout, error);
    } else {
        m_subjectCountValue->setText(QString::number(rows.size()));
        m_subjectStatusPill->setText(QStringLiteral("%1 位").arg(rows.size()));
        m_subjectStatusPill->setProperty("tone",
            rows.isEmpty() ? QStringLiteral("neutral") : QStringLiteral("blue"));
        repolish(m_subjectStatusPill);
        if (rows.isEmpty()) {
            layout->addWidget(makeDirectoryEmpty(
                QStringLiteral("users"), QColor(QStringLiteral("#4B7DF2")),
                QColor(QStringLiteral("#E7F0FF")), QStringLiteral("还没有受测者档案"),
                QStringLiteral("在上方输入教学假名，保存后即可在本机长期使用。"),
                host));
        } else {
            for (const storage::Subject &subject : rows) {
                const auto ownerIt = linkedAccounts.constFind(subject.id);
                const bool linked = ownerIt != linkedAccounts.constEnd();
                const QString shownName = linked ? ownerIt->nickname : subject.alias;
                auto *row = new QFrame(host);
                row->setObjectName(QStringLiteral("directoryRow"));
                row->setAttribute(Qt::WA_StyledBackground, true);
                row->setProperty("inactive", !subject.isActive);
                auto *rowLayout = new QHBoxLayout(row);
                rowLayout->setContentsMargins(10, 9, 10, 9);
                rowLayout->setSpacing(8);
                rowLayout->addWidget(makeIconTile(
                    QStringLiteral("users"),
                    subject.isActive ? QStringLiteral("#346FF4") : QStringLiteral("#7C8BA2"),
                    subject.isActive ? QStringLiteral("#EAF2FF") : QStringLiteral("#EEF2F7"),
                    32, 10, row), 0, Qt::AlignVCenter);
                auto *text = new QVBoxLayout;
                text->setContentsMargins(0, 0, 0, 0);
                text->setSpacing(1);
                QLabel *name = elidedNameLabel(
                    shownName, QStringLiteral("subjectAlias_%1").arg(subject.id), row);
                name->setToolTip(linked
                    ? QStringLiteral("%1\n普通用户：%2\n登录 ID：%3\n关联档案：#%4\n创建：%5\n更新：%6")
                          .arg(shownName, ownerIt->nickname, ownerIt->loginId).arg(subject.id)
                          .arg(tooltipTimestamp(subject.createdAtUtcMs),
                               tooltipTimestamp(subject.updatedAtUtcMs))
                    : QStringLiteral("%1\n创建：%2\n更新：%3")
                          .arg(subject.alias, tooltipTimestamp(subject.createdAtUtcMs),
                               tooltipTimestamp(subject.updatedAtUtcMs)));
                text->addWidget(name);
                QString metaText;
                if (linked) {
                    metaText = QStringLiteral("普通用户 · %1 · 档案 #%2")
                                   .arg(ownerIt->loginId).arg(subject.id);
                } else if (subject.accountOwned) {
                    metaText = QStringLiteral("账号已删除 · 档案 #%1 已停用保留").arg(subject.id);
                } else {
                    metaText = QStringLiteral("受测者 #%1 · %2").arg(subject.id).arg(
                        displayZoneTimestamp(subject.updatedAtUtcMs));
                }
                auto *meta = makeLabel(metaText, QStringLiteral("directoryMeta"), row);
                meta->setObjectName(QStringLiteral("subjectMeta_%1").arg(subject.id));
                text->addWidget(meta);
                rowLayout->addLayout(text, 1);
                if (linked) {
                    rowLayout->addWidget(makePill(QStringLiteral("普通用户"), QStringLiteral("blue"), row),
                                         0, Qt::AlignVCenter);
                } else if (subject.accountOwned) {
                    rowLayout->addWidget(makePill(QStringLiteral("账号已删除"), QStringLiteral("neutral"), row),
                                         0, Qt::AlignVCenter);
                } else {
                    rowLayout->addWidget(makePill(
                        subject.isActive ? QStringLiteral("使用中") : QStringLiteral("已停用"),
                        subject.isActive ? QStringLiteral("mint") : QStringLiteral("neutral"), row),
                        0, Qt::AlignVCenter);
                }
                auto *profile=makeCompactButton("档案","softBlue","subjectProfile_"+QString::number(subject.id),row);
                rowLayout->addWidget(profile,0,Qt::AlignVCenter);
                connect(profile,&QPushButton::clicked,this,[this,subject]{
                    auto value=m_service->profile(subject.id);
                    if(!value){setSubjectMessage("读取档案失败","error");return;}
                    QDialog dialog(this);
                    dialog.setStyleSheet("QDialog{background:#F6FAFF;}");
                    dialog.setWindowTitle("受测者档案 · "+subject.alias);
                    dialog.setMinimumWidth(420);
                    auto *form=new QFormLayout(&dialog);
                    form->setContentsMargins(24,24,24,24);
                    form->setSpacing(14);
                    auto *age=new QSpinBox(&dialog);
                    age->setRange(0,130);age->setSpecialValueText("未填写");age->setValue(value->age);
                    auto *gender=new QComboBox(&dialog);
                    gender->addItems({"未填写","男","女","其他"});
                    if(!value->gender.isEmpty())gender->setCurrentText(value->gender);
                    auto *note=new QLineEdit(value->note,&dialog);
                    note->setMaxLength(240);
                    for(auto *w:{static_cast<QWidget*>(age),static_cast<QWidget*>(gender),static_cast<QWidget*>(note)}){
                        w->setProperty("workspaceField",true);w->setMinimumHeight(36);
                    }
                    form->addRow("年龄",age);form->addRow("性别",gender);form->addRow("备注",note);
                    form->addRow("累计测量",makeLabel(QString("%1 次").arg(value->measurements),"bodyDark",&dialog));
                    form->addRow("最近测量",makeLabel(value->lastTime?displayZoneTimestamp(value->lastTime):"暂无记录","muted",&dialog));
                    auto *history=makeButton("历史记录","secondary",{},&dialog);
                    history->setEnabled(value->measurements>0 && bool(openHistory));
                    auto *save=makeButton("保存资料","primary",{},&dialog);
                    form->addRow(history,save);
                    connect(history,&QPushButton::clicked,&dialog,[&]{dialog.done(2);});
                    connect(save,&QPushButton::clicked,&dialog,&QDialog::accept);
                    const int result=dialog.exec();
                    if(result==2){openHistory(subject.id);return;}
                    if(result!=QDialog::Accepted)return;
                    value->age=age->value();value->gender=gender->currentIndex()?gender->currentText():QString();
                    value->note=note->text();
                    if(m_service->saveProfile(subject.id,*value))setSubjectMessage("档案已保存","success");
                    else setSubjectMessage("保存档案失败","error");
                });
                if (linked) {
                    auto *removeAccount = makeCompactButton(
                        QStringLiteral("删除账号"), QStringLiteral("warm"),
                        QStringLiteral("userAccountDelete_%1").arg(ownerIt->accountId), row);
                    removeAccount->setFixedWidth(84);
                    rowLayout->addWidget(removeAccount, 0, Qt::AlignVCenter);
                    const qint64 accountId = ownerIt->accountId;
                    const QString nickname = ownerIt->nickname;
                    const QString loginId = ownerIt->loginId;
                    connect(removeAccount, &QPushButton::clicked, this,
                            [this, accountId, nickname, loginId] {
                        const auto answer = QMessageBox::question(
                            this, QStringLiteral("删除普通用户账号"),
                            QStringLiteral("确定删除普通用户“%1”（登录 ID：%2）吗？\n\n"
                                           "删除后该账号不能再登录；其个人受测者档案会停用并保留历史记录。")
                                .arg(nickname, loginId),
                            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
                        if (answer != QMessageBox::Yes) {
                            return;
                        }
                        const services::AuthResult result =
                            m_auth->deleteUserAccount(m_actorAccountId, accountId);
                        if (!result.succeeded()) {
                            QString message = QStringLiteral("删除账号失败，请稍后重试。");
                            if (result.status == services::AuthStatus::AccountNotFound) {
                                message = QStringLiteral("该账号已不存在，列表已刷新。");
                            } else if (result.status == services::AuthStatus::AdministratorProtected) {
                                message = QStringLiteral("为保护系统，不能删除管理员账号。");
                            }
                            setSubjectMessage(message, QStringLiteral("error"));
                            emit previewRequested(message);
                            refreshDirectory();
                            return;
                        }
                        const QString message = QStringLiteral("已删除普通用户账号；个人档案已停用并保留。");
                        setSubjectMessage(message, QStringLiteral("success"));
                        emit previewRequested(message);
                        refreshDirectory();
                    });
                } else if (!subject.accountOwned) {
                    auto *edit = makeCompactButton(
                        QStringLiteral("编辑"), QStringLiteral("softBlue"),
                        QStringLiteral("subjectEditButton_%1").arg(subject.id), row);
                    auto *toggle = makeCompactButton(
                        subject.isActive ? QStringLiteral("停用") : QStringLiteral("启用"),
                        subject.isActive ? QStringLiteral("warm") : QStringLiteral("softMint"),
                        QStringLiteral("subjectToggleButton_%1").arg(subject.id), row);
                    rowLayout->addWidget(edit, 0, Qt::AlignVCenter);
                    rowLayout->addWidget(toggle, 0, Qt::AlignVCenter);
                    const qint64 subjectId = subject.id;
                    const QString alias = subject.alias;
                    const bool isActive = subject.isActive;
                    connect(edit, &QPushButton::clicked, this, [this, subjectId, alias] {
                        beginSubjectEdit(subjectId, alias);
                    });
                    connect(toggle, &QPushButton::clicked, this, [this, subjectId, isActive] {
                        const services::DirectoryResult result = m_service->setSubjectActive(
                            subjectId, !isActive, QDateTime::currentMSecsSinceEpoch());
                        if (!result) {
                            setSubjectMessage(result.message, QStringLiteral("error"));
                            emit previewRequested(result.message);
                            return;
                        }
                        const QString message = isActive
                            ? QStringLiteral("受测者已停用，历史资料仍保留在本机。")
                            : QStringLiteral("受测者已重新启用并保存到本机。");
                        setSubjectMessage(message, QStringLiteral("success"));
                        refreshDirectory();
                        emit previewRequested(message);
                    });
                }
                layout->addWidget(row);
            }
            layout->addStretch(1);
        }
    }
}

void SubjectDevicePage::reloadDeviceRows()
{
    if (!m_service || !m_deviceScroll || !m_deviceCountValue || !m_deviceStatusPill) {
        return;
    }
    QString error;
    auto rows = m_service->devices(&error);
    rows.removeIf([](const storage::Device &item){return item.origin!="REAL";});
    QWidget *host = makeDirectoryListHost(m_deviceScroll, QStringLiteral("deviceDirectoryList"));
    auto *layout = qobject_cast<QVBoxLayout *>(host->layout());
    if (!error.isEmpty()) {
        if (m_storageValue) {
            m_storageValue->setText(QStringLiteral("需检查"));
        }
        m_deviceCountValue->setText(QStringLiteral("--"));
        m_deviceStatusPill->setText(QStringLiteral("读取失败"));
        m_deviceStatusPill->setProperty("tone", QStringLiteral("coral"));
        repolish(m_deviceStatusPill);
        addLoadFailure(host, layout, error);
    } else {
        m_deviceCountValue->setText(QString::number(rows.size()));
        m_deviceStatusPill->setText(QStringLiteral("%1 台").arg(rows.size()));
        m_deviceStatusPill->setProperty("tone",
            rows.isEmpty() ? QStringLiteral("neutral") : QStringLiteral("cyan"));
        repolish(m_deviceStatusPill);
        if (rows.isEmpty()) {
            layout->addWidget(makeDirectoryEmpty(
                QStringLiteral("watch"), QColor(QStringLiteral("#13A1B3")),
                QColor(QStringLiteral("#DDF7FA")), QStringLiteral("等待登记 ESP32"),
                QStringLiteral("前往连接与校准，选择串口并连接设备。"),
                host));
        } else {
            for (const storage::Device &device : rows) {
                auto *info=makeLabel(m_service->lastConnection(device.id),"muted",host);
                info->setWordWrap(true);
                layout->addWidget(info);
                auto *row = new QFrame(host);
                row->setObjectName(QStringLiteral("directoryRow"));
                row->setAttribute(Qt::WA_StyledBackground, true);
                row->setProperty("inactive", !device.isActive);
                auto *rowLayout = new QHBoxLayout(row);
                rowLayout->setContentsMargins(10, 9, 10, 9);
                rowLayout->setSpacing(8);
                rowLayout->addWidget(makeIconTile(
                    QStringLiteral("watch"),
                    device.isActive ? QStringLiteral("#169FB2") : QStringLiteral("#7C8BA2"),
                    device.isActive ? QStringLiteral("#E2F8FB") : QStringLiteral("#EEF2F7"),
                    32, 10, row), 0, Qt::AlignVCenter);
                auto *text = new QVBoxLayout;
                text->setContentsMargins(0, 0, 0, 0);
                text->setSpacing(1);
                QLabel *name = elidedNameLabel(
                    device.displayName, QStringLiteral("deviceName_%1").arg(device.id), row);
                name->setToolTip(QStringLiteral("%1\n编号：%2\n来源：%5\n创建：%3\n更新：%4")
                    .arg(device.displayName, device.deviceCode,
                         tooltipTimestamp(device.createdAtUtcMs),
                         tooltipTimestamp(device.updatedAtUtcMs), device.origin));
                text->addWidget(name);
                auto *meta = makeLabel(
                    QStringLiteral("%1 · %2").arg("ESP32",device.deviceCode),
                    QStringLiteral("directoryMeta"), row);
                meta->setObjectName(QStringLiteral("deviceCode_%1").arg(device.id));
                meta->setMaximumWidth(kDirectoryNameWidth);
                text->addWidget(meta);
                rowLayout->addLayout(text, 1);
                rowLayout->addWidget(makePill(
                    device.isActive ? QStringLiteral("使用中") : QStringLiteral("已停用"),
                    device.isActive ? QStringLiteral("cyan") : QStringLiteral("neutral"), row),
                    0, Qt::AlignVCenter);
                auto *edit = makeCompactButton(
                    QStringLiteral("编辑"), QStringLiteral("softBlue"),
                    QStringLiteral("deviceEditButton_%1").arg(device.id), row);
                auto *toggle = makeCompactButton(
                    device.isActive ? QStringLiteral("停用") : QStringLiteral("启用"),
                    device.isActive ? QStringLiteral("warm") : QStringLiteral("softMint"),
                    QStringLiteral("deviceToggleButton_%1").arg(device.id), row);
                rowLayout->addWidget(edit, 0, Qt::AlignVCenter);
                rowLayout->addWidget(toggle, 0, Qt::AlignVCenter);
                layout->addWidget(row);

                const qint64 deviceId = device.id;
                const QString displayName = device.displayName;
                const bool isActive = device.isActive;
                connect(edit, &QPushButton::clicked, this, [this, deviceId, displayName] {
                    beginDeviceEdit(deviceId, displayName);
                });
                connect(toggle, &QPushButton::clicked, this, [this, deviceId, isActive] {
                    const services::DirectoryResult result = m_service->setDeviceActive(
                        deviceId, !isActive, QDateTime::currentMSecsSinceEpoch());
                    if (!result) {
                        setDeviceMessage(result.message, QStringLiteral("error"));
                        emit previewRequested(result.message);
                        return;
                    }
                    const QString message = isActive
                        ? QStringLiteral("设备已停用，登记记录仍保留在本机。")
                        : QStringLiteral("设备已重新启用并保存到本机。");
                    setDeviceMessage(message, QStringLiteral("success"));
                    refreshDirectory();
                    emit previewRequested(message);
                });
            }
            layout->addStretch(1);
        }
    }
}

} // namespace pulselab::ui
