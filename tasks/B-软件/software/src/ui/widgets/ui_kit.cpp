#include "ui/widgets/ui_kit.h"

#include "ui/theme.h"
#include "ui/widgets/icon_label.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QPushButton>
#include <QSizePolicy>
#include <QVBoxLayout>

namespace pulselab::ui {

QLabel *makeLabel(const QString &text, const QString &role, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setProperty("role", role);
    label->setTextInteractionFlags(Qt::NoTextInteraction);
    return label;
}

QLabel *makePill(const QString &text, const QString &tone, QWidget *parent)
{
    auto *pill = new QLabel(text, parent);
    pill->setProperty("tone", tone);
    pill->setAlignment(Qt::AlignCenter);
    pill->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    return pill;
}

QPushButton *makeButton(const QString &text,
                        const QString &variant,
                        const QString &iconName,
                        QWidget *parent,
                        const QColor &iconColor)
{
    auto *button = new QPushButton(text, parent);
    button->setProperty("variant", variant);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::StrongFocus);
    button->setIconSize(QSize(18, 18));

    int height = 42;
    QColor ink = iconColor;
    if (variant == QStringLiteral("primary")) {
        ink = QColor(QStringLiteral("#FFFFFF"));
    } else if (variant == QStringLiteral("secondary")) {
        ink = QColor(QStringLiteral("#385A87"));
    } else if (variant == QStringLiteral("softBlue")) {
        ink = QColor(QStringLiteral("#2767E8"));
    } else if (variant == QStringLiteral("softMint")) {
        ink = QColor(QStringLiteral("#0D9079"));
    } else if (variant == QStringLiteral("warm")) {
        ink = QColor(QStringLiteral("#CE5C56"));
    } else if (variant == QStringLiteral("hero")) {
        ink = QColor(QStringLiteral("#1756C4"));
    } else if (variant == QStringLiteral("glass")) {
        ink = QColor(QStringLiteral("#FFFFFF"));
    } else if (variant == QStringLiteral("ghost")) {
        ink = QColor(QStringLiteral("#95A4BA"));
    } else if (variant == QStringLiteral("filter")) {
        ink = QColor(QStringLiteral("#587294"));
        height = 38;
    } else if (variant == QStringLiteral("segment")) {
        ink = QColor(QStringLiteral("#56749B"));
        height = 34;
    }

    if (!iconName.isEmpty()) {
        button->setIcon(theme::icon(iconName, ink, 18));
    }
    button->setFixedHeight(height);
    return button;
}

QFrame *makeCard(const QString &objectName, QWidget *parent)
{
    auto *frame = new QFrame(parent);
    frame->setObjectName(objectName);
    frame->setFrameShape(QFrame::NoFrame);
    frame->setAttribute(Qt::WA_StyledBackground, true);
    return frame;
}

QFrame *makeIconTile(const QString &iconName,
                     const QString &iconColor,
                     const QString &backgroundColor,
                     int size,
                     int radius,
                     QWidget *parent)
{
    auto *tile = new QFrame(parent);
    tile->setObjectName(QStringLiteral("iconTile"));
    tile->setFixedSize(size, size);
    tile->setStyleSheet(
        QStringLiteral("QFrame#iconTile { background-color: %1; border: none; border-radius: %2px; }")
            .arg(backgroundColor)
            .arg(radius));

    auto *layout = new QHBoxLayout(tile);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setAlignment(Qt::AlignCenter);
    const int iconSize = qMax(18, qRound(size * 0.48));
    layout->addWidget(new IconLabel(iconName, QColor(iconColor), iconSize, tile));
    return tile;
}

QLabel *makeNumberBadge(const QString &text,
                        const QString &foreground,
                        const QString &background,
                        int size,
                        QWidget *parent)
{
    auto *badge = new QLabel(text, parent);
    badge->setAlignment(Qt::AlignCenter);
    badge->setFixedSize(size, size);
    badge->setStyleSheet(
        QStringLiteral("QLabel { background-color: %1; color: %2; border-radius: %3px; "
                       "font-family: \"Segoe UI\"; font-size: 13px; font-weight: 700; }")
            .arg(background, foreground)
            .arg(size / 2));
    return badge;
}

QFrame *makeSummaryCard(const QString &iconName,
                        const QString &iconColor,
                        const QString &iconBackground,
                        const QString &label,
                        const QString &value,
                        const QString &suffix,
                        QWidget *parent)
{
    auto *card = makeCard(QStringLiteral("card"), parent);
    card->setMinimumHeight(102);
    card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *layout = new QHBoxLayout(card);
    layout->setContentsMargins(20, 17, 20, 17);
    layout->setSpacing(14);
    layout->addWidget(makeIconTile(iconName, iconColor, iconBackground, 47, 15, card),
                      Qt::AlignVCenter);

    auto *text = new QVBoxLayout;
    text->setContentsMargins(0, 0, 0, 0);
    text->setSpacing(2);
    text->addWidget(makeLabel(label, QStringLiteral("metricLabel"), card));
    auto *valueRow = new QHBoxLayout;
    valueRow->setContentsMargins(0, 0, 0, 0);
    valueRow->setSpacing(6);
    valueRow->addWidget(makeLabel(value, QStringLiteral("metricValue"), card), 0, Qt::AlignBaseline);
    if (!suffix.isEmpty()) {
        valueRow->addWidget(makeLabel(suffix, QStringLiteral("metricUnit"), card), 0, Qt::AlignBaseline);
    }
    valueRow->addStretch();
    text->addLayout(valueRow);
    layout->addLayout(text, 1);
    return card;
}

QFrame *makeHorizontalRule(QWidget *parent)
{
    auto *line = new QFrame(parent);
    line->setObjectName(QStringLiteral("innerLine"));
    line->setFixedHeight(1);
    return line;
}

QFrame *makeVerticalRule(QWidget *parent)
{
    auto *line = new QFrame(parent);
    line->setObjectName(QStringLiteral("verticalLine"));
    line->setFixedWidth(1);
    return line;
}

} // namespace pulselab::ui
