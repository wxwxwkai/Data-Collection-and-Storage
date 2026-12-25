#include "ui/login_window.h"

#include "ui/theme.h"
#include "ui/widgets/icon_label.h"
#include "ui/widgets/ui_kit.h"

#include <QApplication>
#include <QDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadialGradient>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

namespace pulselab::ui {

namespace {

class AuthBackdrop final : public QWidget {
public:
    explicit AuthBackdrop(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setObjectName(QStringLiteral("authBackdrop"));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        QLinearGradient night(0, 0, width(), height());
        night.setColorAt(0.0, QColor(QStringLiteral("#06182D")));
        night.setColorAt(0.48, QColor(QStringLiteral("#0B2942")));
        night.setColorAt(1.0, QColor(QStringLiteral("#0B233F")));
        painter.fillRect(rect(), night);

        QRadialGradient blueGlow(QPointF(width() * 0.82, height() * 0.08),
                                 qMax(380.0, width() * 0.44));
        blueGlow.setColorAt(0.0, QColor(49, 132, 255, 72));
        blueGlow.setColorAt(1.0, QColor(49, 132, 255, 0));
        painter.fillRect(rect(), blueGlow);

        QRadialGradient tealGlow(QPointF(width() * 0.17, height() * 0.96),
                                 qMax(360.0, height() * 0.64));
        tealGlow.setColorAt(0.0, QColor(36, 207, 196, 55));
        tealGlow.setColorAt(1.0, QColor(36, 207, 196, 0));
        painter.fillRect(rect(), tealGlow);

        // Soft concentric signal rings are decoration only, never measurements.
        painter.setBrush(Qt::NoBrush);
        for (int i = 0; i < 5; ++i) {
            QPen pen(QColor(126, 224, 236, 24 - i * 3));
            pen.setWidthF(1.0);
            painter.setPen(pen);
            const qreal radius = 64.0 + i * 48.0;
            painter.drawEllipse(QPointF(width() * 0.24, height() * 0.78), radius, radius);
        }
        const QColor pulseInk(112, 227, 204, 80);
        QPainterPath pulse;
        pulse.moveTo(width() * 0.08, height() * 0.78);
        pulse.lineTo(width() * 0.16, height() * 0.78);
        pulse.lineTo(width() * 0.19, height() * 0.755);
        pulse.lineTo(width() * 0.215, height() * 0.805);
        pulse.lineTo(width() * 0.24, height() * 0.738);
        pulse.lineTo(width() * 0.262, height() * 0.78);
        pulse.lineTo(width() * 0.35, height() * 0.78);
        QPen pulsePen(pulseInk);
        pulsePen.setWidthF(2.0);
        painter.setPen(pulsePen);
        painter.drawPath(pulse);
    }
};

QString registrationErrorText(services::AuthStatus status)
{
    switch (status) {
    case services::AuthStatus::InvalidId:
        return QStringLiteral("ID 需为 3–32 位字母、数字、下划线、点或短横线。");
    case services::AuthStatus::InvalidPassword:
        return QStringLiteral("密码长度需为 8–128 位。");
    case services::AuthStatus::PasswordMismatch:
        return QStringLiteral("两次输入的密码不一致。");
    case services::AuthStatus::DuplicateId:
        return QStringLiteral("该 ID 已存在，请换一个。");
    case services::AuthStatus::AdministratorExists:
        return QStringLiteral("管理员账号已存在，请直接登录。");
    case services::AuthStatus::SetupRequired:
        return QStringLiteral("请先创建管理员账号。");
    case services::AuthStatus::StorageError:
        return QStringLiteral("账号保存失败，请稍后重试。");
    default:
        return QStringLiteral("账号操作未完成，请重试。");
    }
}

class AccountRegistrationDialog final : public QDialog {
public:
    AccountRegistrationDialog(services::AuthService &auth,
                              services::AccountRole role,
                              QWidget *parent)
        : QDialog(parent)
        , m_auth(auth)
        , m_role(role)
    {
        const bool admin = role == services::AccountRole::Admin;
        setObjectName(QStringLiteral("accountDialog"));
        setWindowTitle(admin ? QStringLiteral("创建管理员账号")
                             : QStringLiteral("注册用户账号"));
        setWindowIcon(theme::icon(QStringLiteral("heart-pulse"),
                                  QColor(QStringLiteral("#2E6BFF")), 32));
        setModal(true);
        setFixedWidth(486);
        setAttribute(Qt::WA_DeleteOnClose, false);

        auto *outer = new QVBoxLayout(this);
        outer->setContentsMargins(22, 22, 22, 22);
        outer->setSpacing(0);
        auto *card = makeCard(QStringLiteral("accountDialogCard"), this);
        outer->addWidget(card);
        auto *layout = new QVBoxLayout(card);
        layout->setContentsMargins(34, 30, 34, 28);
        layout->setSpacing(0);

        auto *eyebrow = makeLabel(admin ? QStringLiteral("首次使用 · 本机管理员")
                                        : QStringLiteral("新用户 · 本机账号"),
                                  QStringLiteral("authDialogEyebrow"), card);
        layout->addWidget(eyebrow);
        layout->addSpacing(8);
        auto *title = makeLabel(admin ? QStringLiteral("创建管理员账号")
                                      : QStringLiteral("注册用户账号"),
                                QStringLiteral("authDialogTitle"), card);
        layout->addWidget(title);
        layout->addSpacing(8);
        auto *subtitle = makeLabel(
            admin ? QStringLiteral("管理员账号只用于首次初始化。请妥善保管密码；本机不提供手机找回。")
                  : QStringLiteral("创建后，请返回登录页点击右侧“用户登录”。"),
            QStringLiteral("authDialogSubtitle"), card);
        subtitle->setWordWrap(true);
        subtitle->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
        layout->addWidget(subtitle);
        layout->addSpacing(22);

        auto addField = [&](const QString &labelText, const QString &placeholder,
                            const QString &objectName, int maximumLength) {
            auto *label = makeLabel(labelText, QStringLiteral("authFieldLabel"), card);
            label->setObjectName(objectName + QStringLiteral("Label"));
            layout->addWidget(label);
            layout->addSpacing(7);
            auto *edit = new QLineEdit(card);
            edit->setObjectName(objectName);
            edit->setProperty("authField", true);
            edit->setFixedHeight(50);
            edit->setMaxLength(maximumLength);
            edit->setPlaceholderText(placeholder);
            edit->setAccessibleName(labelText);
            label->setBuddy(edit);
            layout->addWidget(edit);
            layout->addSpacing(14);
            return edit;
        };

        m_id = addField(QStringLiteral("ID"), QStringLiteral("设置 3–32 位登录 ID"),
                        QStringLiteral("registrationIdEdit"), 32);
        m_password = addField(QStringLiteral("密码"), QStringLiteral("设置 8–128 位密码"),
                              QStringLiteral("registrationPasswordEdit"), 128);
        m_password->setEchoMode(QLineEdit::Password);
        m_confirmation = addField(QStringLiteral("确认密码"), QStringLiteral("再次输入密码"),
                                  QStringLiteral("registrationConfirmEdit"), 128);
        m_confirmation->setEchoMode(QLineEdit::Password);
        layout->addSpacing(-4);

        m_message = makeLabel(QString(), QStringLiteral("authDialogMessage"), card);
        m_message->setObjectName(QStringLiteral("registrationMessage"));
        m_message->setWordWrap(true);
        m_message->setMinimumHeight(22);
        m_message->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::MinimumExpanding);
        layout->addWidget(m_message);
        layout->addSpacing(12);

        auto *buttons = new QHBoxLayout;
        buttons->setContentsMargins(0, 0, 0, 0);
        buttons->setSpacing(12);
        auto *cancel = new QPushButton(QStringLiteral("取消"), card);
        cancel->setObjectName(QStringLiteral("registrationCancelButton"));
        cancel->setProperty("variant", QStringLiteral("secondary"));
        cancel->setFixedHeight(48);
        cancel->setCursor(Qt::PointingHandCursor);
        auto *submit = new QPushButton(admin ? QStringLiteral("创建管理员账号")
                                             : QStringLiteral("创建用户账号"), card);
        submit->setObjectName(QStringLiteral("registrationSubmitButton"));
        submit->setProperty("variant", QStringLiteral("primary"));
        submit->setFixedHeight(48);
        submit->setCursor(Qt::PointingHandCursor);
        buttons->addWidget(cancel, 1);
        buttons->addWidget(submit, 1);
        layout->addLayout(buttons);

        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        connect(submit, &QPushButton::clicked, this, &AccountRegistrationDialog::submit);
        connect(m_password, &QLineEdit::returnPressed, this, &AccountRegistrationDialog::submit);
        connect(m_confirmation, &QLineEdit::returnPressed, this, &AccountRegistrationDialog::submit);
        connect(m_id, &QLineEdit::textEdited, this, [this] { m_message->clear(); });
        connect(m_password, &QLineEdit::textEdited, this, [this] { m_message->clear(); });
        connect(m_confirmation, &QLineEdit::textEdited, this, [this] { m_message->clear(); });
        m_id->setFocus();
    }

    QString registeredLoginId() const { return m_registeredLoginId; }

private:
    void submit()
    {
        const services::AuthResult result =
            m_role == services::AccountRole::Admin
                ? m_auth.bootstrapAdministrator(m_id->text(), m_password->text(),
                                                m_confirmation->text())
                : m_auth.registerUser(m_id->text(), m_password->text(), m_confirmation->text());
        if (!result.succeeded()) {
            m_message->setText(registrationErrorText(result.status));
            m_message->setStyleSheet(QStringLiteral("color: #D45460; font-weight: 600;"));
            m_password->clear();
            m_confirmation->clear();
            m_password->setFocus();
            return;
        }
        m_registeredLoginId = result.loginId;
        m_password->clear();
        m_confirmation->clear();
        accept();
    }

    services::AuthService &m_auth;
    services::AccountRole m_role;
    QLineEdit *m_id = nullptr;
    QLineEdit *m_password = nullptr;
    QLineEdit *m_confirmation = nullptr;
    QLabel *m_message = nullptr;
    QString m_registeredLoginId;
};

} // namespace

LoginWindow::LoginWindow(services::AuthService &auth, QWidget *parent)
    : QMainWindow(parent)
    , m_auth(auth)
{
    setObjectName(QStringLiteral("loginWindow"));
    setWindowTitle(QStringLiteral("脉迹 PulseLab · 登录"));
    setWindowIcon(theme::icon(QStringLiteral("heart-pulse"),
                              QColor(QStringLiteral("#2E6BFF")), 32));
    resize(1180, 760);
    setMinimumSize(1040, 680);

    auto *backdrop = new AuthBackdrop(this);
    setCentralWidget(backdrop);
    auto *root = new QHBoxLayout(backdrop);
    root->setContentsMargins(68, 54, 76, 54);
    root->setSpacing(0);

    // Brand/story side. Everything is painted or laid out with native widgets.
    auto *brandPanel = new QWidget(backdrop);
    brandPanel->setObjectName(QStringLiteral("authBrandPanel"));
    brandPanel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *brandLayout = new QVBoxLayout(brandPanel);
    brandLayout->setContentsMargins(0, 2, 0, 0);
    brandLayout->setSpacing(0);

    auto *brandRow = new QHBoxLayout;
    brandRow->setContentsMargins(0, 0, 0, 0);
    brandRow->setSpacing(14);
    auto *brandMark = makeCard(QStringLiteral("authBrandMark"), brandPanel);
    brandMark->setFixedSize(54, 54);
    auto *markLayout = new QHBoxLayout(brandMark);
    markLayout->setContentsMargins(0, 0, 0, 0);
    markLayout->setAlignment(Qt::AlignCenter);
    markLayout->addWidget(new IconLabel(QStringLiteral("heart-pulse"), Qt::white, 31, brandMark));
    brandRow->addWidget(brandMark);
    auto *brandText = new QVBoxLayout;
    brandText->setContentsMargins(0, 0, 0, 0);
    brandText->setSpacing(0);
    brandText->addWidget(makeLabel(QStringLiteral("脉迹"), QStringLiteral("authBrand"), brandPanel));
    brandText->addWidget(makeLabel(QStringLiteral("PULSELAB · HEALTH LAB"),
                                   QStringLiteral("authBrandEn"), brandPanel));
    brandRow->addLayout(brandText);
    brandRow->addStretch();
    brandLayout->addLayout(brandRow);
    brandLayout->addSpacing(48);
    brandLayout->addWidget(makePill(QStringLiteral("本地教学 · 安全准入"), QStringLiteral("glass"),
                                    brandPanel), 0, Qt::AlignLeft);
    brandLayout->addSpacing(22);
    auto *hero = makeLabel(QStringLiteral("每一次教学观察\n都从可信的身份开始"),
                           QStringLiteral("authHeroTitle"), brandPanel);
    brandLayout->addWidget(hero);
    brandLayout->addSpacing(17);
    auto *heroBody = makeLabel(
        QStringLiteral("登录后进入脉搏采集、实时监测与趋势回顾工作台。\n"
                       "账号只属于本机，教学记录仍使用独立的教学假名。"),
        QStringLiteral("authHeroBody"), brandPanel);
    heroBody->setWordWrap(true);
    heroBody->setMaximumWidth(470);
    brandLayout->addWidget(heroBody);
    brandLayout->addStretch(1);
    brandLayout->addWidget(makeLabel(QStringLiteral("本机账号   ·   离线校验   ·   加盐密码保护"),
                                     QStringLiteral("authPromise"), brandPanel));
    brandLayout->addSpacing(10);
    brandLayout->addWidget(makeLabel(QStringLiteral("PULSELAB  /  LOCAL ACCESS"),
                                     QStringLiteral("authVersion"), brandPanel));

    root->addWidget(brandPanel, 1);
    root->addSpacing(40);

    auto *card = makeCard(QStringLiteral("authCard"), backdrop);
    card->setFixedWidth(448);
    root->addWidget(card, 0, Qt::AlignVCenter);
    theme::addShadow(card, 56, 18, 84);
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(40, 32, 40, 30);
    cardLayout->setSpacing(0);

    auto *topRow = new QHBoxLayout;
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->addWidget(makePill(QStringLiteral("身份验证"), QStringLiteral("blue"), card));
    topRow->addStretch();
    auto *localTag = makeLabel(QStringLiteral("仅限本机"), QStringLiteral("authLocalTag"), card);
    topRow->addWidget(localTag);
    cardLayout->addLayout(topRow);
    cardLayout->addSpacing(18);
    cardLayout->addWidget(makeLabel(QStringLiteral("欢迎登录"), QStringLiteral("authTitle"), card));
    cardLayout->addSpacing(7);
    cardLayout->addWidget(makeLabel(QStringLiteral("请输入 ID 和密码，选择对应的登录入口。"),
                                    QStringLiteral("authSubtitle"), card));
    cardLayout->addSpacing(25);

    auto makeField = [&](const QString &labelText, const QString &placeholder,
                         const QString &objectName, int maxLength) {
        auto *label = makeLabel(labelText, QStringLiteral("authFieldLabel"), card);
        label->setObjectName(objectName + QStringLiteral("Label"));
        cardLayout->addWidget(label);
        cardLayout->addSpacing(8);
        auto *edit = new QLineEdit(card);
        edit->setObjectName(objectName);
        edit->setProperty("authField", true);
        edit->setFixedHeight(52);
        edit->setMaxLength(maxLength);
        edit->setPlaceholderText(placeholder);
        edit->setAccessibleName(labelText);
        edit->setClearButtonEnabled(objectName == QStringLiteral("loginIdEdit"));
        label->setBuddy(edit);
        cardLayout->addWidget(edit);
        return edit;
    };
    m_loginId = makeField(QStringLiteral("ID"), QStringLiteral("请输入 ID"),
                          QStringLiteral("loginIdEdit"), 32);
    cardLayout->addSpacing(16);
    m_password = makeField(QStringLiteral("密码"), QStringLiteral("请输入密码"),
                           QStringLiteral("passwordEdit"), 128);
    m_password->setEchoMode(QLineEdit::Password);
    cardLayout->addSpacing(9);

    m_message = new QLabel(card);
    m_message->setObjectName(QStringLiteral("loginMessage"));
    m_message->setMinimumHeight(22);
    m_message->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_message->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    cardLayout->addWidget(m_message);
    cardLayout->addSpacing(13);

    auto *buttonRow = new QHBoxLayout;
    buttonRow->setContentsMargins(0, 0, 0, 0);
    buttonRow->setSpacing(12);
    m_adminButton = new QPushButton(QStringLiteral("管理员登录"), card);
    m_adminButton->setObjectName(QStringLiteral("adminLoginButton"));
    m_adminButton->setFixedHeight(53);
    m_adminButton->setCursor(Qt::PointingHandCursor);
    m_adminButton->setFocusPolicy(Qt::StrongFocus);
    m_userButton = new QPushButton(QStringLiteral("用户登录"), card);
    m_userButton->setObjectName(QStringLiteral("userLoginButton"));
    m_userButton->setFixedHeight(53);
    m_userButton->setCursor(Qt::PointingHandCursor);
    m_userButton->setFocusPolicy(Qt::StrongFocus);
    m_userButton->setDefault(true);
    buttonRow->addWidget(m_adminButton, 1);
    buttonRow->addWidget(m_userButton, 1);
    cardLayout->addLayout(buttonRow);
    cardLayout->addSpacing(20);

    m_modeLabel = makeLabel(QString(), QStringLiteral("authModeLabel"), card);
    m_modeLabel->setAlignment(Qt::AlignCenter);
    cardLayout->addWidget(m_modeLabel);
    cardLayout->addSpacing(2);
    m_registrationButton = new QPushButton(card);
    m_registrationButton->setObjectName(QStringLiteral("registerLinkButton"));
    m_registrationButton->setCursor(Qt::PointingHandCursor);
    m_registrationButton->setFixedHeight(30);
    m_registrationButton->setFocusPolicy(Qt::StrongFocus);
    cardLayout->addWidget(m_registrationButton, 0, Qt::AlignHCenter);

    setTabOrder(m_loginId, m_password);
    setTabOrder(m_password, m_adminButton);
    setTabOrder(m_adminButton, m_userButton);
    setTabOrder(m_userButton, m_registrationButton);

    connect(m_adminButton, &QPushButton::clicked, this,
            [this] { attemptLogin(services::AccountRole::Admin); });
    connect(m_userButton, &QPushButton::clicked, this,
            [this] { attemptLogin(services::AccountRole::User); });
    connect(m_registrationButton, &QPushButton::clicked, this, &LoginWindow::openRegistration);
    connect(m_loginId, &QLineEdit::textEdited, this, &LoginWindow::clearMessage);
    connect(m_password, &QLineEdit::textEdited, this, &LoginWindow::clearMessage);
    connect(m_loginId, &QLineEdit::returnPressed, this, [this] { m_password->setFocus(); });
    connect(m_password, &QLineEdit::returnPressed, this,
            [this] { attemptLogin(services::AccountRole::User); });

    refreshAccountMode();
    m_loginId->setFocus();
}

void LoginWindow::clearMessage()
{
    m_message->clear();
    m_message->setStyleSheet(QString());
}

void LoginWindow::resetAfterLogout()
{
    m_loginId->clear();
    m_password->clear();
    clearMessage();
    refreshAccountMode();
    m_loginId->setFocus();
}

void LoginWindow::setMessage(const QString &text, bool error)
{
    m_message->setText(text);
    m_message->setStyleSheet(error
                                 ? QStringLiteral("color: #D45460; font-weight: 600;")
                                 : QStringLiteral("color: #0D9079; font-weight: 600;"));
}

void LoginWindow::refreshAccountMode()
{
    const bool hasAdmin = m_auth.hasAdministrator();
    m_modeLabel->setText(hasAdmin ? QStringLiteral("还没有用户账号？")
                                  : QStringLiteral("首次使用，尚未创建管理员账号"));
    m_registrationButton->setText(hasAdmin ? QStringLiteral("注册用户账号")
                                           : QStringLiteral("创建管理员账号"));
}

void LoginWindow::attemptLogin(services::AccountRole role)
{
    clearMessage();
    const QString loginId = m_loginId->text();
    const QString password = m_password->text();
    if (loginId.trimmed().isEmpty() || password.isEmpty()) {
        setMessage(QStringLiteral("ID或密码错误"), true);
        m_password->clear();
        m_password->setFocus();
        return;
    }

    QApplication::setOverrideCursor(Qt::WaitCursor);
    const services::AuthResult result = m_auth.authenticate(loginId, password, role);
    QApplication::restoreOverrideCursor();
    m_password->clear();
    if (result.succeeded()) {
        emit authenticated(result.role, result.loginId, result.accountId);
        return;
    }
    if (result.status == services::AuthStatus::StorageError) {
        setMessage(QStringLiteral("登录服务暂时不可用，请稍后重试"), true);
    } else {
        setMessage(QStringLiteral("ID或密码错误"), true);
    }
    m_password->setFocus();
}

void LoginWindow::openRegistration()
{
    if (m_auth.hasAdministrator()) {
        openUserRegistration();
    } else {
        openAdminSetup();
    }
}

void LoginWindow::openAdminSetup()
{
    AccountRegistrationDialog dialog(m_auth, services::AccountRole::Admin, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    m_loginId->setText(dialog.registeredLoginId());
    m_password->clear();
    setMessage(QStringLiteral("管理员账号已创建，请使用左侧“管理员登录”"), false);
    refreshAccountMode();
    m_password->setFocus();
}

void LoginWindow::openUserRegistration()
{
    AccountRegistrationDialog dialog(m_auth, services::AccountRole::User, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    m_loginId->setText(dialog.registeredLoginId());
    m_password->clear();
    setMessage(QStringLiteral("用户账号已创建，请使用右侧“用户登录”"), false);
    refreshAccountMode();
    m_password->setFocus();
}

} // namespace pulselab::ui
