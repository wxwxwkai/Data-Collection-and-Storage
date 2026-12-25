#include "ui/widgets/page_header.h"

#include "ui/widgets/ui_kit.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace pulselab::ui {

PageHeader::PageHeader(const QString &title, const QString &subtitle, QWidget *parent,
                       const QString &statusTag)
    : QWidget(parent)
{
    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(14);

    auto *titles = new QVBoxLayout;
    titles->setContentsMargins(0, 0, 0, 0);
    titles->setSpacing(5);
    auto *titleLabel = makeLabel(title, QStringLiteral("pageTitle"), this);
    titleLabel->setObjectName(QStringLiteral("pageTitle"));
    auto *subtitleLabel = makeLabel(subtitle, QStringLiteral("pageSubtitle"), this);
    subtitleLabel->setObjectName(QStringLiteral("pageSubtitle"));
    titles->addWidget(titleLabel);
    titles->addWidget(subtitleLabel);

    m_actions = new QHBoxLayout;
    m_actions->setContentsMargins(0, 0, 0, 0);
    m_actions->setSpacing(10);

    root->addLayout(titles);
    root->addStretch(1);
    root->addLayout(m_actions);
    if (!statusTag.isEmpty()) {
        root->addWidget(makePill(statusTag, QStringLiteral("blue"), this), Qt::AlignVCenter);
    }
}

void PageHeader::addAction(QWidget *widget)
{
    widget->setParent(this);
    m_actions->addWidget(widget);
}

} // namespace pulselab::ui
