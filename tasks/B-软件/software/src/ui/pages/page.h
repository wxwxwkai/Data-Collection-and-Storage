#pragma once

#include <QWidget>

class QVBoxLayout;

namespace pulselab::ui {

// Common base for the six native preview pages. It provides a consistent
// content margin and a single channel for honest "not wired yet" notices.
class PreviewPage : public QWidget {
    Q_OBJECT

public:
    explicit PreviewPage(const QString &pageId, QWidget *parent = nullptr);
    QVBoxLayout *contentLayout() const;

signals:
    void previewRequested(const QString &message);

protected:
    void notifyPreview(const QString &feature);

private:
    QVBoxLayout *m_content = nullptr;
};

} // namespace pulselab::ui
