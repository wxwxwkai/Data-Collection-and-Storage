#pragma once

#include <QWidget>

class QHBoxLayout;

namespace pulselab::ui {

// Consistent title/subtitle block with right-aligned page actions and a
// persistent "step 02 interface preview" honesty tag.
class PageHeader final : public QWidget {
public:
    PageHeader(const QString &title, const QString &subtitle, QWidget *parent = nullptr,
               const QString &statusTag = QStringLiteral("步骤 02 · 界面预览"));
    void addAction(QWidget *widget);

private:
    QHBoxLayout *m_actions = nullptr;
};

} // namespace pulselab::ui
