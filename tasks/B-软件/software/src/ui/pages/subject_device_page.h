#pragma once
#include <functional>

#include "ui/pages/page.h"

class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;

namespace pulselab::services {
class SubjectDeviceService;
class AuthService;
}

namespace pulselab::ui {

class SubjectDevicePage final : public PreviewPage {
public:
    explicit SubjectDevicePage(QWidget *parent = nullptr);

    // With a real local service the page becomes the step-04 directory: forms
    // persist through SubjectDeviceService and every row is read back from
    // SQLite. The legacy constructor above remains the no-database preview
    // used by isolated UI smoke tests.
    explicit SubjectDevicePage(services::SubjectDeviceService &service,
                               QWidget *parent = nullptr,
                               services::AuthService *auth = nullptr,
                               qint64 actorAccountId = -1,
                               bool memberMode = false);
    std::function<void(qint64)> openHistory;
    bool isDirectoryConnected() const { return m_service != nullptr; }
    void refreshDirectory();

private:
    void reloadSubjectRows();
    void reloadDeviceRows();
    QWidget *buildMemberProfileCard();
    void reloadMemberProfile();
    void saveMemberProfile();
    void updateMemberBmi();
    void submitSubject();
    void submitDevice();
    void beginSubjectEdit(qint64 id, const QString &alias);
    void beginDeviceEdit(qint64 id, const QString &displayName);
    void cancelSubjectEdit();
    void cancelDeviceEdit();
    void updateSubjectCounter();
    void updateDeviceCounter();
    void setSubjectMessage(const QString &text, const QString &state);
    void setDeviceMessage(const QString &text, const QString &state);

    services::SubjectDeviceService *m_service = nullptr;
    services::AuthService *m_auth = nullptr;
    qint64 m_actorAccountId = -1;
    bool m_memberMode = false;
    qint64 m_memberSubjectId = -1;
    QLabel *m_memberAccount = nullptr;
    QLabel *m_memberProfileAlias = nullptr;
    QLabel *m_memberBmiValue = nullptr;
    QLabel *m_memberBmiCategory = nullptr;
    QLabel *m_memberBmiHint = nullptr;
    QLabel *m_memberMessage = nullptr;
    QSpinBox *m_memberAge = nullptr;
    QComboBox *m_memberGender = nullptr;
    QDoubleSpinBox *m_memberHeight = nullptr;
    QDoubleSpinBox *m_memberWeight = nullptr;
    QLineEdit *m_memberNote = nullptr;
    QPushButton *m_memberSave = nullptr;
    QLabel *m_subjectCountValue = nullptr;
    QLabel *m_deviceCountValue = nullptr;
    QLabel *m_storageValue = nullptr;
    QLabel *m_subjectStatusPill = nullptr;
    QLabel *m_deviceStatusPill = nullptr;
    QLabel *m_subjectFieldLabel = nullptr;
    QLabel *m_subjectCounter = nullptr;
    QLabel *m_subjectMessage = nullptr;
    QLabel *m_deviceFieldLabel = nullptr;
    QLabel *m_deviceCounter = nullptr;
    QLabel *m_deviceMessage = nullptr;
    QLineEdit *m_subjectInput = nullptr;
    QLineEdit *m_deviceInput = nullptr;
    QPushButton *m_subjectSubmit = nullptr;
    QPushButton *m_subjectCancel = nullptr;
    QPushButton *m_deviceSubmit = nullptr;
    QPushButton *m_deviceCancel = nullptr;
    QScrollArea *m_subjectScroll = nullptr;
    QScrollArea *m_deviceScroll = nullptr;
    QWidget *m_subjectListHost = nullptr;
    QWidget *m_deviceListHost = nullptr;
    qint64 m_editingSubjectId = -1;
    qint64 m_editingDeviceId = -1;
};

} // namespace pulselab::ui
