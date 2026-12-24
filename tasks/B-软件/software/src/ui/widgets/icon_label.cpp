#include "ui/widgets/icon_label.h"

#include "ui/theme.h"

#include <QSizePolicy>

namespace pulselab::ui {

IconLabel::IconLabel(const QString &name,
                     const QColor &color,
                     int logicalSize,
                     QWidget *parent)
    : QLabel(parent)
    , m_color(color)
    , m_logicalSize(logicalSize)
{
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setFocusPolicy(Qt::NoFocus);
    setFixedSize(logicalSize, logicalSize);
    setAlignment(Qt::AlignCenter);
    setIcon(name, color);
}

void IconLabel::setIcon(const QString &name, const QColor &color)
{
    m_color = color;
    setPixmap(theme::svgPixmap(name, m_color, m_logicalSize));
}

} // namespace pulselab::ui
