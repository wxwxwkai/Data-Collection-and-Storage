#pragma once

#include <QColor>
#include <QLabel>
#include <QString>

class QFrame;
class QPushButton;
class QWidget;

namespace pulselab::ui {

QLabel *makeLabel(const QString &text, const QString &role, QWidget *parent = nullptr);

// Small rounded status capsule. Known tones: blue, cyan, mint, violet, amber,
// coral, neutral, glass, darkGlass.
QLabel *makePill(const QString &text, const QString &tone, QWidget *parent = nullptr);

QPushButton *makeButton(const QString &text,
                        const QString &variant,
                        const QString &iconName = QString(),
                        QWidget *parent = nullptr,
                        const QColor &iconColor = QColor());

QFrame *makeCard(const QString &objectName = QStringLiteral("card"), QWidget *parent = nullptr);

QFrame *makeIconTile(const QString &iconName,
                     const QString &iconColor,
                     const QString &backgroundColor,
                     int size = 46,
                     int radius = 14,
                     QWidget *parent = nullptr);

QLabel *makeNumberBadge(const QString &text,
                        const QString &foreground,
                        const QString &background,
                        int size = 36,
                        QWidget *parent = nullptr);

QFrame *makeSummaryCard(const QString &iconName,
                        const QString &iconColor,
                        const QString &iconBackground,
                        const QString &label,
                        const QString &value,
                        const QString &suffix,
                        QWidget *parent = nullptr);

QFrame *makeHorizontalRule(QWidget *parent = nullptr);
QFrame *makeVerticalRule(QWidget *parent = nullptr);

} // namespace pulselab::ui
