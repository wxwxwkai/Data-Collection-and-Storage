#pragma once

#include <QColor>
#include <QWidget>

namespace pulselab::ui {

// Soft orbital illustration used in empty states. It is decoration only.
class OrbIllustration final : public QWidget {
public:
    OrbIllustration(const QString &iconName,
                    const QColor &accent,
                    const QColor &softBackground,
                    int diameter = 132,
                    QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_iconName;
    QColor m_accent;
    QColor m_softBackground;
    int m_diameter = 132;
};

// Three decorative rounded arcs around "--". No progress or measurement is
// encoded here; the placeholder state remains explicit.
class HeartRing final : public QWidget {
public:
    explicit HeartRing(QWidget *parent = nullptr);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

// Empty waveform surface: soft grid + a faint illustrative trace. The widget
// itself paints the honesty label "示意图形 · 非实测波形".
class WaveformPreview final : public QWidget {
public:
    explicit WaveformPreview(QWidget *parent = nullptr);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

// Empty trend surface. It deliberately contains no invented curve or points.
class TrendPreview final : public QWidget {
public:
    explicit TrendPreview(QWidget *parent = nullptr);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

// Custom-painted blue/teal introduction panel for the connection page.
class ConnectionHero final : public QWidget {
public:
    explicit ConnectionHero(QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
};

// Custom-painted navy/teal report panel with a translucent paper illustration.
class ReportHero final : public QWidget {
public:
    explicit ReportHero(QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
};

} // namespace pulselab::ui
