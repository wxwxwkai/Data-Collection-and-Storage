#include "services/subject_device_service.h"
#include "storage/database.h"
#include "storage/storage_error.h"
#include "storage/storage_paths.h"
#include "ui/pages/subject_device_page.h"
#include "ui/theme.h"
#include "tst_directory.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSet>
#include <QSqlQuery>
#include <QUuid>
#include <QtTest>

#include <memory>

using pulselab::services::DirectoryError;
using pulselab::services::DirectoryResult;
using pulselab::services::SubjectDeviceService;
using pulselab::storage::Database;
using pulselab::storage::StorageError;
using pulselab::storage::StorageLocations;
using pulselab::ui::SubjectDevicePage;

namespace {

QString describe(const StorageError &error)
{
    return error.code + QStringLiteral(": ") + error.message;
}

// Keep disposable databases beneath the build tree so the tests also work in
// constrained desktop sandboxes where the host TEMP directory is restricted.
class DirectoryTempDir
{
public:
    DirectoryTempDir()
    {
        static const QString base = [] {
            const QString path = QDir(QCoreApplication::applicationDirPath())
                                     .absoluteFilePath(QStringLiteral("../../directory-test-work"));
            QDir().mkpath(path);
            return path;
        }();
        for (int attempt = 0; attempt < 8 && m_path.isEmpty(); ++attempt) {
            const QString candidate = QDir(base).filePath(
                QStringLiteral("directory-test-%1").arg(
                    QUuid::createUuid().toString(QUuid::Id128).left(12)));
            if (QDir().mkpath(candidate)) {
                m_path = candidate;
            }
        }
    }
    ~DirectoryTempDir()
    {
        if (!m_path.isEmpty()) {
            QDir(m_path).removeRecursively();
        }
    }
    bool isValid() const { return !m_path.isEmpty(); }
    QString filePath(const QString &relative) const { return QDir(m_path).filePath(relative); }

private:
    QString m_path;
};

template <typename T>
T *widget(QObject *root, const char *objectName)
{
    return root ? root->findChild<T *>(QString::fromLatin1(objectName)) : nullptr;
}

bool hasLabelText(const QObject *root, const QString &needle)
{
    for (const QLabel *label : root->findChildren<QLabel *>()) {
        if (label->text().contains(needle)) {
            return true;
        }
    }
    return false;
}

} // namespace

void DirectoryTest::initTestCase()
{
    QApplication::setOrganizationName(QStringLiteral("PulseLab"));
    QApplication::setApplicationName(QStringLiteral("PulseLabDirectoryTests"));
    QApplication::setApplicationVersion(QStringLiteral("0.3.0"));
    pulselab::ui::theme::apply(*qApp);
}

void DirectoryTest::serviceValidatesPersistsAndReopensDirectory()
{
    DirectoryTempDir temp;
    QVERIFY2(temp.isValid(), "Cannot create a disposable directory under the build tree.");
    const StorageLocations locations =
        StorageLocations::fromRoot(temp.filePath(QStringLiteral("directory-root")));
    StorageError error;
    std::unique_ptr<Database> database = Database::open(locations, &error);
    QVERIFY2(database != nullptr, qPrintable(describe(error)));
    auto service = std::make_unique<SubjectDeviceService>(*database);

    // Validation rejects empty, control-character and overlong input without writes.
    const QString alias32 = QStringLiteral("教").repeated(32);
    QCOMPARE(alias32.size(), 32);
    QCOMPARE(service->createSubject(QString(), 1000).error, DirectoryError::InvalidSubjectAlias);
    QCOMPARE(service->createSubject(QStringLiteral(" \t\n "), 1000).error,
             DirectoryError::InvalidSubjectAlias);
    QCOMPARE(service->createSubject(QStringLiteral("bad\nalias"), 1000).error,
             DirectoryError::InvalidSubjectAlias);
    QCOMPARE(service->createSubject(QStringLiteral("bad\talias"), 1000).error,
             DirectoryError::InvalidSubjectAlias);
    QCOMPARE(service->createSubject(alias32 + QStringLiteral("示"), 1000).error,
             DirectoryError::InvalidSubjectAlias);
    QVERIFY(service->subjects().isEmpty());

    // Values are trimmed; case-insensitive uniqueness follows the DB collation.
    const DirectoryResult created = service->createSubject(QStringLiteral("  ") + alias32 + QStringLiteral("  "), 1000);
    QVERIFY2(created.succeeded(), qPrintable(created.message));
    QCOMPARE(service->createSubject(QStringLiteral("CaseAlias"), 1100).error, DirectoryError::None);
    QCOMPARE(service->createSubject(QStringLiteral("casealias"), 1200).error,
             DirectoryError::DuplicateSubjectAlias);
    QCOMPARE(service->subjects().size(), 2);
    QVector<pulselab::storage::Subject> subjects = service->subjects();
    QCOMPARE(subjects.at(0).alias, alias32);
    QVERIFY(subjects.at(0).isActive);
    QCOMPARE(subjects.at(0).createdAtUtcMs, qint64(1000));
    QCOMPARE(subjects.at(0).updatedAtUtcMs, qint64(1000));
    const qint64 firstId = subjects.at(0).id;
    const qint64 secondId = subjects.at(1).id;

    // Renaming keeps creation identity and timestamp, while the revision time is monotonic.
    const QString oldFirstAlias = subjects.at(0).alias;
    QCOMPARE(service->renameSubject(firstId, QStringLiteral(" "), 2000).error,
             DirectoryError::InvalidSubjectAlias);
    QCOMPARE(service->renameSubject(firstId, alias32 + QStringLiteral("示"), 2000).error,
             DirectoryError::InvalidSubjectAlias);
    QCOMPARE(service->renameSubject(firstId, QStringLiteral("cAsEaLiAs"), 2000).error,
             DirectoryError::DuplicateSubjectAlias);
    QCOMPARE(service->subjects().at(0).alias, oldFirstAlias);
    QVERIFY(service->renameSubject(firstId, QStringLiteral(" 第一组受测者 "), 900).succeeded());
    subjects = service->subjects();
    QCOMPARE(subjects.at(0).alias, QStringLiteral("第一组受测者"));
    QCOMPARE(subjects.at(0).createdAtUtcMs, qint64(1000));
    QCOMPARE(subjects.at(0).updatedAtUtcMs, qint64(1000));
    QVERIFY(service->renameSubject(firstId, QStringLiteral("第一组受测者"), 500).succeeded());
    QCOMPARE(service->subjects().at(0).updatedAtUtcMs, qint64(1000));
    QVERIFY(service->renameSubject(firstId, QStringLiteral("第一组受测者"), 2000).succeeded());
    QVERIFY(service->renameSubject(firstId, QStringLiteral("第一组改名"), 2000).succeeded());
    QCOMPARE(service->subjects().at(0).updatedAtUtcMs, qint64(2000));
    QCOMPARE(service->renameSubject(999999, QStringLiteral("不存在"), 2100).error,
             DirectoryError::SubjectNotFound);
    QCOMPARE(service->setSubjectActive(999999, false, 2100).error,
             DirectoryError::SubjectNotFound);

    // Disable is a reversible archive operation, never deletion of the teaching alias.
    QVERIFY(service->setSubjectActive(firstId, false, 1500).succeeded());
    subjects = service->subjects();
    QCOMPARE(subjects.size(), 2);
    QVERIFY(!subjects.at(0).isActive);
    QCOMPARE(subjects.at(0).alias, QStringLiteral("第一组改名"));
    QCOMPARE(subjects.at(0).updatedAtUtcMs, qint64(2000));
    QVERIFY(service->setSubjectActive(firstId, true, 3000).succeeded());
    QVERIFY(service->subjects().at(0).isActive);
    QCOMPARE(service->subjects().at(0).updatedAtUtcMs, qint64(3000));
    QVERIFY(service->setSubjectActive(firstId, true, 100).succeeded());
    QCOMPARE(service->subjects().at(0).updatedAtUtcMs, qint64(3000));
    QCOMPARE(service->subjects().at(1).id, secondId);

    // Database-level state guards also reject a corrupt status even if SQL bypasses the UI.
    QSqlQuery invalidState(database->connection());
    QVERIFY(!invalidState.exec(QStringLiteral("UPDATE subjects SET is_active = 7 WHERE id = %1").arg(firstId)));
    QCOMPARE(service->subjects().at(0).isActive, true);

    // Simulated devices validate display names, generate a clearly synthetic code
    // and never create REAL hardware identities.
    const QString device64 = QStringLiteral("设备").repeated(32);
    QCOMPARE(device64.size(), 64);
    QCOMPARE(service->registerSimulatedDevice(QString(), 4000).error, DirectoryError::InvalidDeviceName);
    QCOMPARE(service->registerSimulatedDevice(QStringLiteral("   "), 4000).error,
             DirectoryError::InvalidDeviceName);
    QCOMPARE(service->registerSimulatedDevice(QStringLiteral("bad\nname"), 4000).error,
             DirectoryError::InvalidDeviceName);
    QCOMPARE(service->registerSimulatedDevice(QStringLiteral("bad\tname"), 4000).error,
             DirectoryError::InvalidDeviceName);
    QCOMPARE(service->registerSimulatedDevice(device64 + QStringLiteral("多"), 4000).error,
             DirectoryError::InvalidDeviceName);
    QVERIFY(service->devices().isEmpty());
    const DirectoryResult firstDevice = service->registerSimulatedDevice(QStringLiteral(" 模拟脉搏采集器 A "), 4000);
    QVERIFY2(firstDevice.succeeded(), qPrintable(firstDevice.message));
    QVERIFY(service->registerSimulatedDevice(QStringLiteral("模拟脉搏采集器 B"), 4100).succeeded());
    QVERIFY(service->registerSimulatedDevice(device64, 4200).succeeded());
    for (int i = 0; i < 8; ++i) {
        QVERIFY(service->registerSimulatedDevice(QStringLiteral("模拟设备 %1").arg(i), 4300 + i).succeeded());
    }
    QVector<pulselab::storage::Device> devices = service->devices();
    QCOMPARE(devices.size(), 11);
    const QRegularExpression codeRule(QStringLiteral("^SIM-[0-9A-F]{6}$"));
    QSet<QString> seenCodes;
    for (const pulselab::storage::Device &device : devices) {
        QVERIFY2(codeRule.match(device.deviceCode).hasMatch(), qPrintable(device.deviceCode));
        QVERIFY(!seenCodes.contains(device.deviceCode));
        seenCodes.insert(device.deviceCode);
        QCOMPARE(device.origin, QStringLiteral("SIMULATED"));
        QVERIFY(device.isActive);
    }
    QCOMPARE(devices.at(0).displayName, QStringLiteral("模拟脉搏采集器 A"));
    QCOMPARE(devices.at(0).createdAtUtcMs, qint64(4000));
    QCOMPARE(devices.at(2).displayName, device64);
    QSqlQuery noReal(database->connection());
    QVERIFY(noReal.exec(QStringLiteral(
        "SELECT COUNT(*) FROM devices WHERE origin <> 'SIMULATED' OR substr(device_code, 1, 4) <> 'SIM-'")));
    QVERIFY(noReal.next());
    QCOMPARE(noReal.value(0).toInt(), 0);

    // Device display names are editable; identity/origin remain what the service generated.
    const qint64 deviceId = devices.at(0).id;
    const QString originalCode = devices.at(0).deviceCode;
    QCOMPARE(service->renameDevice(deviceId, QString(), 5000).error, DirectoryError::InvalidDeviceName);
    QCOMPARE(service->renameDevice(deviceId, QStringLiteral("bad\rname"), 5000).error,
             DirectoryError::InvalidDeviceName);
    QCOMPARE(service->renameDevice(999999, QStringLiteral("不存在"), 5000).error,
             DirectoryError::DeviceNotFound);
    QVERIFY(service->renameDevice(deviceId, QStringLiteral("  模拟采集器·改名  "), 3000).succeeded());
    devices = service->devices();
    QCOMPARE(devices.at(0).displayName, QStringLiteral("模拟采集器·改名"));
    QCOMPARE(devices.at(0).deviceCode, originalCode);
    QCOMPARE(devices.at(0).origin, QStringLiteral("SIMULATED"));
    QCOMPARE(devices.at(0).updatedAtUtcMs, qint64(4000));
    QVERIFY(service->renameDevice(deviceId, QStringLiteral("模拟采集器·改名"), 100).succeeded());
    QCOMPARE(service->devices().at(0).updatedAtUtcMs, qint64(4000));
    QVERIFY(service->renameDevice(deviceId, QStringLiteral("模拟采集器·改名"), 5000).succeeded());
    QVERIFY(service->renameDevice(deviceId, QStringLiteral("模拟采集器·最终"), 5000).succeeded());
    QCOMPARE(service->devices().at(0).updatedAtUtcMs, qint64(5000));
    QCOMPARE(service->setDeviceActive(999999, false, 5100).error, DirectoryError::DeviceNotFound);
    QVERIFY(service->setDeviceActive(deviceId, false, 4500).succeeded());
    devices = service->devices();
    QVERIFY(!devices.at(0).isActive);
    QCOMPARE(devices.at(0).displayName, QStringLiteral("模拟采集器·最终"));
    QCOMPARE(devices.at(0).deviceCode, originalCode);
    QCOMPARE(devices.at(0).updatedAtUtcMs, qint64(5000));
    QVERIFY(service->setDeviceActive(deviceId, true, 6000).succeeded());
    devices = service->devices();
    QVERIFY(devices.at(0).isActive);
    QCOMPARE(devices.at(0).updatedAtUtcMs, qint64(6000));
    QSqlQuery invalidDeviceState(database->connection());
    QVERIFY(!invalidDeviceState.exec(QStringLiteral("UPDATE devices SET is_active = -1 WHERE id = %1").arg(deviceId)));
    QCOMPARE(service->devices().at(0).isActive, true);

    // Cold reopen keeps both edited/disabled archives in their real SQLite order.
    service.reset();
    database.reset();
    database = Database::open(locations, &error);
    QVERIFY2(database != nullptr, qPrintable(describe(error)));
    QVERIFY(!error.isError());
    QCOMPARE(database->schemaVersion(&error), 4);
    service = std::make_unique<SubjectDeviceService>(*database);
    subjects = service->subjects();
    devices = service->devices();
    QCOMPARE(subjects.size(), 2);
    QCOMPARE(subjects.at(0).id, firstId);
    QCOMPARE(subjects.at(0).alias, QStringLiteral("第一组改名"));
    QVERIFY(subjects.at(0).isActive);
    QCOMPARE(subjects.at(0).updatedAtUtcMs, qint64(3000));
    QCOMPARE(subjects.at(1).alias, QStringLiteral("CaseAlias"));
    QCOMPARE(subjects.at(1).isActive, true);
    QCOMPARE(devices.size(), 11);
    QCOMPARE(devices.at(0).id, deviceId);
    QCOMPARE(devices.at(0).displayName, QStringLiteral("模拟采集器·最终"));
    QCOMPARE(devices.at(0).origin, QStringLiteral("SIMULATED"));
    QCOMPARE(devices.at(0).deviceCode, originalCode);
    QVERIFY(devices.at(0).isActive);
    QCOMPARE(devices.at(0).updatedAtUtcMs, qint64(6000));
    QCOMPARE(devices.at(2).displayName, device64);

    // A second service over a fresh empty root starts empty (no demo data is seeded).
    StorageLocations cleanLocations = StorageLocations::fromRoot(temp.filePath(QStringLiteral("fresh-empty-root")));
    std::unique_ptr<Database> clean = Database::open(cleanLocations, &error);
    QVERIFY2(clean != nullptr, qPrintable(describe(error)));
    SubjectDeviceService cleanService(*clean);
    QVERIFY(cleanService.subjects().isEmpty());
    QVERIFY(cleanService.devices().isEmpty());
}

void DirectoryTest::directoryPageCreatesEditsDisablesAndShowsSimulatedSource()
{
    DirectoryTempDir temp;
    QVERIFY2(temp.isValid(), "Cannot create a disposable directory under the build tree.");
    StorageError error;
    std::unique_ptr<Database> database =
        Database::open(StorageLocations::fromRoot(temp.filePath(QStringLiteral("ui-root"))), &error);
    QVERIFY2(database != nullptr, qPrintable(describe(error)));
    SubjectDeviceService service(*database);
    SubjectDevicePage page(service);
    page.resize(1196, 860);
    page.show();
    QVERIFY(QTest::qWaitForWindowExposed(&page));
    QTest::qWait(60);
    QVERIFY(page.isDirectoryConnected());

    auto *subjectInput = widget<QLineEdit>(&page, "subjectAliasInput");
    auto *subjectSubmit = widget<QPushButton>(&page, "subjectSubmitButton");
    auto *subjectMessage = widget<QLabel>(&page, "subjectFormMessage");
    auto *subjectCount = widget<QLabel>(&page, "subjectCountValue");
    auto *subjectScroll = widget<QScrollArea>(&page, "subjectListScroll");
    auto *deviceInput = widget<QLineEdit>(&page, "deviceDisplayNameInput");
    auto *deviceSubmit = widget<QPushButton>(&page, "deviceSubmitButton");
    auto *deviceMessage = widget<QLabel>(&page, "deviceFormMessage");
    auto *deviceCount = widget<QLabel>(&page, "deviceCountValue");
    auto *deviceScroll = widget<QScrollArea>(&page, "deviceListScroll");
    auto *storageValue = widget<QLabel>(&page, "directoryStorageValue");
    QVERIFY(subjectInput && subjectSubmit && subjectMessage && subjectCount && subjectScroll);
    QVERIFY(deviceInput && deviceSubmit && deviceMessage && deviceCount && deviceScroll);
    QVERIFY(storageValue);
    QCOMPARE(subjectCount->text(), QStringLiteral("0"));
    QCOMPARE(deviceCount->text(), QStringLiteral("0"));
    QCOMPARE(storageValue->text(), QStringLiteral("正常"));
    QVERIFY(hasLabelText(&page, QStringLiteral("不采集真实身份证号")));
    QVERIFY(hasLabelText(&page, QStringLiteral("支持 ESP32 串口")));

    // Invalid and duplicate UI input remains visible and never changes the count.
    QTest::mouseClick(subjectSubmit, Qt::LeftButton);
    QCOMPARE(subjectMessage->property("state").toString(), QStringLiteral("error"));
    QVERIFY(subjectMessage->text().contains(QStringLiteral("请输入教学假名")));
    QCOMPARE(subjectCount->text(), QStringLiteral("0"));
    subjectInput->setText(QStringLiteral("教").repeated(33));
    QCOMPARE(widget<QLabel>(&page, "subjectAliasCounter")->text(), QStringLiteral("33 / 32"));
    QTest::mouseClick(subjectSubmit, Qt::LeftButton);
    QCOMPARE(subjectMessage->property("state").toString(), QStringLiteral("error"));
    QVERIFY(subjectMessage->text().contains(QStringLiteral("过长")));
    subjectInput->setText(QStringLiteral("教学受试者甲"));
    QCOMPARE(widget<QLabel>(&page, "subjectAliasCounter")->text(), QStringLiteral("6 / 32"));
    QTest::mouseClick(subjectSubmit, Qt::LeftButton);
    QCOMPARE(subjectMessage->property("state").toString(), QStringLiteral("success"));
    QVERIFY(subjectMessage->text().contains(QStringLiteral("已新增并保存")));
    QCOMPARE(subjectCount->text(), QStringLiteral("1"));
    QVERIFY(subjectInput->text().isEmpty());
    QCOMPARE(service.subjects().size(), 1);
    const qint64 subjectId = service.subjects().first().id;
    QCOMPARE(widget<QLabel>(subjectScroll->widget(), "subjectAlias_1")->text(),
             QStringLiteral("教学受试者甲"));
    subjectInput->setText(QStringLiteral("教学受试者甲"));
    QTest::mouseClick(subjectSubmit, Qt::LeftButton);
    QCOMPARE(subjectMessage->property("state").toString(), QStringLiteral("error"));
    QVERIFY(subjectMessage->text().contains(QStringLiteral("已有同名")));
    QCOMPARE(subjectCount->text(), QStringLiteral("1"));
    QCOMPARE(service.subjects().size(), 1);

    // Edit the real row, cancel another edit to prove cancel is non-destructive.
    auto *edit = widget<QPushButton>(subjectScroll->widget(),
                                    qPrintable(QStringLiteral("subjectEditButton_%1").arg(subjectId)));
    QVERIFY(edit);
    QTest::mouseClick(edit, Qt::LeftButton);
    QCOMPARE(subjectInput->text(), QStringLiteral("教学受试者甲"));
    QCOMPARE(subjectSubmit->text(), QStringLiteral("保存修改"));
    QVERIFY(widget<QPushButton>(&page, "subjectCancelButton")->isVisible());
    subjectInput->setText(QStringLiteral("不会保存的草稿"));
    QTest::mouseClick(widget<QPushButton>(&page, "subjectCancelButton"), Qt::LeftButton);
    QCOMPARE(service.subjects().first().alias, QStringLiteral("教学受试者甲"));
    QCOMPARE(subjectSubmit->text(), QStringLiteral("新增受测者"));
    edit = widget<QPushButton>(subjectScroll->widget(),
                               qPrintable(QStringLiteral("subjectEditButton_%1").arg(subjectId)));
    QTest::mouseClick(edit, Qt::LeftButton);
    subjectInput->setText(QStringLiteral("教学受试者甲改"));
    QTest::mouseClick(subjectSubmit, Qt::LeftButton);
    QCOMPARE(subjectMessage->property("state").toString(), QStringLiteral("success"));
    QCOMPARE(subjectCount->text(), QStringLiteral("1"));
    QCOMPARE(widget<QLabel>(subjectScroll->widget(), "subjectAlias_1")->text(),
             QStringLiteral("教学受试者甲改"));
    QCOMPARE(service.subjects().first().alias, QStringLiteral("教学受试者甲改"));
    auto *subjectToggle = widget<QPushButton>(subjectScroll->widget(),
                                              qPrintable(QStringLiteral("subjectToggleButton_%1").arg(subjectId)));
    QVERIFY(subjectToggle);
    QTest::mouseClick(subjectToggle, Qt::LeftButton);
    QCOMPARE(subjectMessage->property("state").toString(), QStringLiteral("success"));
    QVERIFY(subjectMessage->text().contains(QStringLiteral("已停用")));
    QVERIFY(!service.subjects().first().isActive);
    QCOMPARE(service.subjects().first().alias, QStringLiteral("教学受试者甲改"));
    QVERIFY(hasLabelText(subjectScroll->widget(), QStringLiteral("已停用")));
    // A successful mutation rebuilds the row widgets; always address the new button.
    subjectToggle = widget<QPushButton>(subjectScroll->widget(),
                                        qPrintable(QStringLiteral("subjectToggleButton_%1").arg(subjectId)));
    QVERIFY(subjectToggle);
    QCOMPARE(subjectToggle->text(), QStringLiteral("启用"));
    QTest::mouseClick(subjectToggle, Qt::LeftButton);
    QVERIFY(subjectMessage->text().contains(QStringLiteral("重新启用")));
    QVERIFY(service.subjects().first().isActive);
    subjectToggle = widget<QPushButton>(subjectScroll->widget(),
                                        qPrintable(QStringLiteral("subjectToggleButton_%1").arg(subjectId)));
    QVERIFY(subjectToggle);
    QCOMPARE(subjectToggle->text(), QStringLiteral("停用"));
    QTest::mouseClick(subjectToggle, Qt::LeftButton); // leave it disabled in this scenario
    QVERIFY(!service.subjects().first().isActive);

    // Device forms use the same defensive path and visibly declare SIMULATED origin.
    QTest::mouseClick(deviceSubmit, Qt::LeftButton);
    QCOMPARE(deviceMessage->property("state").toString(), QStringLiteral("error"));
    QVERIFY(deviceMessage->text().contains(QStringLiteral("请输入模拟设备")));
    QCOMPARE(deviceCount->text(), QStringLiteral("0"));
    deviceInput->setText(QStringLiteral("模拟脉搏采集器 A"));
    QCOMPARE(widget<QLabel>(&page, "deviceNameCounter")->text(), QStringLiteral("9 / 64"));
    QTest::mouseClick(deviceSubmit, Qt::LeftButton);
    QCOMPARE(deviceMessage->property("state").toString(), QStringLiteral("success"));
    QVERIFY(deviceMessage->text().contains(QStringLiteral("已登记并保存")));
    QCOMPARE(deviceCount->text(), QStringLiteral("1"));
    const QVector<pulselab::storage::Device> devices = service.devices();
    QCOMPARE(devices.size(), 1);
    QCOMPARE(devices.first().displayName, QStringLiteral("模拟脉搏采集器 A"));
    QCOMPARE(devices.first().origin, QStringLiteral("SIMULATED"));
    QVERIFY(devices.first().deviceCode.startsWith(QStringLiteral("SIM-")));
    const qint64 deviceId = devices.first().id;
    QCOMPARE(widget<QLabel>(deviceScroll->widget(), "deviceName_1")->text(),
             QStringLiteral("模拟脉搏采集器 A"));
    const QString displayedCode = widget<QLabel>(deviceScroll->widget(), "deviceCode_1")->text();
    QVERIFY2(displayedCode.contains(QStringLiteral("SIMULATED")), qPrintable(displayedCode));
    QVERIFY2(displayedCode.contains(devices.first().deviceCode), qPrintable(displayedCode));

    auto *deviceEdit = widget<QPushButton>(deviceScroll->widget(),
                                           qPrintable(QStringLiteral("deviceEditButton_%1").arg(deviceId)));
    QVERIFY(deviceEdit);
    QTest::mouseClick(deviceEdit, Qt::LeftButton);
    QCOMPARE(deviceInput->text(), QStringLiteral("模拟脉搏采集器 A"));
    QCOMPARE(deviceSubmit->text(), QStringLiteral("保存修改"));
    deviceInput->setText(QStringLiteral("教").repeated(65));
    QCOMPARE(widget<QLabel>(&page, "deviceNameCounter")->text(), QStringLiteral("65 / 64"));
    QTest::mouseClick(deviceSubmit, Qt::LeftButton);
    QCOMPARE(deviceMessage->property("state").toString(), QStringLiteral("error"));
    QVERIFY(deviceMessage->text().contains(QStringLiteral("过长")));
    QCOMPARE(service.devices().first().displayName, QStringLiteral("模拟脉搏采集器 A"));
    deviceInput->setText(QStringLiteral("模拟脉搏采集器 A（改）"));
    QTest::mouseClick(deviceSubmit, Qt::LeftButton);
    QCOMPARE(deviceMessage->property("state").toString(), QStringLiteral("success"));
    QCOMPARE(service.devices().first().displayName, QStringLiteral("模拟脉搏采集器 A（改）"));
    QCOMPARE(service.devices().first().deviceCode, devices.first().deviceCode);
    QCOMPARE(service.devices().first().origin, QStringLiteral("SIMULATED"));
    auto *renamedDeviceLabel = widget<QLabel>(deviceScroll->widget(), "deviceName_1");
    QVERIFY(renamedDeviceLabel->text().contains(QStringLiteral("模拟脉搏采集器 A（")));
    QVERIFY(renamedDeviceLabel->toolTip().startsWith(QStringLiteral("模拟脉搏采集器 A（改）\n")));
    auto *deviceToggle = widget<QPushButton>(deviceScroll->widget(),
                                             qPrintable(QStringLiteral("deviceToggleButton_%1").arg(deviceId)));
    QVERIFY(deviceToggle);
    QTest::mouseClick(deviceToggle, Qt::LeftButton);
    QCOMPARE(deviceMessage->property("state").toString(), QStringLiteral("success"));
    QVERIFY(deviceMessage->text().contains(QStringLiteral("已停用")));
    QVERIFY(!service.devices().first().isActive);
    QVERIFY(hasLabelText(deviceScroll->widget(), QStringLiteral("已停用")));
    deviceToggle = widget<QPushButton>(deviceScroll->widget(),
                                       qPrintable(QStringLiteral("deviceToggleButton_%1").arg(deviceId)));
    QVERIFY(deviceToggle);
    QCOMPARE(deviceToggle->text(), QStringLiteral("启用"));
    QVERIFY2(widget<QLabel>(deviceScroll->widget(), "deviceCode_1")->text().contains(QStringLiteral("SIMULATED")),
             "Disabled simulated devices must keep their visible origin.");

    // Reopen the exact same database for a new page: edited names and disabled
    // state are read from the database, not kept only in widgets.
    page.close();
    QTest::qWait(20);
    SubjectDevicePage reopened(service);
    reopened.resize(1196, 860);
    reopened.show();
    QVERIFY(QTest::qWaitForWindowExposed(&reopened));
    QTest::qWait(50);
    auto *reopenedSubjects = widget<QScrollArea>(&reopened, "subjectListScroll");
    auto *reopenedDevices = widget<QScrollArea>(&reopened, "deviceListScroll");
    QVERIFY(reopenedSubjects && reopenedDevices);
    QCOMPARE(widget<QLabel>(&reopened, "subjectCountValue")->text(), QStringLiteral("1"));
    QCOMPARE(widget<QLabel>(&reopened, "deviceCountValue")->text(), QStringLiteral("1"));
    QCOMPARE(widget<QLabel>(reopenedSubjects->widget(), "subjectAlias_1")->text(),
             QStringLiteral("教学受试者甲改"));
    QCOMPARE(widget<QPushButton>(reopenedSubjects->widget(), "subjectToggleButton_1")->text(),
             QStringLiteral("启用"));
    auto *reopenedDeviceLabel = widget<QLabel>(reopenedDevices->widget(), "deviceName_1");
    QVERIFY(reopenedDeviceLabel->text().contains(QStringLiteral("模拟脉搏采集器 A（")));
    QVERIFY(reopenedDeviceLabel->toolTip().startsWith(QStringLiteral("模拟脉搏采集器 A（改）\n")));
    QCOMPARE(widget<QPushButton>(reopenedDevices->widget(), "deviceToggleButton_1")->text(),
             QStringLiteral("启用"));
    QVERIFY(widget<QLabel>(reopenedDevices->widget(), "deviceCode_1")->text().contains(QStringLiteral("SIMULATED")));
    QVERIFY(!service.subjects().first().isActive);
    QVERIFY(!service.devices().first().isActive);
    reopened.close();
    QTest::qWait(20);
}

int main(int argc, char *argv[])
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
    }
    QApplication app(argc, argv);
    DirectoryTest test;
    return QTest::qExec(&test, argc, argv);
}
