#pragma once

#include <QMainWindow>
#include <QStringList>
#include <QVector>

class QLabel;
class QStackedWidget;
class QTimer;

namespace pulselab::ui {

class PreviewPage;
class Sidebar;

// The single native shell. It owns the sidebar, the six preview pages, and a
// transient toast for actions that intentionally stay unwired in this stage.
class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

    int currentPageIndex() const;
    int pageCount() const;
    QStringList pageTitles() const;

public slots:
    void navigateTo(int index);
    void showToast(const QString &message);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void positionToast();

    Sidebar *m_sidebar = nullptr;
    QStackedWidget *m_stack = nullptr;
    QVector<PreviewPage *> m_pages;
    QLabel *m_toast = nullptr;
    QTimer *m_toastTimer = nullptr;
};

} // namespace pulselab::ui
