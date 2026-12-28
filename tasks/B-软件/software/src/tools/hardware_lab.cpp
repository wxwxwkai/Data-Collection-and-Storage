// 仅使用独立教学库，复用正式六页工作台与业务服务，不访问原账号库。
#include "services/acquisition_service.h"
#include "services/monitoring_service.h"
#include "services/monitoring_analytics.h"
#include "services/subject_device_service.h"
#include "ui/main_window.h"
#include "ui/theme.h"
#include <QApplication>
#include <QDateTime>
#include <QStandardPaths>
#include <QComboBox>
#include <QMessageBox>
#include <QDesktopServices>
#include <QUrl>
#include <QPushButton>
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
    services::SubjectDeviceService directory(*db);
    services::AcquisitionService acquisition(*db);
    services::MonitoringService monitoring(*db);
    services::AlertService alerts(*db);
    services::HistoryService history(*db);
    services::ReportService reports(*db);
    const auto now=QDateTime::currentMSecsSinceEpoch();
    if(directory.subjects().isEmpty() && !directory.createSubject("教学组01",now))return 2;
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
    ui::MainWindow window(&directory,&acquisition,&monitoring,&alerts,&history,&reports);
    window.setAccountBadge("教学联调","独立本地库");
    window.setWindowTitle("脉迹 PulseLab · ESP32 实板联调 · 独立教学库");
    // 独立联调版不使用登录账号，侧栏入口打开本机教学数据目录。
    if(auto *badge=window.findChild<QPushButton*>("userMenuButton")){
        badge->setToolTip("打开本地教学数据目录");
        badge->setAccessibleDescription("打开本地教学数据目录");
    }
    QObject::connect(&window,&ui::MainWindow::accountMenuRequested,&window,[&]{
        if(!QDesktopServices::openUrl(QUrl::fromLocalFile(root)))window.showToast("无法打开教学数据目录");
    });
    window.navigateTo(2);
    auto *devices=window.findChild<QComboBox*>("monitoringDeviceCombo");
    auto *port=window.findChild<QComboBox*>("hardwarePort");
    auto *preview=window.findChild<QPushButton*>("monitoringStartButton");
    if(!devices || !port || !preview)return 4;
    devices->setCurrentIndex(devices->findData(-2));
    window.showMaximized();
    const auto args=app.arguments();
    if(args.size()==3 && args[1]=="--preview"){
        port->setCurrentText(args[2]);
        QTimer::singleShot(450,preview,&QPushButton::click);
    }
    return app.exec();
}
