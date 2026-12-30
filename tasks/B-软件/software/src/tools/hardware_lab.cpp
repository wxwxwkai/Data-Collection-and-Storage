// 仅使用独立教学库，复用正式六页工作台与业务服务，不访问原账号库。
#include "services/acquisition_service.h"
#include "services/monitoring_service.h"
#include "services/monitoring_analytics.h"
#include "services/subject_device_service.h"
#include "ui/application_controller.h"
#include "ui/theme.h"
#include <QApplication>
#include <QDateTime>
#include <QStandardPaths>
#include <QComboBox>
#include <QMessageBox>
#include <QDesktopServices>
#include <QUrl>
#include <QPushButton>
#include <QShortcut>
#include <QTimer>

int main(int argc,char **argv)
{
    using namespace pulselab;
    QApplication app(argc,argv);
    app.setApplicationName("PulseLabHardware");
    ui::theme::apply(app);
    const auto root=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/Teaching";
    storage::StorageError err;
    auto db=storage::Database::open(storage::StorageLocations::fromRoot(root),&err);
    if(!db){QMessageBox::critical(nullptr,"教学库",err.message);return 1;}
    services::AuthService auth(*db);
    services::SubjectDeviceService directory(*db);
    services::AcquisitionService acquisition(*db);
    services::MonitoringService monitoring(*db);
    services::AlertService alerts(*db);
    services::HistoryService history(*db);
    services::ReportService reports(*db);
    const auto now=QDateTime::currentMSecsSinceEpoch();
    auto config=domain::defaultAcquisitionConfig();
    config.hrWindowMs=6000;config.filterWindowSamples=7;
    const auto previous=acquisition.latestConfig();
    if(!previous){
        if(!acquisition.saveConfig(config,now,"实板教学默认参数").ok)return 3;
    }else if(previous->config.hrWindowMs==8000 && !previous->snapshot.hrParamsJson.contains("calibration")){
        // 仅为旧教学库追加一次六秒配置，保留原始历史和其他已选参数。
        config=previous->config;
        config.hrWindowMs=6000;
        if(!acquisition.saveConfig(config,now,"实板六秒预热与校准参数").ok)return 3;
    }
    ui::ApplicationController controller(auth, &directory, &acquisition, &monitoring,
                                         &alerts, &history, &reports);
    controller.loginWindow()->setWindowTitle("脉迹 PulseLab · 实板联调登录 · 独立教学库");
    const auto args = app.arguments();
    bool previewPending = args.size() == 3 && args[1] == "--preview";
    QObject::connect(&controller, &ui::ApplicationController::signedIn, &app, [&] {
        auto *window = controller.mainWindow();
        window->setWindowTitle("脉迹 PulseLab · ESP32 实板联调 · 独立教学库");
        // 账号按钮用于管理账号和退出登录，快捷键保留教学目录入口。
        auto *openFolder = new QShortcut(QKeySequence("Ctrl+Shift+D"), window);
        QObject::connect(openFolder, &QShortcut::activated, window, [window, root] {
            if (!QDesktopServices::openUrl(QUrl::fromLocalFile(root)))
                window->showToast("无法打开教学数据目录");
        });
        window->navigateTo(2);
        auto *devices = window->findChild<QComboBox*>("monitoringDeviceCombo");
        auto *port = window->findChild<QComboBox*>("hardwarePort");
        auto *preview = window->findChild<QPushButton*>("monitoringStartButton");
        if (!devices || !port || !preview) {
            app.exit(4);
            return;
        }
        devices->setCurrentIndex(devices->findData(-2));
        window->showMaximized();
        if (previewPending) {
            previewPending = false;
            port->setCurrentText(args[2]);
            QTimer::singleShot(450, preview, &QPushButton::click);
        }
    });
    controller.start();
    return app.exec();
}
