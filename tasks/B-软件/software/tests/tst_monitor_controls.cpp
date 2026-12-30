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
#include <QDateTimeEdit>
#include <QApplication>
#include <QPushButton>
#include <QSpinBox>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <QTableWidget>
#include <QSlider>
#include <QFile>
#include <QDir>
#include <cmath>

using namespace pulselab;
namespace {
std::atomic<int> starts{0},stops{0};
std::atomic<bool> skipFrame{false};
std::atomic<int> spikeSamples{0};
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
        if(skipFrame.exchange(false)){++p.seq;continue;}
        const bool spike=spikeSamples.load()>0;
        if(spike)--spikeSamples;
        const int value=spike?3500:qRound(1850+320*std::sin(7.85398163*p.seq/p.hz));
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
        QTemporaryDir tmp(QCoreApplication::applicationDirPath() + "/controls-test-XXXXXX");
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
        QVERIFY(!window.findChild<QCheckBox*>("hardwareConsent"));
        QVERIFY(!window.findChild<QCheckBox*>("connectionConsent"));
        auto duration=window.findChild<QSpinBox*>("durationSeconds");
        auto port=window.findChild<QComboBox*>("hardwarePort");
        QVERIFY(start && pause && stop && mode && duration && port);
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
        QVERIFY(!duration->isVisible());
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
        QTRY_VERIFY2(!service.isRunning() && start->isEnabled(),qPrintable(service.snapshot().state+service.snapshot().message));
        QCOMPARE(stops.load(),2);
        QCOMPARE(count("SELECT count(*) FROM sessions"),0);
        QCOMPARE(count("SELECT count(*) FROM calibration_records"),0);
        QVERIFY(directory.createSubject("测试组",1000));
        window.navigateTo(0);
        capture("directory");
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
        QVERIFY(duration->isVisible() && start->isEnabled());
        capture("measure");
        QVERIFY(start->isEnabled());
        const int durationSeconds=qEnvironmentVariableIsSet("PULSE_TEST_FULL_MINUTE")?60:10;
        duration->setValue(durationSeconds);
        QTest::mouseClick(start,Qt::LeftButton);
        QTRY_COMPARE(stop->text(),QString("取消校准"));
        QTest::mouseClick(stop,Qt::LeftButton);
        QTRY_VERIFY(!service.isRunning() && mode->isEnabled());
        QCOMPARE(count("SELECT count(*) FROM calibration_records WHERE outcome_code='CANCEL'"),1);
        QCOMPARE(count("SELECT count(*) FROM sessions"),0);
        window.navigateTo(1);
        auto *preview=button("connectPreview");
        capture("connection");
        QTRY_VERIFY2(preview->isEnabled(),qPrintable(QString("%1 active=%2 running=%3 notice=%4 visible=%5")
           .arg(service.snapshot().state).arg(service.monitoringActive()).arg(service.isRunning())
           .arg(window.findChild<QLabel*>("connectionNoticeLabel")->text()).arg(preview->isVisible())));
        preview->click();
        QTRY_COMPARE(service.snapshot().state,QString("PREVIEW"));
        QTest::qWait(400);
        capture("liveConnection");
        auto *calibrate=button("connectionCalibrate");
        QTRY_VERIFY(calibrate->isEnabled());
        calibrate->click();
        QTRY_COMPARE(service.snapshot().state,QString("CHECKING"));
        window.navigateTo(2);
        QTRY_COMPARE_WITH_TIMEOUT(start->text(),QString("确认并采集"),9500);
        QCOMPARE(count("SELECT count(*) FROM sessions"),0);
        QVERIFY(window.findChild<QLabel*>("warmupText")->text().contains("501 / 501"));
        capture("review");
        QTest::mouseClick(start,Qt::LeftButton);
        QTRY_VERIFY(pause->isEnabled() && service.snapshot().rawPersisted>10);
        skipFrame=true;
        QTRY_VERIFY(service.snapshot().gapsDetected>0);
        QVERIFY(count("SELECT count(*) FROM board_events WHERE category='通信缺口'")>0);
        QCOMPARE(count("SELECT count(*) FROM board_measurements WHERE port='COM7'"),1);
        QTest::mouseClick(pause,Qt::LeftButton);
        QTRY_COMPARE(service.snapshot().state,QString("PAUSED"));
        QTRY_COMPARE(pause->text(),QString("继续采集"));
        n=service.snapshot().rawPersisted;
        QTest::qWait(400);
        QCOMPARE(service.snapshot().rawPersisted,n);
        QTest::mouseClick(pause,Qt::LeftButton);
        QTRY_VERIFY(service.snapshot().rawPersisted>n);
        QTRY_VERIFY_WITH_TIMEOUT(service.snapshot().heartRateBpm.has_value(),8000);
        // 在正式记录中反复注入短暂突跳，观察异常期间和恢复后的窗口进度。
        // 前面主动丢了一帧，比较预热前后的事件增量，避免把通信故障算作突跳。
        const auto signalEvents=count("SELECT count(*) FROM board_events WHERE category='信号异常'");
        QVERIFY(signalEvents>=0);
        const int bursts=durationSeconds==60?5:1;
        for(int i=0;i<bursts;++i){
            if(i)QTest::qWait(9500);
            spikeSamples=30;
            QTRY_VERIFY_WITH_TIMEOUT(service.snapshot().qualityMessage.contains("信号波动"),1000);
            auto held=service.snapshot();
            QVERIFY(!held.heartRateBpm && held.resetReason.isEmpty());
            QCOMPARE(held.collected,held.windowSamples);
            QTRY_VERIFY_WITH_TIMEOUT(service.snapshot().heartRateBpm.has_value(),1200);
            QCOMPARE(service.snapshot().collected,600);
        }
        QTRY_VERIFY_WITH_TIMEOUT(!service.isRunning(),durationSeconds*1000);
        QVERIFY(service.snapshot().elapsedMs>=durationSeconds*1000);
        QCOMPARE(count("SELECT count(*) FROM board_events WHERE category='信号异常'"),signalEvents);
        QCOMPARE(count("SELECT count(*) FROM raw_samples WHERE raw_adc=3500"),30*bursts);
        QCOMPARE(service.snapshot().state,QString("COMPLETED"));
        QCOMPARE(count("SELECT count(*) FROM calibration_records WHERE outcome_code='CHECK_OK'"),1);
        QCOMPARE(count("SELECT count(*) FROM sessions WHERE status='COMPLETED'"),1);
        QVERIFY(count("SELECT count(*) FROM processed_results WHERE result_status='OK'")>0);
        QVERIFY(!service.snapshot().heartRateBpm.has_value());
        QCOMPARE(starts.load(),stops.load());
        capture("completed");
        window.navigateTo(3);
        capture("alerts");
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
        const auto events=history.events(0,QDateTime::currentMSecsSinceEpoch()+1);
        QVERIFY(!events.isEmpty());
        QVERIFY(alerts.confirmEvent(events.first().eventId,"检查员"));
        QVERIFY(!alerts.confirmEvent(events.first().eventId,"检查员"));
        const auto stored=history.measurements();
        QCOMPARE(stored.size(),1);
        QVERIFY(stored.first().valid>0 && stored.first().port=="COM7");
        QVERIFY(!history.waveform(stored.first().id,stored.first().start,stored.first().end).isEmpty());
        auto *table = window.findChild<QTableWidget*>("alertsTable");
        QVERIFY(table && table->rowCount() >= 2);
        QVERIFY(!button("alertHistory")->isEnabled());
        table->selectRow(0);
        button("alertReport")->click();
        QCOMPARE(window.currentPageIndex(), 5);
        QCOMPARE(window.findChild<QComboBox*>("reportFormatCombo")->currentData().toString(), "ALERTS");
        QCOMPARE(window.findChild<QSpinBox*>("exportSession")->value(), int(stored.first().id));
        window.navigateTo(3);
        table->selectRow(table->rowCount() - 1);
        button("alertHistory")->click();
        QCOMPARE(window.currentPageIndex(), 4);
        QCOMPARE(window.findChild<QSpinBox*>("historySession")->value(), int(stored.first().id));
        capture("history");
        bool viewed=false;
        QTimer::singleShot(150,[&]{
            auto *browser=QApplication::activeModalWidget();
            if(!browser || browser->objectName()!="measurementBrowser")return;
            const auto root=qEnvironmentVariable("PULSE_CONTROLS_SHOTS");
            if(!root.isEmpty())browser->grab().save(root+"/list.png");
            QTimer::singleShot(100,[&]{
                auto *dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if(!dialog)return;
                auto *slider=dialog->findChild<QSlider*>("historyWavePosition");
                if(slider){
                    slider->setValue(1000);
                    viewed=true;
                    const auto path=qEnvironmentVariable("PULSE_CONTROLS_SHOTS");
                    if(!path.isEmpty())dialog->grab().save(path+"/wave.png");
                }
                dialog->accept();
            });
            browser->findChild<QPushButton*>("openWave")->click();
            browser->findChild<QPushButton*>("chooseRecord")->click();
        });
        button("browseMeasurements")->click();
        QVERIFY(viewed);
        QCOMPARE(window.findChild<QSpinBox*>("historySession")->value(),int(stored.first().id));
        QVERIFY(!window.findChild<QComboBox*>("historyOrigin"));
        button("historyQueryButton")->click();
        QVERIFY(window.findChild<QLabel*>("historyMessage")->text().contains("已从 SQLite"));
        auto *dayButton = button("historyQuick24");
        auto *historySession = window.findChild<QSpinBox*>("historySession");
        auto *historyBucket = window.findChild<QComboBox*>("historyBucketCombo");
        auto *historyFrom = window.findChild<QDateTimeEdit*>("historyFromEdit");
        auto *historyTo = window.findChild<QDateTimeEdit*>("historyToEdit");
        QVERIFY(dayButton && historySession && historyBucket && historyFrom && historyTo);
        const auto originalFrom = historyFrom->dateTime();
        const auto originalTo = historyTo->dateTime();
        const auto originalBucket = historyBucket->currentData();
        dayButton->click();
        QCOMPARE(historySession->value(), 0);
        QCOMPARE(historyBucket->currentData().toInt(), 60000);
        QCOMPARE(dayButton->text(), QStringLiteral("返回原图"));
        dayButton->click();
        QCOMPARE(dayButton->text(), QStringLiteral("近24小时"));
        QCOMPARE(historySession->value(), int(stored.first().id));
        QCOMPARE(historyFrom->dateTime(), originalFrom);
        QCOMPARE(historyTo->dateTime(), originalTo);
        QVERIFY(historyTo->property("edited").toBool());
        QCOMPARE(historyBucket->currentData(), originalBucket);
        QVERIFY(button("exportSelected")->isEnabled());
        // 从分钟汇总进入快捷范围后，回退应得到单次测量的秒级曲线。
        for (int id : {int(stored.first().id), 0}) {
            historySession->setValue(id);
            historyBucket->setCurrentIndex(historyBucket->findData(60000));
            button("historyQueryButton")->click();
            dayButton->click();
            dayButton->click();
            QCOMPARE(historySession->value(), int(stored.first().id));
            QCOMPARE(historyBucket->currentData().toInt(), 1000);
            QCOMPARE(historyFrom->dateTime(), originalFrom);
            QCOMPARE(historyTo->dateTime(), originalTo);
            QVERIFY(window.findChild<QLabel*>("historyMessage")->text().contains("已从 SQLite"));
        }
        dayButton->click();
        for (auto *b : window.findChildren<QPushButton*>()) {
            if (b->text() != "近7天") continue;
            b->click();
            QCOMPARE(dayButton->text(), QStringLiteral("近24小时"));
            QCOMPARE(window.findChild<QSpinBox*>("historySession")->value(), 0);
            QVERIFY(window.findChild<QLabel*>("historyMessage")->text().contains("已从 SQLite"));
        }
        button("historyAlertReport")->click();
        QCOMPARE(window.currentPageIndex(), 5);
        QCOMPARE(window.findChild<QSpinBox*>("exportSession")->value(), 0);
        QCOMPARE(window.findChild<QDateTimeEdit*>("reportFromEdit")->dateTime(),
                 window.findChild<QDateTimeEdit*>("historyFromEdit")->dateTime());
        window.findChild<QLineEdit*>("reportExportDirEdit")->setText(tmp.filePath("week"));
        button("reportExportButton")->click();
        QVERIFY(window.findChild<QLabel*>("reportMessageLabel")->text().contains("导出成功"));
        button("openLastReport")->click();
        QTRY_COMPARE(window.currentPageIndex(),5);
        QCOMPARE(window.findChild<QSpinBox*>("exportSession")->value(),int(stored.first().id));
        capture("report");
        QVERIFY(!window.findChild<QLabel*>("reportWavePreview")->pixmap().isNull());
        services::HistoryFilter excluded;
        excluded.origin="SIMULATED";
        excluded.toUtcMs=1000;
        QVERIFY(!history.validate(excluded));
        QVERIFY(!window.findChild<QComboBox*>("reportOrigin"));
        window.findChild<QLineEdit*>("reportExportDirEdit")->setText(tmp.path());
        auto fmt=window.findChild<QComboBox*>("reportFormatCombo");
        for(QString kind:{"PDF","CSV","RAW","PROCESSED","ALERTS"}){
            fmt->setCurrentIndex(fmt->findData(kind));
            button("reportExportButton")->click();
            QVERIFY(window.findChild<QLabel*>("reportMessageLabel")->text().contains("导出成功"));
        }
        QCOMPARE(count("SELECT count(*) FROM export_records WHERE status='SUCCESS'"),6);
        for(QString kind:{"raw","processed","alerts"}){
            const auto files=QDir(tmp.path()).entryList({"*_"+kind+"_*.csv"},QDir::Files);
            QCOMPARE(files.size(),1);
            QFile file(tmp.filePath(files.first()));
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto data=file.readAll();
            QVERIFY(!data.contains("SIMULATED"));
            QCOMPARE(data.contains("RAW,"),kind=="raw");
            QCOMPARE(data.contains("PROCESSED,"),kind=="processed");
            QCOMPARE(data.contains("ALERT,"),kind=="alerts");
            QCOMPARE(data.contains("EVENT,"),kind=="alerts");
        }
    }
};
QTEST_MAIN(MonitorControls)
#include "tst_monitor_controls.moc"
