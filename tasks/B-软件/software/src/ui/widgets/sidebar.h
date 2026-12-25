#pragma once

#include <QStringList>
#include <QVector>
#include <QWidget>

class QLabel;
class QPushButton;

namespace pulselab::ui {

// Deep navy navigation rail with six native Qt push buttons. The gradient and
// subtle light blooms are painted directly with QPainter.
class Sidebar final : public QWidget {
    Q_OBJECT

public:
    explicit Sidebar(QWidget *parent = nullptr);

    int currentIndex() const;
    void setCurrentIndex(int index);
    void setUserProfile(const QString &nickname, const QString &roleLabel);

    static QStringList pageNames();
    static QStringList pageKeys();

signals:
    void navigationRequested(int index);
    void accountMenuRequested();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    struct NavItem {
        QPushButton *button = nullptr;
        QString iconName;
    };

    QVector<NavItem> m_items;
    int m_currentIndex = -1;
    QPushButton *m_userButton = nullptr;
    QLabel *m_userAvatar = nullptr;
    QLabel *m_userNickname = nullptr;
    QLabel *m_userRole = nullptr;
};

} // namespace pulselab::ui
