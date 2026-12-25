#include "services/acquisition_service.h"
#include "services/auth_service.h"
#include "services/subject_device_service.h"
#include "storage/database.h"
#include "storage/storage_paths.h"
#include "ui/application_controller.h"
#include "ui/main_window.h"
#include "ui/login_window.h"
#include "ui/theme.h"
#include "ui/widgets/sidebar.h"

#include <QApplication>
#include <QDialog>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QTabBar>
#include <QTextStream>
#include <QTimer>
#include <QUuid>

namespace {

void settle(int milliseconds)
{
    QEventLoop loop;
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    loop.exec();
}

} // namespace

int main(int argc, char *argv[])
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
    }
    if (qEnvironmentVariableIsEmpty("QT_SCALE_FACTOR")) {
        qputenv("QT_SCALE_FACTOR", QByteArrayLiteral("1"));
    }

    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("PulseLab"));
    QApplication::setApplicationName(QStringLiteral("PulseLabPreviewCapture"));
    QApplication::setApplicationVersion(QStringLiteral("0.2.0"));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("Renders the real PulseLab Qt Widgets pages to PNG files."));
    parser.addHelpOption();
    QCommandLineOption outputOption(
        QStringList{QStringLiteral("o"), QStringLiteral("output")},
        QStringLiteral("Directory that receives the PNG previews."),
        QStringLiteral("directory"));
    parser.addOption(outputOption);
    parser.process(app);

    QString outputDir = parser.value(outputOption);
    if (outputDir.isEmpty()) {
        outputDir = QDir(QCoreApplication::applicationDirPath())
                        .absoluteFilePath(QStringLiteral("../../../docs/previews"));
    }
    outputDir = QDir::cleanPath(outputDir);
    if (!QDir().mkpath(outputDir)) {
        QTextStream(stderr) << "Cannot create preview directory: " << outputDir << '\n';
        return 2;
    }

    pulselab::ui::theme::apply(app);

    // Render the real native login and account settings against a disposable
    // local database. The preview account is the only account left after the
    // capture; no preview credentials are written to application data.
    // No preview credentials are written to the user's application data.
    const QString authRoot = QDir(QCoreApplication::applicationDirPath())
                                 .absoluteFilePath(QStringLiteral("../../capture-auth-work/%1").arg(
                                     QUuid::createUuid().toString(QUuid::Id128).left(12)));
    if (!QDir().mkpath(authRoot)) {
        QTextStream(stderr) << "Cannot create capture data directory: " << authRoot << '\n';
        return 4;
    }
    {
        pulselab::storage::StorageError storageError;
        auto database = pulselab::storage::Database::open(
            pulselab::storage::StorageLocations::fromRoot(authRoot), &storageError);
        if (!database) {
            QTextStream(stderr) << "Cannot open capture database: "
                                << storageError.code << ' ' << storageError.message << '\n';
            QDir(authRoot).removeRecursively();
            return 5;
        }
        pulselab::services::AuthService auth(*database);
        if (!auth.hasAdministrator()) {
            const auto admin = auth.bootstrapAdministrator(
                QStringLiteral("preview_admin"), QStringLiteral("PreviewOnly#2026"),
                QStringLiteral("PreviewOnly#2026"));
            if (!admin.succeeded()) {
                QTextStream(stderr) << "Cannot prepare capture account.\n";
                QDir(authRoot).removeRecursively();
                return 6;
            }
        }
        const QString previewPassword = QStringLiteral("PreviewOnly#2026");
        const auto registered = auth.registerUser(QStringLiteral("preview_user"),
                                                  previewPassword, previewPassword);
        if (!registered.succeeded()
            || auth.changeNickname(registered.accountId, QStringLiteral("小艾同学")).status
                   != pulselab::services::ProfileStatus::Ok
            || auth.bindPhoneNumber(registered.accountId, QStringLiteral("13800138000")).status
                   != pulselab::services::ProfileStatus::Ok) {
            QTextStream(stderr) << "Cannot prepare capture profile.\n";
            QDir(authRoot).removeRecursively();
            return 8;
        }
        // Seed the real step-04 page through its production service using a
        // disposable database. No hardware is probed and the mixed statuses
        // demonstrate both active and retained-but-disabled records.
        pulselab::services::SubjectDeviceService directory(*database);
        const qint64 seedTime = QDateTime::currentMSecsSinceEpoch();
        const auto subjectA = directory.createSubject(QStringLiteral("教学受试者甲"), seedTime - 420000);
        const auto subjectB = directory.createSubject(QStringLiteral("教学受试者乙"), seedTime - 260000);
        const auto subjectC = directory.createSubject(QStringLiteral("教学受试者丙"), seedTime - 120000);
        const auto deviceA = directory.registerSimulatedDevice(QStringLiteral("模拟脉搏采集器 A"), seedTime - 380000);
        const auto deviceB = directory.registerSimulatedDevice(QStringLiteral("模拟脉搏采集器 B"), seedTime - 180000);
        const auto subjectsA = directory.subjects();
        const auto devicesA = directory.devices();
        const bool seeded = subjectA && subjectB && subjectC && deviceA && deviceB
            && subjectsA.size() == 3 && devicesA.size() == 2
            && directory.setSubjectActive(subjectsA.at(2).id, false, seedTime - 50000)
            && directory.setDeviceActive(devicesA.at(1).id, false, seedTime - 40000);
        if (!seeded) {
            QTextStream(stderr) << "Cannot prepare capture directory.\n";
            QDir(authRoot).removeRecursively();
            return 12;
        }
        pulselab::services::AcquisitionService acquisition(*database);
        const auto savedConfig = acquisition.saveConfig(
            pulselab::domain::defaultAcquisitionConfig(), seedTime - 5000,
            QStringLiteral("截图用模拟采集配置"));
        if (!savedConfig.ok) {
            QTextStream(stderr) << "Cannot prepare capture configuration: "
                                << savedConfig.message << '\n';
            QDir(authRoot).removeRecursively();
            return 13;
        }
        auto savePreview = [&outputDir](QWidget &widget, const QString &name) {
            const QPixmap shot = widget.grab();
            const QString path = QDir(outputDir).absoluteFilePath(name);
            if (shot.isNull() || !shot.save(path, "PNG")) {
                QTextStream(stderr) << "Failed to save preview: " << path << '\n';
                return false;
            }
            QTextStream(stdout) << QDir::toNativeSeparators(path) << '\n';
            return true;
        };

        pulselab::ui::ApplicationController controller(auth, &directory, &acquisition);
        controller.start();
        pulselab::ui::LoginWindow *login = controller.loginWindow();
        login->resize(1180, 760);
        settle(180);
        if (!savePreview(*login, QStringLiteral("00-login.png"))) {
            QDir(authRoot).removeRecursively();
            return 7;
        }
        login->loginIdEdit()->setText(QStringLiteral("preview_user"));
        login->passwordEdit()->setText(previewPassword);
        login->userLoginButton()->click();
        settle(220);
        pulselab::ui::MainWindow *window = controller.mainWindow();
        if (!window) {
            QTextStream(stderr) << "Cannot open signed-in preview workspace.\n";
            QDir(authRoot).removeRecursively();
            return 9;
        }
        window->resize(1440, 900);
        settle(180);

        const QStringList files = {
            QStringLiteral("01-subject-devices.png"),
            QStringLiteral("02-connection-calibration.png"),
            QStringLiteral("03-monitoring.png"),
            QStringLiteral("04-alerts.png"),
            QStringLiteral("05-history.png"),
            QStringLiteral("06-report.png")
        };
        for (int page = 0; page < window->pageCount() && page < files.size(); ++page) {
            window->navigateTo(page);
            settle(180);
            QPushButton *sessionStart = nullptr;
            if (page == 1) {
                sessionStart = window->findChild<QPushButton *>(QStringLiteral("sourceStartButton"));
                if (!sessionStart) {
                    QTextStream(stderr) << "Cannot find the simulated session start button.\n";
                    return 14;
                }
                sessionStart->click();
                settle(3600);
            }
            if (!savePreview(*window, files.at(page))) {
                return 3;
            }
            if (sessionStart) {
                auto *sessionStop = window->findChild<QPushButton *>(
                    QStringLiteral("sourceStopButton"));
                if (sessionStop) {
                    sessionStop->click();
                }
                settle(100);
            }
        }

        auto *badge = window->findChild<QPushButton *>(QStringLiteral("userMenuButton"));
        if (!badge) {
            QTextStream(stderr) << "Cannot find the signed-in account button.\n";
            return 10;
        }
        badge->click();
        settle(220);
        auto *dialog = controller.accountSettingsDialog();
        auto *tabs = dialog ? dialog->findChild<QTabBar *>(QStringLiteral("settingsTabs")) : nullptr;
        if (!dialog || !tabs) {
            QTextStream(stderr) << "Cannot open the preview account settings.\n";
            return 11;
        }
        if (!savePreview(*dialog, QStringLiteral("07-account-settings.png"))) {
            return 3;
        }
        tabs->setCurrentIndex(1);
        settle(140);
        if (!savePreview(*dialog, QStringLiteral("08-account-password.png"))) {
            return 3;
        }
        tabs->setCurrentIndex(2);
        settle(140);
        if (!savePreview(*dialog, QStringLiteral("09-account-phone.png"))) {
            return 3;
        }
        dialog->close();
        settle(80);
        window->close();
        settle(80);
    }
    QDir(authRoot).removeRecursively();
    QDir().rmdir(QDir(authRoot).absoluteFilePath(QStringLiteral("..")));
    return 0;
}
