#include "ui/account_settings_dialog.h"

#include <QFrame>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QTabBar>
#include <QVBoxLayout>

namespace pulselab::ui {

namespace {

QLabel *makeText(const QString &text, const char *role, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setProperty("role", QString::fromLatin1(role));
    label->setTextFormat(Qt::PlainText);
    return label;
}

QLabel *makeFieldLabel(const QString &text, QWidget *parent)
{
    return makeText(text, "settingsFieldLabel", parent);
}

QLineEdit *makeInput(const QString &objectName, const QString &placeholder,
                     bool password, QWidget *parent)
{
    auto *edit = new QLineEdit(parent);
    edit->setObjectName(objectName);
    edit->setPlaceholderText(placeholder);
    edit->setFixedHeight(46);
    edit->setMaxLength(services::kMaximumPasswordLength);
    if (password) {
        edit->setEchoMode(QLineEdit::Password);
    }
    return edit;
}

QPushButton *makeActionButton(const QString &objectName, const QString &text,
                              QWidget *parent)
{
    auto *button = new QPushButton(text, parent);
    button->setObjectName(objectName);
    button->setProperty("settingsAction", QStringLiteral("primary"));
    button->setFixedSize(144, 44);
    button->setCursor(Qt::PointingHandCursor);
    return button;
}

} // namespace

AccountSettingsDialog::AccountSettingsDialog(services::AuthService &auth,
                                             const services::AccountProfile &profile,
                                             QWidget *parent)
    : QDialog(parent)
    , m_auth(auth)
    , m_profile(profile)
{
    setObjectName(QStringLiteral("accountSettingsDialog"));
    setWindowTitle(QStringLiteral("账户设置 · 脉迹 PulseLab"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setWindowModality(Qt::WindowModal);
    setFixedSize(900, 700);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 18, 18, 18);
    root->setSpacing(0);

    auto *shell = new QFrame(this);
    shell->setObjectName(QStringLiteral("settingsShell"));
    auto *shellLayout = new QHBoxLayout(shell);
    shellLayout->setContentsMargins(0, 0, 0, 0);
    shellLayout->setSpacing(0);
    root->addWidget(shell);

    // Left identity pane.
    auto *profilePane = new QFrame(shell);
    profilePane->setObjectName(QStringLiteral("settingsProfilePane"));
    profilePane->setFixedWidth(244);
    auto *profileLayout = new QVBoxLayout(profilePane);
    profileLayout->setContentsMargins(22, 30, 22, 24);
    profileLayout->setSpacing(0);
    auto *eyebrow = makeText(QStringLiteral("账户中心  /  LOCAL ACCOUNT"),
                             "settingsEyebrow", profilePane);
    eyebrow->setAlignment(Qt::AlignCenter);
    profileLayout->addWidget(eyebrow);
    profileLayout->addSpacing(24);

    m_avatar = new QLabel(profilePane);
    m_avatar->setObjectName(QStringLiteral("settingsAvatar"));
    m_avatar->setFixedSize(82, 82);
    m_avatar->setAlignment(Qt::AlignCenter);
    m_avatar->setTextFormat(Qt::PlainText);
    profileLayout->addWidget(m_avatar, 0, Qt::AlignHCenter);
    profileLayout->addSpacing(12);

    m_profileName = makeText(QString(), "settingsProfileName", profilePane);
    m_profileName->setObjectName(QStringLiteral("settingsProfileName"));
    m_profileName->setAlignment(Qt::AlignHCenter);
    m_profileName->setMaximumWidth(198);
    profileLayout->addWidget(m_profileName, 0, Qt::AlignHCenter);
    profileLayout->addSpacing(8);

    m_profileRole = makeText(QString(), "settingsRoleBadge", profilePane);
    m_profileRole->setObjectName(QStringLiteral("settingsRoleBadge"));
    m_profileRole->setAlignment(Qt::AlignCenter);
    m_profileRole->setFixedHeight(28);
    m_profileRole->setMinimumWidth(82);
    profileLayout->addWidget(m_profileRole, 0, Qt::AlignHCenter);
    profileLayout->addSpacing(14);

    m_profileId = makeText(QString(), "settingsProfileMeta", profilePane);
    m_profileId->setObjectName(QStringLiteral("settingsProfileId"));
    m_profileId->setAlignment(Qt::AlignHCenter);
    m_profileId->setTextFormat(Qt::PlainText);
    m_profileId->setMaximumWidth(196);
    profileLayout->addWidget(m_profileId, 0, Qt::AlignHCenter);
    profileLayout->addSpacing(7);

    m_profilePhone = makeText(QString(), "settingsProfileMeta", profilePane);
    m_profilePhone->setObjectName(QStringLiteral("settingsProfilePhone"));
    m_profilePhone->setAlignment(Qt::AlignHCenter);
    profileLayout->addWidget(m_profilePhone, 0, Qt::AlignHCenter);
    profileLayout->addStretch(1);

    auto *securityHint = makeText(
        QStringLiteral("资料保存在本机。\n保存后立即生效。"),
        "settingsSecurityHint", profilePane);
    securityHint->setAlignment(Qt::AlignCenter);
    profileLayout->addWidget(securityHint);
    profileLayout->addSpacing(14);

    m_logoutButton = new QPushButton(QStringLiteral("退出登录"), profilePane);
    m_logoutButton->setObjectName(QStringLiteral("settingsLogoutButton"));
    m_logoutButton->setFixedHeight(44);
    m_logoutButton->setCursor(Qt::PointingHandCursor);
    m_logoutButton->setAccessibleDescription(QStringLiteral("退出当前账号并返回登录界面"));
    profileLayout->addWidget(m_logoutButton);
    shellLayout->addWidget(profilePane);

    // Right settings area.
    auto *content = new QWidget(shell);
    content->setObjectName(QStringLiteral("settingsContent"));
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(36, 30, 36, 28);
    contentLayout->setSpacing(0);

    auto *titleRow = new QHBoxLayout;
    titleRow->setContentsMargins(0, 0, 0, 0);
    titleRow->setSpacing(8);
    titleRow->addWidget(makeText(QStringLiteral("账户设置"), "settingsTitle", content));
    titleRow->addStretch(1);
    auto *closeButton = new QPushButton(QStringLiteral("×"), content);
    closeButton->setObjectName(QStringLiteral("settingsCloseButton"));
    closeButton->setFixedSize(34, 34);
    closeButton->setCursor(Qt::PointingHandCursor);
    closeButton->setAccessibleName(QStringLiteral("关闭账户设置"));
    titleRow->addWidget(closeButton, 0, Qt::AlignVCenter);
    contentLayout->addLayout(titleRow);
    contentLayout->addSpacing(3);
    contentLayout->addWidget(makeText(
        QStringLiteral("管理你的昵称、登录密码和本机手机号绑定。"), "settingsSubtitle", content));
    contentLayout->addSpacing(20);

    m_tabs = new QTabBar(content);
    m_tabs->setObjectName(QStringLiteral("settingsTabs"));
    m_tabs->setDrawBase(false);
    m_tabs->setExpanding(false);
    m_tabs->setUsesScrollButtons(false);
    m_tabs->setFocusPolicy(Qt::StrongFocus);
    m_tabs->addTab(QStringLiteral("昵称"));
    m_tabs->addTab(QStringLiteral("登录密码"));
    m_tabs->addTab(QStringLiteral("手机号"));
    contentLayout->addWidget(m_tabs, 0, Qt::AlignLeft);
    contentLayout->addSpacing(10);

    m_pages = new QStackedWidget(content);
    m_pages->setObjectName(QStringLiteral("settingsPages"));
    m_pages->addWidget(createNicknamePage());
    m_pages->addWidget(createPasswordPage());
    m_pages->addWidget(createPhonePage());
    contentLayout->addWidget(m_pages, 1);
    shellLayout->addWidget(content, 1);

    connect(m_tabs, &QTabBar::currentChanged, m_pages, &QStackedWidget::setCurrentIndex);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_logoutButton, &QPushButton::clicked, this, &AccountSettingsDialog::logoutRequested);

    refreshProfile();
}

QWidget *AccountSettingsDialog::createNicknamePage()
{
    auto *page = new QWidget;
    page->setObjectName(QStringLiteral("settingsNicknamePage"));
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 14, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(makeText(
        QStringLiteral("昵称显示在工作台左下角。\n修改后，登录 ID 和角色保持原样。"),
        "settingsHint", page));
    layout->addSpacing(24);

    auto *fieldHeader = new QHBoxLayout;
    fieldHeader->setContentsMargins(0, 0, 0, 0);
    fieldHeader->addWidget(makeFieldLabel(QStringLiteral("显示昵称"), page));
    fieldHeader->addStretch(1);
    fieldHeader->addWidget(makeText(QStringLiteral("1–24 个字符"), "settingsCounter", page));
    layout->addLayout(fieldHeader);
    layout->addSpacing(8);

    m_nicknameEdit = makeInput(QStringLiteral("settingsNicknameEdit"),
                               QStringLiteral("请输入新的昵称"), false, page);
    m_nicknameEdit->setMaxLength(64);
    layout->addWidget(m_nicknameEdit);
    layout->addSpacing(8);
    layout->addWidget(makeText(QStringLiteral("支持中文、字母、数字和常用符号，首尾空格会自动忽略。"),
                               "settingsFieldTip", page));
    layout->addSpacing(12);

    m_nicknameMessage = makeText(QString(), "settingsMessage", page);
    m_nicknameMessage->setObjectName(QStringLiteral("settingsNicknameMessage"));
    m_nicknameMessage->setMinimumHeight(22);
    layout->addWidget(m_nicknameMessage);
    layout->addSpacing(10);

    m_saveNicknameButton = makeActionButton(QStringLiteral("settingsSaveNicknameButton"),
                                            QStringLiteral("保存昵称"), page);
    layout->addWidget(m_saveNicknameButton, 0, Qt::AlignLeft);
    layout->addStretch(1);

    connect(m_saveNicknameButton, &QPushButton::clicked, this, &AccountSettingsDialog::saveNickname);
    connect(m_nicknameEdit, &QLineEdit::returnPressed, this, &AccountSettingsDialog::saveNickname);
    return page;
}

QWidget *AccountSettingsDialog::createPasswordPage()
{
    auto *page = new QWidget;
    page->setObjectName(QStringLiteral("settingsPasswordPage"));
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 10, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(makeText(
        QStringLiteral("修改后，下次登录请使用新密码。为保障账号安全，\n需要先验证当前密码。"),
        "settingsHint", page));
    layout->addSpacing(14);

    layout->addWidget(makeFieldLabel(QStringLiteral("当前密码"), page));
    layout->addSpacing(5);
    m_currentPasswordEdit = makeInput(QStringLiteral("settingsCurrentPasswordEdit"),
                                      QStringLiteral("请输入当前密码"), true, page);
    layout->addWidget(m_currentPasswordEdit);
    layout->addSpacing(10);

    layout->addWidget(makeFieldLabel(QStringLiteral("新密码"), page));
    layout->addSpacing(5);
    m_newPasswordEdit = makeInput(QStringLiteral("settingsNewPasswordEdit"),
                                  QStringLiteral("%1–%2 位，请勿使用旧密码").arg(services::kMinimumPasswordLength).arg(services::kMaximumPasswordLength), true, page);
    layout->addWidget(m_newPasswordEdit);
    layout->addSpacing(10);

    layout->addWidget(makeFieldLabel(QStringLiteral("确认新密码"), page));
    layout->addSpacing(5);
    m_confirmPasswordEdit = makeInput(QStringLiteral("settingsConfirmPasswordEdit"),
                                      QStringLiteral("请再次输入新密码"), true, page);
    layout->addWidget(m_confirmPasswordEdit);
    layout->addSpacing(8);

    m_passwordMessage = makeText(QString(), "settingsMessage", page);
    m_passwordMessage->setObjectName(QStringLiteral("settingsPasswordMessage"));
    m_passwordMessage->setMinimumHeight(22);
    layout->addWidget(m_passwordMessage);
    layout->addSpacing(8);

    m_savePasswordButton = makeActionButton(QStringLiteral("settingsSavePasswordButton"),
                                            QStringLiteral("更新密码"), page);
    layout->addWidget(m_savePasswordButton, 0, Qt::AlignLeft);
    layout->addStretch(1);

    connect(m_savePasswordButton, &QPushButton::clicked, this, &AccountSettingsDialog::savePassword);
    connect(m_currentPasswordEdit, &QLineEdit::returnPressed, this, &AccountSettingsDialog::savePassword);
    connect(m_newPasswordEdit, &QLineEdit::returnPressed, this, &AccountSettingsDialog::savePassword);
    connect(m_confirmPasswordEdit, &QLineEdit::returnPressed, this, &AccountSettingsDialog::savePassword);
    return page;
}

QWidget *AccountSettingsDialog::createPhonePage()
{
    auto *page = new QWidget;
    page->setObjectName(QStringLiteral("settingsPhonePage"));
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 14, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(makeText(
        QStringLiteral("手机号作为本机联系信息保存。\n登录时请使用账号 ID 和密码。"),
        "settingsHint", page));
    layout->addSpacing(22);

    auto *statusCard = new QFrame(page);
    statusCard->setObjectName(QStringLiteral("settingsPhoneStatusCard"));
    auto *statusLayout = new QHBoxLayout(statusCard);
    statusLayout->setContentsMargins(16, 11, 16, 11);
    statusLayout->setSpacing(10);
    auto *statusCaption = makeText(QStringLiteral("当前绑定"), "settingsPhoneCaption", statusCard);
    statusLayout->addWidget(statusCaption);
    statusLayout->addStretch(1);
    m_phoneStatus = makeText(QString(), "settingsPhoneStatus", statusCard);
    m_phoneStatus->setObjectName(QStringLiteral("settingsPhoneStatus"));
    statusLayout->addWidget(m_phoneStatus);
    layout->addWidget(statusCard);
    layout->addSpacing(9);

    m_phoneHint = makeText(QStringLiteral("手机号保存在本机账号资料中。"),
                           "settingsFieldTip", page);
    layout->addWidget(m_phoneHint);
    layout->addSpacing(20);
    layout->addWidget(makeFieldLabel(QStringLiteral("手机号"), page));
    layout->addSpacing(8);

    m_phoneEdit = makeInput(QStringLiteral("settingsPhoneEdit"),
                            QStringLiteral("请输入 11 位手机号"), false, page);
    m_phoneEdit->setMaxLength(11);
    m_phoneEdit->setInputMethodHints(Qt::ImhDigitsOnly);
    layout->addWidget(m_phoneEdit);
    layout->addSpacing(12);

    m_phoneMessage = makeText(QString(), "settingsMessage", page);
    m_phoneMessage->setObjectName(QStringLiteral("settingsPhoneMessage"));
    m_phoneMessage->setMinimumHeight(22);
    layout->addWidget(m_phoneMessage);
    layout->addSpacing(9);

    m_bindPhoneButton = makeActionButton(QStringLiteral("settingsBindPhoneButton"),
                                         QStringLiteral("绑定手机号"), page);
    layout->addWidget(m_bindPhoneButton, 0, Qt::AlignLeft);
    layout->addStretch(1);

    connect(m_bindPhoneButton, &QPushButton::clicked, this, &AccountSettingsDialog::savePhoneNumber);
    connect(m_phoneEdit, &QLineEdit::returnPressed, this, &AccountSettingsDialog::savePhoneNumber);
    return page;
}

void AccountSettingsDialog::saveNickname()
{
    const services::ProfileResult result = m_auth.changeNickname(
        m_profile.accountId, m_nicknameEdit->text());
    if (!result.succeeded()) {
        QString text = QStringLiteral("保存失败，请稍后重试。");
        switch (result.status) {
        case services::ProfileStatus::InvalidNickname:
            text = QStringLiteral("昵称需为 1–24 个字符，不能包含控制字符。");
            break;
        case services::ProfileStatus::AccountUnavailable:
            text = QStringLiteral("当前账号不可用，请重新登录。");
            break;
        default:
            break;
        }
        setMessage(m_nicknameMessage, text, true);
        return;
    }
    m_profile = result.profile;
    refreshProfile();
    m_nicknameEdit->setText(m_profile.nickname);
    setMessage(m_nicknameMessage, QStringLiteral("昵称已更新。"), false);
    emit profileChanged();
}

void AccountSettingsDialog::savePassword()
{
    const services::ProfileResult result = m_auth.changePassword(
        m_profile.accountId, m_currentPasswordEdit->text(),
        m_newPasswordEdit->text(), m_confirmPasswordEdit->text());
    if (!result.succeeded()) {
        QString text = QStringLiteral("保存失败，请稍后重试。");
        switch (result.status) {
        case services::ProfileStatus::CurrentPasswordIncorrect:
            text = QStringLiteral("当前密码不正确。");
            break;
        case services::ProfileStatus::InvalidNewPassword:
            text = QStringLiteral("新密码长度需为 %1–%2 位。").arg(services::kMinimumPasswordLength).arg(services::kMaximumPasswordLength);
            break;
        case services::ProfileStatus::PasswordMismatch:
            text = QStringLiteral("两次输入的新密码不一致。");
            break;
        case services::ProfileStatus::PasswordUnchanged:
            text = QStringLiteral("新密码不能与当前密码相同。");
            break;
        case services::ProfileStatus::AccountUnavailable:
            text = QStringLiteral("当前账号不可用，请重新登录。");
            break;
        default:
            break;
        }
        setMessage(m_passwordMessage, text, true);
        return;
    }
    m_profile = result.profile;
    m_currentPasswordEdit->clear();
    m_newPasswordEdit->clear();
    m_confirmPasswordEdit->clear();
    setMessage(m_passwordMessage, QStringLiteral("密码已更新，下次登录请使用新密码。"), false);
    emit profileChanged();
}

void AccountSettingsDialog::savePhoneNumber()
{
    const bool wasBound = !m_profile.phoneNumber.isEmpty();
    const services::ProfileResult result = m_auth.bindPhoneNumber(
        m_profile.accountId, m_phoneEdit->text());
    if (!result.succeeded()) {
        QString text = QStringLiteral("保存失败，请稍后重试。");
        switch (result.status) {
        case services::ProfileStatus::InvalidPhoneNumber:
            text = QStringLiteral("请输入有效的 11 位手机号。");
            break;
        case services::ProfileStatus::PhoneAlreadyBound:
            text = QStringLiteral("该手机号已绑定其他账号。");
            break;
        case services::ProfileStatus::AccountUnavailable:
            text = QStringLiteral("当前账号不可用，请重新登录。");
            break;
        default:
            break;
        }
        setMessage(m_phoneMessage, text, true);
        return;
    }
    m_profile = result.profile;
    m_phoneEdit->clear();
    refreshProfile();
    setMessage(m_phoneMessage, wasBound ? QStringLiteral("手机号绑定信息已更新。")
                                        : QStringLiteral("手机号已绑定。"), false);
    emit profileChanged();
}

void AccountSettingsDialog::refreshProfile()
{
    QString initial = m_profile.nickname.left(1);
    if (initial.size() == 1 && initial.at(0).isHighSurrogate()) {
        initial = m_profile.nickname.left(2);
    }
    m_avatar->setText(initial.toUpper());
    m_avatar->setAccessibleName(QStringLiteral("%1 的头像").arg(m_profile.nickname));
    m_profileName->ensurePolished();
    m_profileName->setText(QFontMetrics(m_profileName->font()).elidedText(
        m_profile.nickname, Qt::ElideRight, 198));
    m_profileName->setToolTip(m_profile.nickname);
    m_profileRole->setText(m_profile.role == services::AccountRole::Admin
                              ? QStringLiteral("管理员") : QStringLiteral("普通用户"));
    const QString loginIdText = QStringLiteral("登录 ID · %1").arg(m_profile.loginId);
    m_profileId->ensurePolished();
    m_profileId->setText(QFontMetrics(m_profileId->font()).elidedText(
        loginIdText, Qt::ElideRight, 196));
    m_profileId->setToolTip(loginIdText);
    const bool hasPhone = !m_profile.phoneNumber.isEmpty();
    m_profilePhone->setText(hasPhone
        ? QStringLiteral("手机号 · %1").arg(maskedPhone(m_profile.phoneNumber))
        : QStringLiteral("手机号 · 未绑定"));
    if (m_phoneStatus) {
        m_phoneStatus->setText(hasPhone
            ? QStringLiteral("已绑定 %1").arg(maskedPhone(m_profile.phoneNumber))
            : QStringLiteral("尚未绑定手机号"));
        m_bindPhoneButton->setText(hasPhone ? QStringLiteral("更新绑定") : QStringLiteral("绑定手机号"));
    }
    if (m_nicknameEdit && m_nicknameEdit->text().isEmpty()) {
        m_nicknameEdit->setText(m_profile.nickname);
    }
}

void AccountSettingsDialog::setMessage(QLabel *label, const QString &text, bool error)
{
    label->setProperty("messageState", error ? QStringLiteral("error") : QStringLiteral("success"));
    label->setText(text);
    label->setStyleSheet(error
        ? QStringLiteral("color:#D04B63;font-size:12px;font-weight:600;")
        : QStringLiteral("color:#0B978E;font-size:12px;font-weight:600;"));
}

QString AccountSettingsDialog::maskedPhone(const QString &phoneNumber)
{
    if (phoneNumber.size() != 11) {
        return QStringLiteral("已绑定");
    }
    return phoneNumber.left(3) + QStringLiteral("****") + phoneNumber.right(4);
}

} // namespace pulselab::ui
