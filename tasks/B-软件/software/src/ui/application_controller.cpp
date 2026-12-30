#include "ui/application_controller.h"

#include "ui/account_settings_dialog.h"
#include "ui/login_window.h"
#include "ui/main_window.h"
#include "services/monitoring_service.h"
#include <QLabel>

#include <QString>

namespace pulselab::ui {

namespace {

QString roleLabel(services::AccountRole role)
{
    return role == services::AccountRole::Admin ? QStringLiteral("管理员")
                                                : QStringLiteral("普通用户");
}

} // namespace

ApplicationController::ApplicationController(services::AuthService &auth,
                                           services::SubjectDeviceService *directory,
                                           services::AcquisitionService *acquisition,
                                           services::MonitoringService *monitoring,
                                           services::AlertService *alerts,
                                           services::HistoryService *history,
                                           services::ReportService *reports,
                                           QObject *parent)
    : QObject(parent)
    , m_auth(auth)
    , m_directory(directory)
    , m_acquisition(acquisition)
    , m_monitoring(monitoring)
    , m_alerts(alerts)
    , m_history(history)
    , m_reports(reports)
    , m_loginWindow(new LoginWindow(auth))
{
    m_auth.setWorkspaceAccount(-1);
    connect(m_loginWindow.data(), &LoginWindow::authenticated,
            this, &ApplicationController::handleAuthenticated);
}

ApplicationController::~ApplicationController()
{
    if (!m_accountSettingsDialog.isNull()) {
        delete m_accountSettingsDialog.data();
    }
    if (!m_mainWindow.isNull()) {
        delete m_mainWindow.data();
    }
    if (!m_loginWindow.isNull()) {
        delete m_loginWindow.data();
    }
}

void ApplicationController::start()
{
    if (!m_mainWindow.isNull()) {
        return;
    }
    m_loginWindow->show();
}

void ApplicationController::handleAuthenticated(services::AccountRole role,
                                                const QString &loginId,
                                                qint64 accountId)
{
    if (!m_mainWindow.isNull()) {
        return;
    }
    const std::optional<services::AccountProfile> profile = m_auth.accountProfile(accountId);
    if (!profile.has_value() || profile->loginId.compare(loginId, Qt::CaseInsensitive) != 0
        || profile->role != role) {
        return;
    }

    if (!m_auth.setWorkspaceAccount(accountId)) {
        m_loginWindow->messageLabel()->setText(QStringLiteral("无法加载账号权限，请重新登录。"));
        return;
    }
    m_activeRole = role;
    m_activeAccountId = accountId;
    m_activeLoginId = profile->loginId;
    m_activeNickname = profile->nickname;

    auto *mainWindow = new MainWindow(m_directory, m_acquisition, m_monitoring, m_alerts,
                                      m_history, m_reports, &m_auth, role, accountId);
    mainWindow->setAttribute(Qt::WA_DeleteOnClose, true);
    mainWindow->setAccountBadge(m_activeNickname, roleLabel(m_activeRole));
    m_mainWindow = mainWindow;
    connect(mainWindow, &MainWindow::accountMenuRequested,
            this, &ApplicationController::handleAccountMenuRequested);
    mainWindow->show();
    m_loginWindow->hide();
    emit signedIn(role, loginId);
}

void ApplicationController::handleAccountMenuRequested()
{
    if (m_mainWindow.isNull() || m_activeAccountId < 1 || !m_accountSettingsDialog.isNull()) {
        if (!m_accountSettingsDialog.isNull()) {
            m_accountSettingsDialog->raise();
            m_accountSettingsDialog->activateWindow();
        }
        return;
    }
    const std::optional<services::AccountProfile> profile =
        m_auth.accountProfile(m_activeAccountId);
    if (!profile.has_value()) {
        return;
    }

    auto *dialog = new AccountSettingsDialog(m_auth, *profile, m_mainWindow.data());
    m_accountSettingsDialog = dialog;
    connect(dialog, &QDialog::finished, this, [this, dialog] {
        if (m_accountSettingsDialog == dialog) {
            m_accountSettingsDialog = nullptr;
        }
        dialog->deleteLater();
    });
    connect(dialog, &AccountSettingsDialog::profileChanged, this, [this, dialog] {
        m_activeNickname = dialog->profile().nickname;
        if (!m_mainWindow.isNull()) {
            m_mainWindow->setAccountBadge(m_activeNickname, roleLabel(m_activeRole));
        }
        emit profileChanged();
    });
    connect(dialog, &AccountSettingsDialog::logoutRequested,
            this, &ApplicationController::handleLogout);
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

void ApplicationController::handleLogout()
{
    if (m_activeAccountId < 1) {
        return;
    }
    if (!m_accountSettingsDialog.isNull()) {
        AccountSettingsDialog *dialog = m_accountSettingsDialog.data();
        m_accountSettingsDialog = nullptr;
        dialog->hide();
        dialog->deleteLater();
    }

    // Reveal the clean login window before closing the last workspace window,
    // so the application does not treat a voluntary sign-out as a quit.
    m_activeAccountId = -1;
    m_activeRole = services::AccountRole::User;
    m_activeLoginId.clear();
    m_activeNickname.clear();
    m_loginWindow->resetAfterLogout();
    m_loginWindow->show();
    m_loginWindow->raise();
    m_loginWindow->activateWindow();

    if (!m_mainWindow.isNull()) {
        MainWindow *mainWindow = m_mainWindow.data();
        m_mainWindow = nullptr;
        mainWindow->close();
    }
    if (m_monitoring) m_monitoring->resetAfterLogout();
    m_auth.setWorkspaceAccount(-1);
    emit signedOut();
}

} // namespace pulselab::ui
