#include "services/auth_service.h"
#include "services/acquisition_service.h"
#include "services/monitoring_analytics.h"
#include "services/monitoring_service.h"
#include "services/subject_device_service.h"
#include "storage/database.h"
#include "ui/application_controller.h"
#include "ui/theme.h"

#include <QApplication>
#include <QMessageBox>

#include <memory>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("PulseLab"));
    QApplication::setApplicationName(QStringLiteral("PulseLab"));
    QApplication::setApplicationVersion(QStringLiteral("0.2.0"));

    pulselab::ui::theme::apply(app);

    pulselab::storage::StorageError storageError;
    std::unique_ptr<pulselab::storage::Database> database =
        pulselab::storage::Database::open(
            pulselab::storage::StorageLocations::fromEnvironment(), &storageError);
    if (!database) {
        QMessageBox::critical(
            nullptr, QStringLiteral("脉迹 PulseLab"),
            QStringLiteral("无法打开本地数据，程序不能启动。\n\n%1\n%2")
                .arg(storageError.code, storageError.message));
        return 1;
    }

    pulselab::services::AuthService auth(*database);
    pulselab::services::SubjectDeviceService directory(*database);
    pulselab::services::AcquisitionService acquisition(*database);
    pulselab::services::MonitoringService monitoring(*database);
    pulselab::services::AlertService alerts(*database);
    pulselab::services::HistoryService history(*database);
    pulselab::services::ReportService reports(*database);
    pulselab::ui::ApplicationController controller(auth, &directory, &acquisition,
                                                   &monitoring, &alerts, &history, &reports);
    controller.start();
    return app.exec();
}
