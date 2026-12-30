#pragma once

#include "services/auth_service.h"

#include <QMainWindow>
#include <QStringList>
#include <QVector>

class QLabel;
class QStackedWidget;
class QTimer;

namespace pulselab::services {
class AcquisitionService;
class AlertService;
class HistoryService;
class MonitoringService;
class ReportService;
class SubjectDeviceService;
}

namespace pulselab::ui {

class PreviewPage;
class AlertsWorkspace;
class ReportWorkspace;
class Sidebar;

// The single native shell. It owns the sidebar, the six preview pages, and a
// transient toast for actions that intentionally stay unwired in this stage.
class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    // Supplying a real local directory activates the step-04 management page.
    // Without it the no-database preview remains available to isolated tests.
    explicit MainWindow(services::SubjectDeviceService *directory = nullptr,
                        services::AcquisitionService *acquisition = nullptr,
                        services::MonitoringService *monitoring = nullptr,
                        services::AlertService *alerts = nullptr,
                        services::HistoryService *history = nullptr,
                        services::ReportService *reports = nullptr,
                        services::AuthService *auth = nullptr,
                        services::AccountRole role = services::AccountRole::Admin,
                        qint64 accountId = -1,
                        QWidget *parent = nullptr);

    int currentPageIndex() const;
    int pageCount() const;
    QStringList pageTitles() const;
    void setAccountBadge(const QString &nickname, const QString &roleLabel);

public slots:
    void navigateTo(int index);
    void showToast(const QString &message);

signals:
    void accountMenuRequested();

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void positionToast();

    Sidebar *m_sidebar = nullptr;
    QStackedWidget *m_stack = nullptr;
    QVector<PreviewPage *> m_pages;
    QLabel *m_toast = nullptr;
    QTimer *m_toastTimer = nullptr;
    AlertsWorkspace *m_alerts = nullptr;
    ReportWorkspace *m_reports = nullptr;
};

} // namespace pulselab::ui
