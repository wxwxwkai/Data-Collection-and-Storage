#include "ui/pages/subject_device_page.h"

#include "services/subject_device_service.h"
#include "ui/theme.h"
#include "ui/widgets/icon_label.h"
#include "ui/widgets/page_header.h"
#include "ui/widgets/ui_kit.h"
#include "ui/widgets/visual_widgets.h"

#include <QDateTime>
#include <QDialog>
#include <QComboBox>
#include <QSpinBox>
#include <QFormLayout>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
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

SubjectDevicePage::SubjectDevicePage(services::SubjectDeviceService &service, QWidget *parent)
    : PreviewPage(QStringLiteral("page_subject_device"), parent)
    , m_service(&service)
{
    auto *header = new PageHeader(
        QStringLiteral("受测者与设备管理"),
        QStringLiteral("管理教学假名与本地设备，所有有效变更即时保存到本机数据库"),
        this, QStringLiteral("本机档案"));
    auto *headerAdd = makeButton(QStringLiteral("新增受测者"), QStringLiteral("primary"),
                                 QStringLiteral("user-plus"), this);
    headerAdd->setObjectName(QStringLiteral("headerAddSubjectButton"));
    header->addAction(headerAdd);
    contentLayout()->addWidget(header);

    auto *stats = new QHBoxLayout;
    stats->setContentsMargins(0, 0, 0, 0);
    stats->setSpacing(16);
    auto *subjectStat = makeSummaryCard(
        QStringLiteral("users"), QStringLiteral("#346FF4"), QStringLiteral("#EAF2FF"),
        QStringLiteral("受测者档案"), QStringLiteral("0"), QStringLiteral("人"), this);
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
    reloadSubjectRows();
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
                    subject.alias, QStringLiteral("subjectAlias_%1").arg(subject.id), row);
                name->setToolTip(QStringLiteral("%1\n创建：%2\n更新：%3")
                    .arg(subject.alias, tooltipTimestamp(subject.createdAtUtcMs),
                         tooltipTimestamp(subject.updatedAtUtcMs)));
                text->addWidget(name);
                auto *meta = makeLabel(
                    QStringLiteral("受测者 #%1 · %2").arg(subject.id).arg(
                        displayZoneTimestamp(subject.updatedAtUtcMs)),
                    QStringLiteral("directoryMeta"), row);
                meta->setObjectName(QStringLiteral("subjectMeta_%1").arg(subject.id));
                text->addWidget(meta);
                rowLayout->addLayout(text, 1);
                rowLayout->addWidget(makePill(
                    subject.isActive ? QStringLiteral("使用中") : QStringLiteral("已停用"),
                    subject.isActive ? QStringLiteral("mint") : QStringLiteral("neutral"), row),
                    0, Qt::AlignVCenter);
                auto *edit = makeCompactButton(
                    QStringLiteral("编辑"), QStringLiteral("softBlue"),
                    QStringLiteral("subjectEditButton_%1").arg(subject.id), row);
                auto *toggle = makeCompactButton(
                    subject.isActive ? QStringLiteral("停用") : QStringLiteral("启用"),
                    subject.isActive ? QStringLiteral("warm") : QStringLiteral("softMint"),
                    QStringLiteral("subjectToggleButton_%1").arg(subject.id), row);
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
                rowLayout->addWidget(edit, 0, Qt::AlignVCenter);
                rowLayout->addWidget(toggle, 0, Qt::AlignVCenter);
                layout->addWidget(row);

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
