#include "services/services_catalog.h"
#include "ui/main_window.h"
#include "ui/theme.h"
#include "ui/widgets/sidebar.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStackedWidget>
#include <QThread>
#include <QtTest>

using pulselab::ui::MainWindow;
using pulselab::ui::Sidebar;

class UiSmokeTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void runtimeVersionsAreQueryable();
    void shellHasSixNativePages();
    void realSidebarClicksVisitAllSixPages();
    void everyPreviewActionShowsHonestNotice();
    void previewHasNoInventedMeasurementsOrWebView();
    void closingLeavesNoBusinessConnectionsOrThreads();
};

void UiSmokeTest::initTestCase()
{
    QVERIFY2(QFile::exists(QStringLiteral(":/theme/theme.qss")),
             "The embedded native stylesheet must be available from qrc.");
    QVERIFY2(QFile::exists(QStringLiteral(":/icons/heart-pulse.svg")),
             "The embedded vector icon must be available from qrc.");
    pulselab::ui::theme::apply(*qApp);
}

void UiSmokeTest::runtimeVersionsAreQueryable()
{
    const QString connectionName = QStringLiteral("step02-version-probe");
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        QVERIFY2(db.isValid(), "The bundled Qt SQLite driver must be loadable.");
        db.setDatabaseName(QStringLiteral(":memory:"));
        QVERIFY2(db.open(), "The in-memory diagnostic connection must open.");
        QSqlQuery query(db);
        QVERIFY2(query.exec(QStringLiteral("SELECT sqlite_version()")),
                 "The runtime SQLite version must be queryable.");
        QVERIFY(query.next());
        qInfo().noquote() << "Runtime SQLite:" << query.value(0).toString();
        qInfo().noquote() << "Runtime Qt:" << QString::fromLatin1(qVersion());
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    QVERIFY(QSqlDatabase::connectionNames().isEmpty());
}

void UiSmokeTest::shellHasSixNativePages()
{
    MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QTest::qWait(60);

    QCOMPARE(window.pageCount(), 6);
    QCOMPARE(window.currentPageIndex(), 0);
    QCOMPARE(window.windowTitle(), QStringLiteral("脉迹 PulseLab · 教学脉搏监测"));
    QCOMPARE(window.pageTitles(), Sidebar::pageNames());

    const QStringList expectedTitles = {
        QStringLiteral("受测者与设备管理"),
        QStringLiteral("设备连接与校准"),
        QStringLiteral("实时脉搏监测"),
        QStringLiteral("异常告警"),
        QStringLiteral("历史数据分析"),
        QStringLiteral("数据与报告导出")
    };
    QCOMPARE(window.pageTitles(), expectedTitles);

    auto *stack = window.findChild<QStackedWidget *>(QStringLiteral("pageStack"));
    QVERIFY(stack != nullptr);
    QCOMPARE(stack->count(), 6);

    const QStringList keys = Sidebar::pageKeys();
    QCOMPARE(stack->currentWidget()->objectName(), QStringLiteral("page_%1").arg(keys.first()));
    for (int i = 0; i < stack->count(); ++i) {
        QCOMPARE(stack->widget(i)->objectName(), QStringLiteral("page_%1").arg(keys.at(i)));
    }

    auto *sidebar = window.findChild<Sidebar *>();
    QVERIFY(sidebar != nullptr);
    QCOMPARE(sidebar->findChildren<QPushButton *>(QStringLiteral("navButton")).size(), 6);
    QVERIFY(window.centralWidget() != nullptr);
    QCOMPARE(window.centralWidget()->objectName(), QStringLiteral("appCanvas"));

    window.close();
    QTest::qWait(20);
}

void UiSmokeTest::realSidebarClicksVisitAllSixPages()
{
    MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QTest::qWait(60);

    auto *sidebar = window.findChild<Sidebar *>();
    auto *stack = window.findChild<QStackedWidget *>(QStringLiteral("pageStack"));
    QVERIFY(sidebar != nullptr);
    QVERIFY(stack != nullptr);
    const auto buttons = sidebar->findChildren<QPushButton *>(QStringLiteral("navButton"));
    QCOMPARE(buttons.size(), 6);
    const QStringList keys = Sidebar::pageKeys();

    // Visit every other page, then return to the first through the real
    // buttons: this exercises click -> toggle -> signal -> stacked page.
    const QList<int> order = {1, 2, 3, 4, 5, 0};
    for (int index : order) {
        QPushButton *button = buttons.at(index);
        QVERIFY(button->isVisible());
        QCOMPARE(button->text(), Sidebar::pageNames().at(index));
        QTest::mouseClick(button, Qt::LeftButton);
        QTRY_COMPARE(window.currentPageIndex(), index);
        QCOMPARE(sidebar->currentIndex(), index);
        QCOMPARE(stack->currentIndex(), index);
        QCOMPARE(stack->currentWidget()->objectName(),
                 QStringLiteral("page_%1").arg(keys.at(index)));
        QVERIFY(button->isChecked());
        int checkedCount = 0;
        for (QPushButton *candidate : buttons) {
            checkedCount += candidate->isChecked() ? 1 : 0;
        }
        QCOMPARE(checkedCount, 1);
        QTest::qWait(15);
    }

    // Programmatic navigation is reflected by the sidebar as well.
    window.navigateTo(2);
    QCOMPARE(window.currentPageIndex(), 2);
    QCOMPARE(sidebar->currentIndex(), 2);
    QVERIFY(buttons.at(2)->isChecked());

    window.close();
    QTest::qWait(20);
}

void UiSmokeTest::everyPreviewActionShowsHonestNotice()
{
    MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QTest::qWait(60);

    auto *toast = window.findChild<QLabel *>(QStringLiteral("toast"));
    QVERIFY(toast != nullptr);
    int checkedButtons = 0;
    int disabledButtons = 0;

    for (int page = 0; page < window.pageCount(); ++page) {
        window.navigateTo(page);
        QTest::qWait(20);
        QWidget *current = window.findChild<QStackedWidget *>(QStringLiteral("pageStack"))
                               ->currentWidget();
        const auto buttons = current->findChildren<QPushButton *>();
        for (QPushButton *button : buttons) {
            if (!button->isEnabled()) {
                ++disabledButtons;
                continue;
            }
            if (!button->isVisible()) {
                continue;
            }
            window.navigateTo(page);
            QCoreApplication::processEvents();
            QVERIFY2(!toast->isVisible(), "Navigation should dismiss a previous notice.");
            QTest::mouseClick(button, Qt::LeftButton);
            QTRY_VERIFY_WITH_TIMEOUT(toast->isVisible(), 800);
            QVERIFY2(toast->text().startsWith(QStringLiteral("界面预览 · ")),
                     qPrintable(QStringLiteral("Unexpected toast: %1").arg(toast->text())));
            QVERIFY2(toast->text().contains(QStringLiteral("后续实现步骤接入")),
                     qPrintable(QStringLiteral("Dishonest toast: %1").arg(toast->text())));
            ++checkedButtons;
            QTest::qWait(15);
        }
    }

    // The monitoring page deliberately exposes a disabled stop button.
    QVERIFY2(checkedButtons >= 12, "Expected every wired preview action to be exercised.");
    QVERIFY(disabledButtons >= 1);
    window.close();
    QTest::qWait(20);
}

void UiSmokeTest::previewHasNoInventedMeasurementsOrWebView()
{
    MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QTest::qWait(50);

    int metricCount = 0;
    const QStringList placeholders = {
        QStringLiteral("--"), QStringLiteral("未配置"), QStringLiteral("未连接"),
        QStringLiteral("未选择"), QStringLiteral("未开始"), QStringLiteral("--:--")
    };
    const auto labels = window.findChildren<QLabel *>();
    for (QLabel *label : labels) {
        if (label->property("role").toString() == QStringLiteral("metricValue")) {
            ++metricCount;
            QVERIFY2(placeholders.contains(label->text()),
                     qPrintable(QStringLiteral("Unexpected preview metricValue: [%1]")
                                    .arg(label->text())));
        }
        QVERIFY2(label->text() != QStringLiteral("0"), "No zero-filled placeholder may look measured.");
    }
    QVERIFY2(metricCount >= 11, "All preview metrics should be present and explicitly empty.");

    const auto widgets = window.findChildren<QWidget *>();
    for (QWidget *widget : widgets) {
        const QString className = QString::fromLatin1(widget->metaObject()->className());
        QVERIFY2(!className.contains(QStringLiteral("WebEngine"), Qt::CaseInsensitive),
                 "The native desktop UI must not embed a WebEngine view.");
        QVERIFY2(!className.contains(QStringLiteral("WebView"), Qt::CaseInsensitive),
                 "The native desktop UI must not embed a WebView.");
    }

    const auto modules = pulselab::services::moduleCatalog();
    QVERIFY(modules.size() >= 5);
    bool uiReady = false;
    for (const auto &module : modules) {
        if (module.key == QStringLiteral("ui")) {
            uiReady = module.ready;
        } else {
            QVERIFY2(!module.ready,
                     "Step 02 must not claim storage, acquisition or signal processing is implemented.");
        }
    }
    QVERIFY(uiReady);

    window.close();
    QTest::qWait(20);
}

void UiSmokeTest::closingLeavesNoBusinessConnectionsOrThreads()
{
    QVERIFY2(QSqlDatabase::connectionNames().isEmpty(),
             "The preview must not open a database connection.");
    QPointer<MainWindow> guarded;
    {
        MainWindow window;
        guarded = &window;
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTest::qWait(40);

        // Exercise a timer-backed toast and every page before a normal close.
        window.navigateTo(3);
        window.showToast(QStringLiteral("界面预览 · 退出测试"));
        QTest::qWait(30);
        window.navigateTo(5);
        QVERIFY(window.findChildren<QThread *>().isEmpty());
        QVERIFY(QSqlDatabase::connectionNames().isEmpty());
        window.close();
        QVERIFY(!window.isVisible());
        QCoreApplication::processEvents();
    }
    QVERIFY2(guarded.isNull(), "MainWindow should be destroyed with no external owner.");
    QVERIFY2(QSqlDatabase::connectionNames().isEmpty(),
             "No database connection may survive window teardown.");
    QVERIFY(QThread::currentThread() != nullptr);

    // A second, independent window proves there is no hidden single-instance
    // or lingering top-level state that prevents starting again.
    MainWindow second;
    second.show();
    QVERIFY(QTest::qWaitForWindowExposed(&second));
    QCOMPARE(second.currentPageIndex(), 0);
    second.close();
    QTest::qWait(20);
}

int main(int argc, char *argv[])
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
    }
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("PulseLab"));
    QApplication::setApplicationName(QStringLiteral("PulseLabUiSmoke"));
    UiSmokeTest test;
    return QTest::qExec(&test, argc, argv);
}

#include <tst_ui_smoke.moc>
