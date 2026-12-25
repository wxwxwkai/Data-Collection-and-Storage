#pragma once

#include "services/auth_service.h"
#include "ui/account_settings_dialog.h"
#include "ui/login_window.h"
#include "ui/main_window.h"

#include <QObject>
#include <QPointer>
#include <QString>

namespace pulselab::services {
class AcquisitionService;
class AlertService;
class HistoryService;
class MonitoringService;
class ReportService;
class SubjectDeviceService;
}

namespace pulselab::ui {

/**
 * Owns the desktop access flow: LoginWindow first, then the existing
 * MainWindow after a verified account of the requested role signs in.
 */
class ApplicationController final : public QObject {
    Q_OBJECT

public:
    explicit ApplicationController(services::AuthService &auth,
                                   services::SubjectDeviceService *directory = nullptr,
                                   services::AcquisitionService *acquisition = nullptr,
                                   services::MonitoringService *monitoring = nullptr,
                                   services::AlertService *alerts = nullptr,
                                   services::HistoryService *history = nullptr,
                                   services::ReportService *reports = nullptr,
                                   QObject *parent = nullptr);
    ~ApplicationController() override;

    void start();
    LoginWindow *loginWindow() const { return m_loginWindow; }
    MainWindow *mainWindow() const { return m_mainWindow; }
    services::AccountRole activeRole() const { return m_activeRole; }
    QString activeLoginId() const { return m_activeLoginId; }
    QString activeNickname() const { return m_activeNickname; }
    qint64 activeAccountId() const { return m_activeAccountId; }
    AccountSettingsDialog *accountSettingsDialog() const { return m_accountSettingsDialog; }

signals:
    void signedIn(pulselab::services::AccountRole role, const QString &loginId);
    void signedOut();
    void profileChanged();

private:
    void handleAuthenticated(services::AccountRole role, const QString &loginId,
                             qint64 accountId);
    void handleAccountMenuRequested();
    void handleLogout();

    services::AuthService &m_auth;
    services::SubjectDeviceService *m_directory = nullptr;
    services::AcquisitionService *m_acquisition = nullptr;
    services::MonitoringService *m_monitoring = nullptr;
    services::AlertService *m_alerts = nullptr;
    services::HistoryService *m_history = nullptr;
    services::ReportService *m_reports = nullptr;
    QPointer<LoginWindow> m_loginWindow;
    QPointer<MainWindow> m_mainWindow;
    QPointer<AccountSettingsDialog> m_accountSettingsDialog;
    services::AccountRole m_activeRole = services::AccountRole::User;
    qint64 m_activeAccountId = -1;
    QString m_activeLoginId;
    QString m_activeNickname;
};

} // namespace pulselab::ui
