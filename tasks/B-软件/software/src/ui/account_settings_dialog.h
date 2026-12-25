#pragma once

#include "services/auth_service.h"

#include <QDialog>

class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QTabBar;

namespace pulselab::ui {

/**
 * Native account centre opened from the signed-in user badge. It edits only
 * the active account's own profile; identity and role are never editable here.
 */
class AccountSettingsDialog final : public QDialog {
    Q_OBJECT

public:
    explicit AccountSettingsDialog(services::AuthService &auth,
                                   const services::AccountProfile &profile,
                                   QWidget *parent = nullptr);

    const services::AccountProfile &profile() const { return m_profile; }

signals:
    void profileChanged();
    void logoutRequested();

private:
    QWidget *createNicknamePage();
    QWidget *createPasswordPage();
    QWidget *createPhonePage();
    void saveNickname();
    void savePassword();
    void savePhoneNumber();
    void refreshProfile();
    void setMessage(QLabel *label, const QString &text, bool error);
    static QString maskedPhone(const QString &phoneNumber);

    services::AuthService &m_auth;
    services::AccountProfile m_profile;
    QLabel *m_avatar = nullptr;
    QLabel *m_profileName = nullptr;
    QLabel *m_profileRole = nullptr;
    QLabel *m_profileId = nullptr;
    QLabel *m_profilePhone = nullptr;
    QLineEdit *m_nicknameEdit = nullptr;
    QLabel *m_nicknameMessage = nullptr;
    QPushButton *m_saveNicknameButton = nullptr;
    QLineEdit *m_currentPasswordEdit = nullptr;
    QLineEdit *m_newPasswordEdit = nullptr;
    QLineEdit *m_confirmPasswordEdit = nullptr;
    QLabel *m_passwordMessage = nullptr;
    QPushButton *m_savePasswordButton = nullptr;
    QLabel *m_phoneStatus = nullptr;
    QLabel *m_phoneHint = nullptr;
    QLineEdit *m_phoneEdit = nullptr;
    QLabel *m_phoneMessage = nullptr;
    QPushButton *m_bindPhoneButton = nullptr;
    QPushButton *m_logoutButton = nullptr;
    QTabBar *m_tabs = nullptr;
    QStackedWidget *m_pages = nullptr;
};

} // namespace pulselab::ui
