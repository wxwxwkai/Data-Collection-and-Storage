#include "ui/theme.h"

#include <QApplication>
#include <QFile>
#include <QFont>
#include <QGraphicsDropShadowEffect>
#include <QPainter>
#include <QSvgRenderer>
#include <QWidget>

namespace pulselab::ui::theme {

void apply(QApplication &app)
{
    app.setStyle(QStringLiteral("Fusion"));

    QFont baseFont(QStringLiteral("Microsoft YaHei UI"), 10);
    baseFont.setStyleHint(QFont::SansSerif);
    baseFont.setPixelSize(13);
    app.setFont(baseFont);

    QFile styleFile(QStringLiteral(":/theme/theme.qss"));
    if (styleFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        app.setStyleSheet(QString::fromUtf8(styleFile.readAll()));
    }
}

QPixmap svgPixmap(const QString &name, const QColor &color, int logicalSize)
{
    QFile file(QStringLiteral(":/icons/%1.svg").arg(name));
    QPixmap pixmap;
    if (!file.open(QIODevice::ReadOnly)) {
        return pixmap;
    }

    QByteArray svg = file.readAll();
    svg.replace("#000000", color.name(QColor::HexRgb).toUtf8());

    QSvgRenderer renderer(svg);
    if (!renderer.isValid()) {
        return pixmap;
    }

    constexpr int superSampling = 2;
    const int pixels = logicalSize * superSampling;
    pixmap = QPixmap(pixels, pixels);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    renderer.render(&painter, QRectF(0, 0, pixels, pixels));
    painter.end();
    pixmap.setDevicePixelRatio(superSampling);
    return pixmap;
}

QIcon icon(const QString &name, const QColor &color, int logicalSize)
{
    return QIcon(svgPixmap(name, color, logicalSize));
}

void addShadow(QWidget *widget, int blurRadius, int offsetY, int alpha)
{
    if (!widget) {
        return;
    }
    auto *effect = new QGraphicsDropShadowEffect(widget);
    effect->setBlurRadius(blurRadius);
    effect->setOffset(0, offsetY);
    effect->setColor(QColor(36, 72, 128, alpha));
    widget->setGraphicsEffect(effect);
}

} // namespace pulselab::ui::theme
