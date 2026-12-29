#pragma once

#include "services/acquisition_service.h"
#include "ui/pages/page.h"

#include <optional>

class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QStackedWidget;


namespace pulselab::services {
class MonitoringService;
class AcquisitionService;
class SubjectDeviceService;
}

namespace pulselab::ui {

class SourceScope;

class ConnectionPage final : public PreviewPage {
public:
    // Kept for the standalone six-page smoke preview and designer capture.
    explicit ConnectionPage(QWidget *parent = nullptr);
    ConnectionPage(services::AcquisitionService &acquisition,
                   services::SubjectDeviceService &directory,
                   QWidget *parent = nullptr);
    ~ConnectionPage() override;
    void bindMonitor(services::MonitoringService &, QComboBox &port, QComboBox &subject,
                     QSpinBox &duration, QComboBox &mode,
                     QPushButton &start, QPushButton &stop, QLabel &message);

private:
    void buildPreviewFallback();
    void buildWorkspace(services::AcquisitionService &acquisition,
                        services::SubjectDeviceService &directory);
    domain::AcquisitionConfig configFromEditors() const;
    void applyConfigToEditors(const domain::AcquisitionConfig &config);
    void refreshSavedState(const QString &prefix = QString());
    void updateDirtyState();
    void updateNotice();
    services::AcquisitionService *m_acquisition = nullptr;
    services::SubjectDeviceService *m_directory = nullptr;
    std::optional<services::LoadedAcquisitionConfig> m_loaded;
    SourceScope *m_scope = nullptr;
    QSpinBox *m_rate = nullptr;
    QComboBox *m_filter = nullptr;
    QSpinBox *m_window = nullptr;
    QSpinBox *m_hrWindow = nullptr;
    QSpinBox *m_hrMin = nullptr;
    QSpinBox *m_hrMax = nullptr;
    QSpinBox *m_settle = nullptr;
    QSpinBox *m_check = nullptr;
    QSpinBox *m_span = nullptr;
    QSpinBox *m_tolerance = nullptr;
    QLabel *m_plan = nullptr;
    QLabel *m_versionPill = nullptr;
    QLabel *m_configMessage = nullptr;
    QLabel *m_snapshotInfo = nullptr;
    QPushButton *m_saveButton = nullptr;
    QPushButton *m_defaultsButton = nullptr;
    QComboBox *m_port = nullptr;
    QComboBox *m_subject = nullptr;
    QSpinBox *m_duration = nullptr;
    QPushButton *m_preview = nullptr;
    QPushButton *m_record = nullptr;
    QPushButton *m_disconnect = nullptr;
    QLabel *m_status = nullptr;
    QLabel *m_metrics = nullptr;
    QLabel *m_notice = nullptr;
    bool m_loading = false;
    bool m_dirty = false;
};

} // namespace pulselab::ui
