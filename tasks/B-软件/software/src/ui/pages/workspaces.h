#pragma once

#include "ui/pages/page.h"

#include <functional>
#include <memory>

namespace pulselab::services {
class AcquisitionService;
class AlertService;
class HistoryService;
struct HistoryFilter;
class MonitoringService;
class ReportService;
class SubjectDeviceService;
}

namespace pulselab::ui {

/**
 * Real, database-backed workspaces for steps 07–11. They are plain
 * QObject-derived PreviewPage subclasses without their own Q_OBJECT macro, so
 * they use the same build model as the existing hand-moc UI library.
 */
class ConnectionPage;

class MonitoringWorkspace final : public PreviewPage {
public:
    MonitoringWorkspace(services::MonitoringService &monitoring,
                         services::AcquisitionService &acquisition,
                         services::AlertService &alerts,
                         services::SubjectDeviceService &directory,
                         QWidget *parent = nullptr);
    ~MonitoringWorkspace() override;
    void bindConnection(ConnectionPage &page);
    void refreshSubjects();
    void showEvent(QShowEvent *event) override;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

class AlertsWorkspace final : public PreviewPage {
public:
    explicit AlertsWorkspace(services::AlertService &alerts,
                             QWidget *parent = nullptr);
    ~AlertsWorkspace() override;
    std::function<void(qint64)> openHistory;
    std::function<void(const services::HistoryFilter &)> openAlertReport;
    void showEvent(QShowEvent *event) override;
    void setOperatorLabel(const QString &label);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

class HistoryWorkspace final : public PreviewPage {
public:
    HistoryWorkspace(services::HistoryService &history,
                     services::SubjectDeviceService &directory,
                     QWidget *parent = nullptr);
    ~HistoryWorkspace() override;
    std::function<void(const services::HistoryFilter &)> openAlertReport;
    void openSession(qint64 id);
    void browseSubject(qint64 id);
    qint64 selectedSession() const;
    void showEvent(QShowEvent *event) override;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

class ReportWorkspace final : public PreviewPage {
public:
    ReportWorkspace(services::ReportService &reports,
                    services::SubjectDeviceService &directory,
                    QWidget *parent = nullptr);
    ~ReportWorkspace() override;
    void openAlertReport(const services::HistoryFilter &filter);
    void openSession(qint64 id);
    void showEvent(QShowEvent *event) override;
    void setOperatorLabel(const QString &label);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace pulselab::ui
