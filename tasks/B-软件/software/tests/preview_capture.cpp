#include "ui/main_window.h"
#include "ui/theme.h"
#include "ui/widgets/sidebar.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QTextStream>
#include <QTimer>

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
        QStringLiteral("Directory that receives the six PNG previews."),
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
    pulselab::ui::MainWindow window;
    window.resize(1440, 900);
    window.show();
    settle(180);

    const QStringList files = {
        QStringLiteral("01-subject-devices.png"),
        QStringLiteral("02-connection-calibration.png"),
        QStringLiteral("03-monitoring.png"),
        QStringLiteral("04-alerts.png"),
        QStringLiteral("05-history.png"),
        QStringLiteral("06-report.png")
    };

    for (int page = 0; page < window.pageCount() && page < files.size(); ++page) {
        window.navigateTo(page);
        settle(180);
        const QPixmap shot = window.grab();
        const QString path = QDir(outputDir).absoluteFilePath(files.at(page));
        if (shot.isNull() || !shot.save(path, "PNG")) {
            QTextStream(stderr) << "Failed to save preview: " << path << '\n';
            return 3;
        }
        QTextStream(stdout) << QDir::toNativeSeparators(path) << '\n';
    }

    window.close();
    settle(40);
    return 0;
}
