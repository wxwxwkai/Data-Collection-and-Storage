#include "ui/main_window.h"

#include "ui/pages/alerts_page.h"
#include "ui/pages/connection_page.h"
#include "ui/pages/workspaces.h"
#include "ui/pages/history_page.h"
#include "ui/pages/monitoring_page.h"
#include "ui/pages/report_page.h"
#include "ui/pages/subject_device_page.h"
#include "ui/theme.h"
#include "ui/widgets/sidebar.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include "services/monitoring_service.h"
#include <QLinearGradient>
#include <QPainter>
#include <QRadialGradient>
#include <QResizeEvent>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace pulselab::ui {

namespace {

// A quiet cool-paper backdrop painted by QPainter. The two low-contrast light
// blooms give the white cards depth without introducing any decoration that
// could be mistaken for data.
class AppCanvas final : public QWidget {
public:
    explicit AppCanvas(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setObjectName(QStringLiteral("appCanvas"));
        setAttribute(Qt::WA_StyledBackground, false);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        QLinearGradient paper(0, 0, width(), height());
        paper.setColorAt(0.0, QColor(QStringLiteral("#F6F8FC")));
        paper.setColorAt(0.55, QColor(QStringLiteral("#F3F7FB")));
        paper.setColorAt(1.0, QColor(QStringLiteral("#F4F6FC")));
        painter.fillRect(rect(), paper);

        QRadialGradient skyGlow(QPointF(width() * 0.88, height() * 0.02), qMax(430.0, width() * 0.38));
        skyGlow.setColorAt(0.0, QColor(90, 157, 255, 21));
        skyGlow.setColorAt(1.0, QColor(90, 157, 255, 0));
        painter.fillRect(rect(), skyGlow);

        QRadialGradient mintGlow(QPointF(width() * 0.28, height() * 0.96),
                                 qMax(440.0, height() * 0.52));
        mintGlow.setColorAt(0.0, QColor(76, 212, 199, 13));
        mintGlow.setColorAt(1.0, QColor(76, 212, 199, 0));
        painter.fillRect(rect(), mintGlow);
    }
};

} // namespace

MainWindow::MainWindow(services::SubjectDeviceService *directory,
                       services::AcquisitionService *acquisition,
                       services::MonitoringService *monitoring,
                       services::AlertService *alerts,
                       services::HistoryService *history,
                       services::ReportService *reports,
                       services::AuthService *auth,
                       services::AccountRole role,
                       qint64 accountId,
                       QWidget *parent)
    : QMainWindow(parent)
{
    setObjectName(QStringLiteral("mainWindow"));
    setWindowTitle(QStringLiteral("脉迹 PulseLab · 教学脉搏监测"));
    setWindowIcon(theme::icon(QStringLiteral("heart-pulse"),
                              QColor(QStringLiteral("#2E6BFF")), 32));
    resize(1440, 900);
    setMinimumSize(1180, 780);

    auto *canvas = new AppCanvas(this);
    setCentralWidget(canvas);
    auto *root = new QHBoxLayout(canvas);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_sidebar = new Sidebar(canvas);
    root->addWidget(m_sidebar);

    m_stack = new QStackedWidget(canvas);
    m_stack->setObjectName(QStringLiteral("pageStack"));
    m_stack->setAttribute(Qt::WA_StyledBackground, false);
    m_stack->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *mainColumn=new QVBoxLayout;
    mainColumn->setSpacing(0);
    root->addLayout(mainColumn,1);
    if(monitoring){
        auto *status=new QLabel(canvas);
        status->setObjectName("hardwareStatus");
        status->setStyleSheet("color:#185984;background:#E5F4FA;padding:6px 26px;font-weight:600;");
        mainColumn->addWidget(status);
        auto *timer=new QTimer(this);
        connect(timer,&QTimer::timeout,this,[monitoring,status]{
            const auto snap=monitoring->snapshot();
            QString text="ESP32  ·  未连接";
            if(monitoring->monitoringActive()){
                const auto phase=snap.state=="STARTING"?"连接中":snap.state=="CHECKING"?"校准中":
                    snap.state=="REVIEW"?"等待确认":snap.state.contains("PAUSED")?"已暂停":
                    snap.state=="RUNNING"?"记录中":"实时预览";
                text=QString("%1    ·    %2    ·    %3 Hz").arg(phase,snap.deviceName).arg(snap.samplingRateHz);
                if(!snap.subjectAlias.isEmpty())text+="    ·    "+snap.subjectAlias;
                if(snap.sessionId>0)text+="    ·    #"+QString::number(snap.sessionId);
                if(snap.heartRateStatus=="NO_DATA")text+="    ·    数据中断";
            }else if(snap.state=="ERROR")text+="    ·    "+snap.message;
            status->setText(text);
        });
        timer->start(350);
    }
    mainColumn->addWidget(m_stack,1);

    PreviewPage *subjectPage = nullptr;
    if (directory) {
        subjectPage = static_cast<PreviewPage *>(
            new SubjectDevicePage(*directory, m_stack,
                                  auth, accountId,
                                  role == services::AccountRole::User));
    } else {
        subjectPage = static_cast<PreviewPage *>(new SubjectDevicePage(m_stack));
    }
    PreviewPage *connectionPage = acquisition && directory
        ? static_cast<PreviewPage *>(new ConnectionPage(*acquisition, *directory, m_stack))
        : static_cast<PreviewPage *>(new ConnectionPage(m_stack));
    PreviewPage *monitoringPage = monitoring && acquisition && alerts && directory
        ? static_cast<PreviewPage *>(new MonitoringWorkspace(*monitoring, *acquisition, *alerts, *directory, m_stack))
        : static_cast<PreviewPage *>(new MonitoringPage(m_stack));
    PreviewPage *alertsPage = alerts
        ? static_cast<PreviewPage *>(new AlertsWorkspace(*alerts, m_stack))
        : static_cast<PreviewPage *>(new AlertsPage(m_stack));
    PreviewPage *historyPage = history && directory
        ? static_cast<PreviewPage *>(new HistoryWorkspace(*history, *directory, m_stack))
        : static_cast<PreviewPage *>(new HistoryPage(m_stack));
    PreviewPage *reportPage = reports && directory
        ? static_cast<PreviewPage *>(new ReportWorkspace(*reports, *directory, m_stack))
        : static_cast<PreviewPage *>(new ReportPage(m_stack));
    if(auto *live=dynamic_cast<MonitoringWorkspace*>(monitoringPage)){
        auto *connection=static_cast<ConnectionPage*>(connectionPage);
        live->bindConnection(*connection);
        connect(connection->findChild<QPushButton*>("openMonitoring"),&QPushButton::clicked,this,[this]{navigateTo(2);});
    }
    auto *past=dynamic_cast<HistoryWorkspace*>(historyPage);
    auto *output=dynamic_cast<ReportWorkspace*>(reportPage);
    if(past){
        if (auto *directoryPage = dynamic_cast<SubjectDevicePage *>(subjectPage)) {
            directoryPage->openHistory = [this, past](qint64 id) {
                navigateTo(4);
                past->browseSubject(id);
            };
        }
    }
    if(past && output){
        connect(past->findChild<QPushButton*>("exportSelected"),&QPushButton::clicked,this,[this,past,output]{
            navigateTo(5);
            output->openSession(past->selectedSession());
        });
        if(auto *button=monitoringPage->findChild<QPushButton*>("openLastHistory")){
            connect(button,&QPushButton::clicked,this,[this,past,monitoring]{
                navigateTo(4);past->openSession(monitoring->snapshot().sessionId);
            });
            connect(monitoringPage->findChild<QPushButton*>("openLastReport"),&QPushButton::clicked,this,[this,output,monitoring]{
                navigateTo(5);output->openSession(monitoring->snapshot().sessionId);
            });
        }
    }
    m_alerts = dynamic_cast<AlertsWorkspace *>(alertsPage);
    if (m_alerts && past) {
        m_alerts->openHistory = [this, past](qint64 id) {
            navigateTo(4);
            past->openSession(id);
        };
    }
    if (output) {
        auto showAlertReport = [this, output](const services::HistoryFilter &filter) {
            navigateTo(5);
            output->openAlertReport(filter);
        };
        if (m_alerts) m_alerts->openAlertReport = showAlertReport;
        if (past) past->openAlertReport = showAlertReport;
    }
    m_reports = dynamic_cast<ReportWorkspace *>(reportPage);
    const QVector<PreviewPage *> pages = {
        subjectPage,
        connectionPage,
        monitoringPage,
        alertsPage,
        historyPage,
        reportPage
    };
    for (PreviewPage *page : pages) {
        m_pages.push_back(page);
        m_stack->addWidget(page);
        connect(page, &PreviewPage::previewRequested, this, &MainWindow::showToast);
    }

    m_toastTimer = new QTimer(this);
    m_toastTimer->setSingleShot(true);
    connect(m_toastTimer, &QTimer::timeout, this, [this] {
        m_toast->hide();
    });

    m_toast = new QLabel(canvas);
    m_toast->setObjectName(QStringLiteral("toast"));
    m_toast->setAlignment(Qt::AlignCenter);
    m_toast->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_toast->setMaximumWidth(840);
    m_toast->hide();

    connect(m_sidebar, &Sidebar::navigationRequested, this, &MainWindow::navigateTo);
    connect(m_sidebar, &Sidebar::accountMenuRequested, this, &MainWindow::accountMenuRequested);
    navigateTo(0);
}

int MainWindow::currentPageIndex() const
{
    return m_stack ? m_stack->currentIndex() : -1;
}

int MainWindow::pageCount() const
{
    return m_pages.size();
}

QStringList MainWindow::pageTitles() const
{
    return Sidebar::pageNames();
}

void MainWindow::setAccountBadge(const QString &nickname, const QString &roleLabel)
{
    m_sidebar->setUserProfile(nickname, roleLabel);
    if (m_alerts) m_alerts->setOperatorLabel(nickname);
    if (m_reports) m_reports->setOperatorLabel(nickname);
}

void MainWindow::navigateTo(int index)
{
    if (!m_stack || index < 0 || index >= m_stack->count()) {
        return;
    }
    if(index==0){
        auto *directory=dynamic_cast<SubjectDevicePage*>(m_stack->widget(0));
        if(directory && directory->isDirectoryConnected())directory->refreshDirectory();
    }
    if(index==1 || index==2){
        if(auto *live=dynamic_cast<MonitoringWorkspace*>(m_stack->widget(2)))live->refreshSubjects();
    }
    m_stack->setCurrentIndex(index);
    m_sidebar->setCurrentIndex(index);
    m_toast->hide();
    m_toastTimer->stop();
}

void MainWindow::showToast(const QString &message)
{
    m_toast->setText(message);
    m_toast->adjustSize();
    m_toast->setFixedWidth(m_toast->sizeHint().width() + 8);
    positionToast();
    m_toast->show();
    m_toast->raise();
    m_toastTimer->start(2800);
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    positionToast();
}

void MainWindow::positionToast()
{
    if (!m_toast || !m_toast->parentWidget() || !m_sidebar) {
        return;
    }
    QWidget *host = m_toast->parentWidget();
    const int contentX = m_sidebar->width();
    const int contentWidth = qMax(1, host->width() - contentX);
    const int width = qMin(m_toast->width(), qMax(1, contentWidth - 48));
    m_toast->setFixedWidth(width);
    const int x = contentX + (contentWidth - width) / 2;
    const int y = qMax(16, host->height() - m_toast->height() - 28);
    m_toast->move(x, y);
}

} // namespace pulselab::ui
