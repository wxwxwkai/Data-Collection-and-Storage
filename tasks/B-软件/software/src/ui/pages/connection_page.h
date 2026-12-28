#pragma once

#include "services/acquisition_service.h"
#include "ui/pages/page.h"

#include <optional>

class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QStackedWidget;

namespace pulselab::datasource {
class DataSource;
enum class SourceState;
}

namespace pulselab::services {
class AcquisitionService;
class SubjectDeviceService;
}

namespace pulselab::ui {

class SourceScope;

class ConnectionPage final : public PreviewPage {
public:
    // Kept for the standalone six-page smoke preview and designer capture.
    explicit ConnectionPage(QWidget *parent = nullptr);
    // Production constructor: a native, persisted, hardware-free data source
    // configurator and simulated/replay session controller.
    ConnectionPage(services::AcquisitionService &acquisition,
                   services::SubjectDeviceService &directory,
                   QWidget *parent = nullptr);
    ~ConnectionPage() override;

private:
    void buildPreviewFallback();
    void buildWorkspace(services::AcquisitionService &acquisition,
                        services::SubjectDeviceService &directory);
    domain::AcquisitionConfig configFromEditors() const;
    void applyConfigToEditors(const domain::AcquisitionConfig &config);
    void refreshSavedState(const QString &prefix = QString());
    void updateDirtyState();
    void updateNotice();
    void updateSourceControls(bool sessionActive);
    void startSession();
    void pauseOrResumeSession();
    void stopSession();
    void discardSource();
    void chooseReplayFile();
    void handleSourceState(datasource::SourceState state, const QString &reason);

    services::AcquisitionService *m_acquisition = nullptr;
    services::SubjectDeviceService *m_directory = nullptr;
    std::optional<services::LoadedAcquisitionConfig> m_loaded;
    std::optional<services::FrozenAcquisitionConfig> m_frozen;
    datasource::DataSource *m_source = nullptr;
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
    QComboBox *m_sourceMode = nullptr;
    QComboBox *m_scenario = nullptr;
    QComboBox *m_replay = nullptr;
    QStackedWidget *m_sourceOptions = nullptr;
    QSpinBox *m_seed = nullptr;
    QPushButton *m_chooseReplay = nullptr;
    QPushButton *m_startButton = nullptr;
    QPushButton *m_pauseButton = nullptr;
    QPushButton *m_stopButton = nullptr;
    QLabel *m_monitorState = nullptr;
    QLabel *m_sourceIdentity = nullptr;
    QLabel *m_samplesValue = nullptr;
    QLabel *m_rateValue = nullptr;
    QLabel *m_gapsValue = nullptr;
    QLabel *m_versionValue = nullptr;
    QLabel *m_notice = nullptr;
    bool m_loading = false;
    bool m_dirty = false;
    qint64 m_receivedSamples = 0;
    qint64 m_receivedGaps = 0;
    qint64 m_batches = 0;
};

} // namespace pulselab::ui
