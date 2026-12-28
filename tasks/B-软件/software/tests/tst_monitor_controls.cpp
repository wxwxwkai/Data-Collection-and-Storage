// 仅供离屏测试。串口收发使用合成帧，数据库由临时目录隔离。
#include "datasource/esp32_source.h"
#include "services/acquisition_service.h"
#include "services/monitoring_analytics.h"
#include "services/monitoring_service.h"
#include "services/subject_device_service.h"
#include "ui/main_window.h"
#include "ui/theme.h"
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QDoubleSpinBox>
#include <QDialog>
#include <QApplication>
#include <QPushButton>
#include <QSpinBox>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>

using namespace pulselab;
namespace {
std::atomic<int> starts{0},stops{0};
struct MemoryPort {
    int seq=0, hz=100;
    bool active=false;
    QElapsedTimer clock;
    int first=0;
};
}
namespace pulselab::datasource {
bool Esp32Source::openPort(QString *why)
{
    if(m_port!="COM5" && m_port!="COM7"){*why="测试端口不可用";return false;}
    handle=new MemoryPort;
    return true;
}
void Esp32Source::closePort(){delete static_cast<MemoryPort*>(handle);handle=nullptr;}
bool Esp32Source::sendWire(const QByteArray &wire)
{
    auto &p=*static_cast<MemoryPort*>(handle);
    const auto f=decode(wire);
    if(f.size()<4)return false;
    if(f[3]=="HELLO"){
        buffer+=encode("I,1,"+f[2]+",PLS00001,1234ABCD,1.2.0,100,0,1000");
        return true;
    }
    if(f[3]=="RATE")p.hz=f.at(4).toInt();
    else if(f[3]=="START"){++starts;p.active=true;p.clock.start();p.first=p.seq;}
    else if(f[3]=="STOP"){++stops;p.active=false;}
    else return false;
    buffer+=encode("A,1,"+f[2]+","+f[3]+","+QByteArray::number(p.hz)+","+(p.active?"1":"0")+","+QByteArray::number(p.seq));
    return true;
}
bool Esp32Source::readAvailable()
{
    auto &p=*static_cast<MemoryPort*>(handle);
    while(p.active && p.seq-p.first<p.clock.elapsed()*p.hz/1000){
        const int value=qRound(1850+320*std::sin(7.85398163*p.seq/p.hz));
        buffer+=encode("D,1,1234ABCD,"+QByteArray::number(p.seq)+","+QByteArray::number(1000000LL*(p.seq+1)/p.hz)+","+QByteArray::number(value)+",0");
        ++p.seq;
    }
    return true;
}
}

class MonitorControls final:public QObject {
    Q_OBJECT
private slots:
    void clickThrough(){
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        auto db=storage::Database::open(storage::StorageLocations::fromRoot(tmp.path()));
        QVERIFY(db);
        services::SubjectDeviceService directory(*db);
        services::AcquisitionService acquisition(*db);
        services::MonitoringService service(*db);
        services::AlertService alerts(*db);
        services::HistoryService history(*db);
        services::ReportService reports(*db);
        auto cfg=domain::defaultAcquisitionConfig();
        cfg.checkSeconds=5;cfg.settleSeconds=1;cfg.hrWindowMs=6000;
        QVERIFY(acquisition.saveConfig(cfg).ok);
        ui::theme::apply(*qApp);
        ui::MainWindow window(&directory,&acquisition,&service,&alerts,&history,&reports);
        window.navigateTo(2);
        window.show();
        auto button=[&](const char *name){return window.findChild<QPushButton*>(name);};
        auto start=button("monitoringStartButton"),pause=button("monitoringPauseButton"),stop=button("monitoringStopButton");
        auto mode=window.findChild<QComboBox*>("hardwareMode");
        auto check=window.findChild<QCheckBox*>("hardwareConsent");
        auto duration=window.findChild<QSpinBox*>("durationSeconds");
        auto port=window.findChild<QComboBox*>("hardwarePort");
        QVERIFY(start && pause && stop && mode && check && duration && port);
        auto count=[&](QString sql){
            QSqlQuery q(db->connection());
            if(!q.exec(sql)||!q.next())return -1;
            return q.value(0).toInt();
        };
        auto capture=[&](QString name){
            QTest::qWait(110);
            const auto dir=qEnvironmentVariable("PULSE_CONTROLS_SHOTS");
            if(!dir.isEmpty())QVERIFY(window.grab().save(dir+"/"+name+".png"));
        };
        QTRY_VERIFY(start->isEnabled() && !pause->isEnabled() && !stop->isEnabled());
        QCOMPARE(start->text(),QString("开始预览"));
        QVERIFY(!check->isVisible() && !duration->isVisible());
        QTest::mouseClick(start,Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(service.snapshot().heartRateBpm.has_value(),8500);
        QVERIFY(pause->isEnabled() && !start->isEnabled());
        capture("preview");
        QTest::mouseClick(pause,Qt::LeftButton);
        QTRY_COMPARE(pause->text(),QString("继续采集"));
        QCOMPARE(stops.load(),1);
        QVERIFY(!service.snapshot().heartRateBpm);
        auto n=service.snapshot().samplesReceived;
        QTest::qWait(700);
        QCOMPARE(service.snapshot().samplesReceived,n);
        QCOMPARE(service.snapshot().state,QString("PREVIEW_PAUSED"));
        QTest::mouseClick(pause,Qt::LeftButton);
        QTRY_VERIFY(service.snapshot().samplesReceived>n);
        QVERIFY(service.snapshot().collected<600 && !service.snapshot().heartRateBpm);
        QCOMPARE(starts.load(),2);
        QTest::mouseClick(stop,Qt::LeftButton);
        QTRY_VERIFY(!service.isRunning() && start->isEnabled());
        QCOMPARE(stops.load(),2);
        QCOMPARE(count("SELECT count(*) FROM sessions"),0);
        QCOMPARE(count("SELECT count(*) FROM calibration_records"),0);
        QVERIFY(directory.createSubject("测试组",1000));
        window.navigateTo(0);
        window.navigateTo(3);
        window.findChild<QDoubleSpinBox*>("alertLower")->setValue(85);
        window.findChild<QDoubleSpinBox*>("alertUpper")->setValue(150);
        window.findChild<QSpinBox*>("alertDuration")->setValue(1);
        window.findChild<QCheckBox*>("alertEnabled")->setChecked(true);
        button("alertSaveRuleButton")->click();
        QVERIFY(alerts.latestRule().has_value());
        window.navigateTo(2);
        mode->setCurrentIndex(mode->findData("MEASURE"));
        port->setCurrentText("COM7");
        QVERIFY(check->isVisible() && duration->isVisible() && !start->isEnabled());
        capture("measure");
        QTest::mouseClick(check,Qt::LeftButton,Qt::NoModifier,QPoint(12,check->height()/2));
        QVERIFY(start->isEnabled());
        duration->setValue(10);
        QTest::mouseClick(start,Qt::LeftButton);
        QTRY_COMPARE(stop->text(),QString("取消校准"));
        QTest::mouseClick(stop,Qt::LeftButton);
        QTRY_VERIFY(!service.isRunning() && mode->isEnabled());
        QCOMPARE(count("SELECT count(*) FROM calibration_records WHERE outcome_code='CANCEL'"),1);
        QCOMPARE(count("SELECT count(*) FROM sessions"),0);
        QVERIFY(!check->isChecked());
        QTest::mouseClick(check,Qt::LeftButton,Qt::NoModifier,QPoint(12,check->height()/2));
        QTest::mouseClick(start,Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(start->text(),QString("确认并采集"),9500);
        QCOMPARE(count("SELECT count(*) FROM sessions"),0);
        QVERIFY(window.findChild<QLabel*>("warmupText")->text().contains("501 / 501"));
        capture("review");
        QTest::mouseClick(start,Qt::LeftButton);
        QTRY_VERIFY(pause->isEnabled() && service.snapshot().rawPersisted>10);
        QTest::mouseClick(pause,Qt::LeftButton);
        QTRY_COMPARE(service.snapshot().state,QString("PAUSED"));
        QTRY_COMPARE(pause->text(),QString("继续采集"));
        n=service.snapshot().rawPersisted;
        QTest::qWait(400);
        QCOMPARE(service.snapshot().rawPersisted,n);
        QTest::mouseClick(pause,Qt::LeftButton);
        QTRY_VERIFY(service.snapshot().rawPersisted>n);
        QTRY_VERIFY_WITH_TIMEOUT(!service.isRunning(),13000);
        QCOMPARE(service.snapshot().state,QString("COMPLETED"));
        QCOMPARE(count("SELECT count(*) FROM calibration_records WHERE outcome_code='CHECK_OK'"),1);
        QCOMPARE(count("SELECT count(*) FROM sessions WHERE status='COMPLETED'"),1);
        QVERIFY(count("SELECT count(*) FROM processed_results WHERE result_status='OK'")>0);
        QVERIFY(!service.snapshot().heartRateBpm.has_value());
        QCOMPARE(starts.load(),stops.load());
        window.navigateTo(3);
        button("alertRefreshButton")->click();
        QVERIFY(count("SELECT count(*) FROM alerts")>0);
        auto confirm=button("alertConfirmAction");
        QVERIFY(confirm);
        QTimer::singleShot(100,[]{
            auto *dialog=QApplication::activeModalWidget();
            if(!dialog)return;
            dialog->findChild<QLineEdit*>("alertAcknowledgedByEdit")->setText("测试员");
            for(auto *b:dialog->findChildren<QPushButton*>())if(b->text()=="确认已处理"){b->click();break;}
        });
        QTimer::singleShot(2500,[]{if(auto *d=qobject_cast<QDialog*>(QApplication::activeModalWidget()))d->reject();});
        confirm->click();
        QCOMPARE(count("SELECT count(*) FROM alert_acks"),1);
        window.navigateTo(4);
        window.findChild<QComboBox*>("historyOrigin")->setCurrentIndex(1);
        button("historyQueryButton")->click();
        QVERIFY(window.findChild<QLabel*>("historyMessage")->text().contains("已从 SQLite"));
        for(auto *b:window.findChildren<QPushButton*>())
            if(b->text()=="近24小时" || b->text()=="近7天")b->click();
        window.navigateTo(5);
        window.findChild<QComboBox*>("reportOrigin")->setCurrentIndex(1);
        window.findChild<QLineEdit*>("reportExportDirEdit")->setText(tmp.path());
        auto fmt=window.findChild<QComboBox*>("reportFormatCombo");
        for(QString kind:{"PDF","CSV"}){
            fmt->setCurrentIndex(fmt->findData(kind));
            button("reportExportButton")->click();
            QVERIFY(window.findChild<QLabel*>("reportMessageLabel")->text().contains("导出成功"));
        }
        QCOMPARE(count("SELECT count(*) FROM export_records WHERE status='SUCCESS'"),2);
    }
};
QTEST_MAIN(MonitorControls)
#include "tst_monitor_controls.moc"
