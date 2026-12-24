#include "ui/pages/page.h"

#include <QVBoxLayout>

namespace pulselab::ui {

PreviewPage::PreviewPage(const QString &pageId, QWidget *parent)
    : QWidget(parent)
{
    setObjectName(pageId);
    setAttribute(Qt::WA_StyledBackground, true);

    m_content = new QVBoxLayout(this);
    m_content->setContentsMargins(32, 27, 32, 26);
    m_content->setSpacing(18);
}

QVBoxLayout *PreviewPage::contentLayout() const
{
    return m_content;
}

void PreviewPage::notifyPreview(const QString &feature)
{
    emit previewRequested(
        QStringLiteral("界面预览 · %1将在后续实现步骤接入").arg(feature));
}

} // namespace pulselab::ui
