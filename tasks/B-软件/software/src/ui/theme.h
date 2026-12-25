#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>

class QApplication;
class QWidget;

namespace pulselab::ui::theme {

void apply(QApplication &app);

// Rasterizes a bundled vector icon, replacing its black ink with `color`.
// The resulting pixmap is rendered at 2x for crisp display on scaled screens.
QPixmap svgPixmap(const QString &name, const QColor &color, int logicalSize);
QIcon icon(const QString &name, const QColor &color, int logicalSize = 18);

void addShadow(QWidget *widget, int blurRadius = 30, int offsetY = 8, int alpha = 24);

} // namespace pulselab::ui::theme
