#pragma once

#include "services/auth_service.h"

#include <QMainWindow>

class QLabel;
class QLineEdit;
class QPushButton;

namespace pulselab::ui {

/**
 * Native Qt entry gate. Successful authentication emits authenticated(); the
 * caller owns showing MainWindow. No teaching data is loaded before sign-in.
 */
class LoginWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit LoginWindow(services::AuthService &auth, QWidget *parent = nullptr);

    QLineEdit *loginIdEdit() const { return m_loginId; }
    QLineEdit *passwordEdit() const { return m_password; }
    QPushButton *userLoginButton() const { return m_userButton; }
    QPushButton *registrationButton() const { return m_registrationButton; }
    QLabel *messageLabel() const { return m_message; }

public slots:
    void clearMessage();
    void openRegistration();
    void resetAfterLogout();

signals:
    void authenticated(pulselab::services::AccountRole role, const QString &loginId,
                       qint64 accountId);

private:
    void changeEvent(QEvent *event) override;
    void showRegistration(bool admin);
    void attemptLogin();
    void setMessage(const QString &text, bool error);

    services::AuthService &m_auth;
    QLineEdit *m_loginId = nullptr;
    QLineEdit *m_password = nullptr;
    QPushButton *m_userButton = nullptr;
    QPushButton *m_registrationButton = nullptr;
    QPushButton *m_adminRegistration = nullptr;
    QLabel *m_message = nullptr;
};

} // namespace pulselab::ui

Q_DECLARE_METATYPE(pulselab::services::AccountRole)
