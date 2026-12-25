#include "ui/main_window.h"
#include "ui/theme.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("PulseLab"));
    QApplication::setApplicationName(QStringLiteral("PulseLab"));
    QApplication::setApplicationVersion(QStringLiteral("0.2.0"));

    pulselab::ui::theme::apply(app);

    pulselab::ui::MainWindow window;
    window.show();
    return app.exec();
}
