#pragma once

#include <QColor>
#include <QLabel>
#include <QString>

namespace pulselab::ui {

// A small, tinted SVG icon that never intercepts pointer or layout focus.
class IconLabel final : public QLabel {
public:
    IconLabel(const QString &name,
              const QColor &color,
              int logicalSize = 22,
              QWidget *parent = nullptr);

    void setIcon(const QString &name, const QColor &color);

private:
    QColor m_color;
    int m_logicalSize = 22;
};

} // namespace pulselab::ui
