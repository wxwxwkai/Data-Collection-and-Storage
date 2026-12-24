#include "ui/widgets/visual_widgets.h"

#include "ui/theme.h"

#include <QFont>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRadialGradient>
#include <QSizePolicy>

#include <cmath>

namespace pulselab::ui {

namespace {

QFont uiFont(int pixelSize, int weight = QFont::Normal)
{
    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setPixelSize(pixelSize);
    font.setWeight(static_cast<QFont::Weight>(weight));
    return font;
}

QColor alpha(const QColor &color, int value)
{
    QColor result = color;
    result.setAlpha(value);
    return result;
}

} // namespace

// ---------------------------------------------------------------------------
// OrbIllustration
// ---------------------------------------------------------------------------

OrbIllustration::OrbIllustration(const QString &iconName,
                                 const QColor &accent,
                                 const QColor &softBackground,
                                 int diameter,
                                 QWidget *parent)
    : QWidget(parent)
    , m_iconName(iconName)
    , m_accent(accent)
    , m_softBackground(softBackground)
    , m_diameter(diameter)
{
    setFixedSize(diameter, diameter);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
}

void OrbIllustration::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QPointF c(width() / 2.0, height() / 2.0);
    const qreal radius = m_diameter / 2.0;

    QRadialGradient halo(c, radius);
    halo.setColorAt(0.0, m_softBackground);
    halo.setColorAt(0.72, alpha(m_softBackground, 150));
    halo.setColorAt(1.0, alpha(m_softBackground, 0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(halo);
    painter.drawEllipse(c, radius, radius);

    painter.setBrush(Qt::NoBrush);
    QPen orbitPen(alpha(m_accent, 38), 1.2);
    painter.setPen(orbitPen);
    painter.drawEllipse(c, radius * 0.83, radius * 0.83);
    orbitPen.setColor(alpha(m_accent, 23));
    orbitPen.setStyle(Qt::DashLine);
    painter.setPen(orbitPen);
    painter.drawEllipse(c, radius * 0.95, radius * 0.95);

    const qreal r = radius * 0.66;
    QRadialGradient core(QPointF(c.x() - r * 0.32, c.y() - r * 0.38), r * 1.7);
    core.setColorAt(0.0, QColor(255, 255, 255));
    core.setColorAt(0.55, alpha(m_softBackground, 225));
    core.setColorAt(1.0, QColor(232, 240, 252));
    painter.setPen(QPen(QColor(255, 255, 255, 190), 1.5));
    painter.setBrush(core);
    painter.drawEllipse(c, r, r);

    painter.setPen(Qt::NoPen);
    painter.setBrush(alpha(m_accent, 160));
    painter.drawEllipse(QPointF(c.x() + radius * 0.67, c.y() - radius * 0.28), 3.2, 3.2);
    painter.setBrush(alpha(m_accent, 95));
    painter.drawEllipse(QPointF(c.x() - radius * 0.64, c.y() + radius * 0.48), 2.4, 2.4);
    painter.setBrush(alpha(m_accent, 120));
    painter.drawEllipse(QPointF(c.x() - radius * 0.31, c.y() - radius * 0.72), 2.0, 2.0);

    const int iconSize = qRound(m_diameter * 0.40);
    const QPixmap pixmap = theme::svgPixmap(m_iconName, m_accent, iconSize);
    painter.drawPixmap(QPointF(c.x() - iconSize / 2.0, c.y() - iconSize / 2.0), pixmap);
}

// ---------------------------------------------------------------------------
// HeartRing
// ---------------------------------------------------------------------------

HeartRing::HeartRing(QWidget *parent)
    : QWidget(parent)
{
    setFixedSize(254, 254);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
}

QSize HeartRing::sizeHint() const
{
    return QSize(254, 254);
}

void HeartRing::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QPointF c(width() / 2.0, height() / 2.0);

    // Gentle glow behind the arcs.
    QRadialGradient glow(c, 126);
    glow.setColorAt(0.0, QColor(91, 151, 255, 36));
    glow.setColorAt(0.55, QColor(74, 204, 221, 18));
    glow.setColorAt(1.0, QColor(91, 151, 255, 0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(glow);
    painter.drawEllipse(c, 126, 126);

    const QRectF ringRect(c.x() - 94, c.y() - 94, 188, 188);
    painter.setBrush(Qt::NoBrush);
    QPen basePen(QColor(230, 238, 249), 15, Qt::SolidLine, Qt::RoundCap);
    painter.setPen(basePen);
    painter.drawEllipse(ringRect);

    struct Segment {
        int start;
        int span;
        QColor color;
    };
    const Segment segments[] = {
        {110, 95, QColor(81, 129, 255)},
        {12, 79, QColor(47, 202, 207)},
        {-93, 79, QColor(137, 124, 248)}
    };
    for (const Segment &segment : segments) {
        QPen pen(segment.color, 15, Qt::SolidLine, Qt::RoundCap);
        painter.setPen(pen);
        painter.drawArc(ringRect, segment.start * 16, segment.span * 16);
    }

    // Decorative accent dots on the outer orbit.
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(82, 134, 255, 130));
    painter.drawEllipse(QPointF(c.x() + 112, c.y() - 44), 3.0, 3.0);
    painter.setBrush(QColor(44, 205, 198, 135));
    painter.drawEllipse(QPointF(c.x() - 117, c.y() + 24), 2.5, 2.5);
    painter.setBrush(QColor(148, 130, 247, 120));
    painter.drawEllipse(QPointF(c.x() + 27, c.y() + 117), 2.2, 2.2);

    const QRectF inner(c.x() - 77, c.y() - 77, 154, 154);
    QRadialGradient fill(QPointF(c.x() - 24, c.y() - 36), 128);
    fill.setColorAt(0.0, QColor(255, 255, 255));
    fill.setColorAt(0.70, QColor(248, 251, 255));
    fill.setColorAt(1.0, QColor(235, 243, 255));
    painter.setBrush(fill);
    painter.setPen(QPen(QColor(221, 233, 250), 1.1));
    painter.drawEllipse(inner);

    const int iconSize = 30;
    const QPixmap icon = theme::svgPixmap(QStringLiteral("heart-pulse"),
                                          QColor(QStringLiteral("#4F7EF5")), iconSize);
    painter.drawPixmap(QPointF(c.x() - iconSize / 2.0, c.y() - 65), icon);

    painter.setFont(uiFont(49, QFont::DemiBold));
    QFont numberFont(QStringLiteral("Segoe UI"));
    numberFont.setPixelSize(49);
    numberFont.setWeight(QFont::DemiBold);
    painter.setFont(numberFont);
    painter.setPen(QColor(20, 39, 70));
    painter.drawText(QRectF(0, c.y() - 33, width(), 63), Qt::AlignCenter, QStringLiteral("--"));

    painter.setFont(uiFont(11, QFont::Medium));
    painter.setPen(QColor(117, 137, 168));
    painter.drawText(QRectF(0, c.y() + 29, width(), 22),
                     Qt::AlignCenter, QStringLiteral("bpm · 等待测量"));
}

// ---------------------------------------------------------------------------
// WaveformPreview
// ---------------------------------------------------------------------------

WaveformPreview::WaveformPreview(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(228);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
}

QSize WaveformPreview::sizeHint() const
{
    return QSize(600, 255);
}

void WaveformPreview::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF surface = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath clipPath;
    clipPath.addRoundedRect(surface, 18, 18);
    painter.fillPath(clipPath, QColor(QStringLiteral("#F8FAFE")));
    painter.setPen(QPen(QColor(QStringLiteral("#EAF0F8")), 1));
    painter.drawRoundedRect(surface, 18, 18);

    painter.save();
    painter.setClipPath(clipPath);
    const QRectF plot = surface.adjusted(22, 23, -22, -24);

    QPen gridPen(QColor(230, 238, 248), 1);
    for (int i = 1; i <= 4; ++i) {
        const qreal y = plot.top() + plot.height() * i / 5.0;
        painter.setPen(gridPen);
        painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
    }
    gridPen.setColor(QColor(236, 242, 249));
    gridPen.setStyle(Qt::DashLine);
    for (int i = 1; i < 12; ++i) {
        const qreal x = plot.left() + plot.width() * i / 12.0;
        painter.setPen(gridPen);
        painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
    }

    // Faint illustrative ECG morphology, explicitly labelled as non-measured.
    const auto px = [&plot](qreal ratio) { return plot.left() + plot.width() * ratio; };
    const qreal baseline = plot.top() + plot.height() * 0.72;
    QPainterPath trace;
    trace.moveTo(px(0.0), baseline);
    trace.lineTo(px(0.11), baseline);
    trace.cubicTo(px(0.125), baseline - 8, px(0.19), baseline - 8, px(0.205), baseline);
    trace.lineTo(px(0.25), baseline);
    trace.lineTo(px(0.274), baseline + 7);
    trace.lineTo(px(0.305), baseline - 30);
    trace.lineTo(px(0.338), baseline + 18);
    trace.lineTo(px(0.361), baseline);
    trace.cubicTo(px(0.395), baseline - 12, px(0.44), baseline - 12, px(0.472), baseline);
    trace.lineTo(px(0.59), baseline);
    trace.cubicTo(px(0.605), baseline - 7, px(0.665), baseline - 7, px(0.68), baseline);
    trace.lineTo(px(0.72), baseline);
    trace.lineTo(px(0.745), baseline + 5);
    trace.lineTo(px(0.773), baseline - 23);
    trace.lineTo(px(0.806), baseline + 14);
    trace.lineTo(px(0.83), baseline);
    trace.cubicTo(px(0.86), baseline - 10, px(0.90), baseline - 10, px(0.93), baseline);
    trace.lineTo(px(1.0), baseline);

    QLinearGradient traceGradient(QPointF(plot.left(), 0), QPointF(plot.right(), 0));
    traceGradient.setColorAt(0.0, QColor(120, 158, 255, 115));
    traceGradient.setColorAt(0.52, QColor(75, 172, 234, 140));
    traceGradient.setColorAt(1.0, QColor(66, 207, 194, 105));
    QPen tracePen(QBrush(traceGradient), 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.strokePath(trace, tracePen);

    painter.restore();

    // Empty-state message sits above the illustrative trace.
    painter.setPen(QColor(49, 74, 108));
    painter.setFont(uiFont(16, QFont::DemiBold));
    painter.drawText(QRectF(20, height() * 0.24, width() - 40, 26),
                     Qt::AlignCenter, QStringLiteral("等待实时采样"));
    painter.setPen(QColor(130, 148, 173));
    painter.setFont(uiFont(12));
    painter.drawText(QRectF(20, height() * 0.24 + 29, width() - 40, 24),
                     Qt::AlignCenter, QStringLiteral("开始监测并接收数据后，波形将在这里呈现"));

    painter.setPen(QColor(146, 162, 187));
    painter.setFont(uiFont(10));
    painter.drawText(QRectF(16, height() - 29, width() - 32, 20),
                     Qt::AlignRight | Qt::AlignVCenter,
                     QStringLiteral("示意图形 · 非实测波形"));
}

// ---------------------------------------------------------------------------
// TrendPreview
// ---------------------------------------------------------------------------

TrendPreview::TrendPreview(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(222);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
}

QSize TrendPreview::sizeHint() const
{
    return QSize(560, 245);
}

void TrendPreview::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF surface = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath clipPath;
    clipPath.addRoundedRect(surface, 18, 18);
    painter.fillPath(clipPath, QColor(QStringLiteral("#FAFCFF")));
    painter.setPen(QPen(QColor(QStringLiteral("#EAF0F8")), 1));
    painter.drawRoundedRect(surface, 18, 18);

    painter.save();
    painter.setClipPath(clipPath);
    const QRectF plot = surface.adjusted(44, 28, -22, -32);
    QPen grid(QColor(230, 237, 247), 1);
    for (int i = 0; i <= 4; ++i) {
        const qreal y = plot.top() + plot.height() * i / 4.0;
        grid.setStyle(i == 4 ? Qt::SolidLine : Qt::DashLine);
        painter.setPen(grid);
        painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
    }
    grid.setStyle(Qt::SolidLine);
    painter.setPen(grid);
    painter.drawLine(QPointF(plot.left(), plot.bottom()), QPointF(plot.right(), plot.bottom()));

    painter.setPen(QColor(143, 159, 184));
    painter.setFont(uiFont(10));
    painter.drawText(QRectF(15, 14, 130, 20), Qt::AlignLeft | Qt::AlignVCenter,
                     QStringLiteral("心率 / bpm"));
    painter.drawText(QRectF(width() - 76, height() - 27, 58, 18),
                     Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("时间"));

    const QPointF c(width() / 2.0, height() / 2.0 - 9);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(238, 244, 255));
    painter.drawEllipse(c, 31, 31);
    const int iconSize = 28;
    painter.drawPixmap(QPointF(c.x() - iconSize / 2.0, c.y() - iconSize / 2.0),
                       theme::svgPixmap(QStringLiteral("trend"),
                                        QColor(QStringLiteral("#7190EA")), iconSize));
    painter.restore();

    painter.setFont(uiFont(15, QFont::DemiBold));
    painter.setPen(QColor(61, 84, 119));
    painter.drawText(QRectF(20, height() / 2.0 + 33, width() - 40, 24),
                     Qt::AlignCenter, QStringLiteral("暂无历史记录"));
    painter.setFont(uiFont(12));
    painter.setPen(QColor(137, 153, 178));
    painter.drawText(QRectF(20, height() / 2.0 + 58, width() - 40, 22),
                     Qt::AlignCenter, QStringLiteral("选择时间范围和来源后，趋势会在这里展开"));
}

// ---------------------------------------------------------------------------
// ConnectionHero
// ---------------------------------------------------------------------------

ConnectionHero::ConnectionHero(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(302);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void ConnectionHero::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath clip;
    clip.addRoundedRect(bounds, 26, 26);

    QLinearGradient gradient(bounds.topLeft(), bounds.bottomRight());
    gradient.setColorAt(0.0, QColor(QStringLiteral("#205AF7")));
    gradient.setColorAt(0.55, QColor(QStringLiteral("#1B82EF")));
    gradient.setColorAt(1.0, QColor(QStringLiteral("#16BFC9")));
    painter.fillPath(clip, gradient);

    painter.save();
    painter.setClipPath(clip);

    QRadialGradient light(QPointF(bounds.right() - 113, bounds.top() + 102), 190);
    light.setColorAt(0.0, QColor(161, 246, 255, 78));
    light.setColorAt(1.0, QColor(161, 246, 255, 0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(light);
    painter.drawEllipse(QPointF(bounds.right() - 113, bounds.top() + 102), 190, 190);

    const QPointF center(bounds.right() - 111, bounds.center().y() + 3);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(255, 255, 255, 39), 1.4));
    painter.drawEllipse(center, 150, 150);
    painter.setPen(QPen(QColor(255, 255, 255, 32), 1.2));
    painter.drawEllipse(center, 112, 112);
    painter.setPen(QPen(QColor(255, 255, 255, 30), 1.1));
    painter.drawEllipse(center, 73, 73);

    // A deliberately translucent decorative pulse glyph.
    painter.setOpacity(0.19);
    const int glyphSize = 84;
    painter.drawPixmap(QPointF(center.x() - glyphSize / 2.0, center.y() - glyphSize / 2.0),
                       theme::svgPixmap(QStringLiteral("heart-pulse"), QColor(Qt::white), glyphSize));
    painter.setOpacity(1.0);

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(166, 247, 235, 190));
    painter.drawEllipse(QPointF(center.x() + 121, center.y() - 70), 5.0, 5.0);
    painter.setBrush(QColor(255, 230, 153, 175));
    painter.drawEllipse(QPointF(center.x() - 132, center.y() + 62), 3.4, 3.4);
    painter.setBrush(QColor(255, 255, 255, 135));
    painter.drawEllipse(QPointF(center.x() + 65, center.y() + 126), 3.0, 3.0);
    painter.restore();
}

// ---------------------------------------------------------------------------
// ReportHero
// ---------------------------------------------------------------------------

ReportHero::ReportHero(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(300);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void ReportHero::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath clip;
    clip.addRoundedRect(bounds, 26, 26);

    QLinearGradient gradient(bounds.topLeft(), bounds.bottomRight());
    gradient.setColorAt(0.0, QColor(QStringLiteral("#172D59")));
    gradient.setColorAt(0.54, QColor(QStringLiteral("#154A73")));
    gradient.setColorAt(1.0, QColor(QStringLiteral("#12828B")));
    painter.fillPath(clip, gradient);

    painter.save();
    painter.setClipPath(clip);
    QRadialGradient glow(QPointF(bounds.right() - 100, bounds.top() + 90), 210);
    glow.setColorAt(0.0, QColor(75, 228, 213, 70));
    glow.setColorAt(1.0, QColor(75, 228, 213, 0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(glow);
    painter.drawEllipse(QPointF(bounds.right() - 100, bounds.top() + 90), 210, 210);

    // Faint concentric circles echo the brand's health-ring motif.
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(255, 255, 255, 22), 1.2));
    const QPointF center(bounds.right() - 116, bounds.center().y() + 8);
    painter.drawEllipse(center, 160, 160);
    painter.drawEllipse(center, 125, 125);

    // Paper sheets: drawn with QPainter only, not image assets or Web content.
    const QPointF paper(center.x() + 21, center.y() + 3);

    painter.save();
    painter.translate(paper);
    painter.rotate(-11);
    painter.setPen(QPen(QColor(255, 255, 255, 45), 1.2));
    painter.setBrush(QColor(255, 255, 255, 20));
    painter.drawRoundedRect(QRectF(-55, -78, 112, 156), 12, 12);
    painter.restore();

    painter.save();
    painter.translate(paper);
    painter.rotate(8);
    painter.setPen(QPen(QColor(255, 255, 255, 48), 1.2));
    painter.setBrush(QColor(206, 249, 246, 20));
    painter.drawRoundedRect(QRectF(-49, -78, 110, 156), 12, 12);
    painter.restore();

    painter.save();
    painter.translate(paper.x() - 3, paper.y() - 4);
    painter.rotate(2.2);
    QLinearGradient sheet(QPointF(-55, -84), QPointF(55, 84));
    sheet.setColorAt(0.0, QColor(255, 255, 255, 66));
    sheet.setColorAt(1.0, QColor(218, 252, 248, 31));
    painter.setPen(QPen(QColor(255, 255, 255, 106), 1.3));
    painter.setBrush(sheet);
    painter.drawRoundedRect(QRectF(-55, -84, 110, 165), 13, 13);

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(135, 243, 226, 190));
    painter.drawRoundedRect(QRectF(-38, -64, 25, 7), 3.5, 3.5);
    painter.setBrush(QColor(255, 255, 255, 164));
    painter.drawRoundedRect(QRectF(-38, -44, 68, 6), 3, 3);
    painter.setBrush(QColor(255, 255, 255, 91));
    painter.drawRoundedRect(QRectF(-38, -31, 48, 4), 2, 2);

    // Decorative miniature bars, clearly part of the illustration.
    const QVector<QPair<qreal, qreal>> bars = {
        {0.0, 13.0}, {14.0, 24.0}, {28.0, 17.0}, {42.0, 32.0}, {56.0, 23.0}
    };
    for (const auto &bar : bars) {
        const qreal h = bar.second;
        painter.setBrush(QColor(160, 243, 236, 125));
        painter.drawRoundedRect(QRectF(-38 + bar.first, 49 - h, 8, h), 4, 4);
    }
    painter.setBrush(QColor(255, 255, 255, 85));
    painter.drawRoundedRect(QRectF(-38, 61, 68, 5), 2.5, 2.5);
    painter.restore();

    painter.restore();
}

} // namespace pulselab::ui
