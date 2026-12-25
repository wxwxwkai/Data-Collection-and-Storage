#include "ui/widgets/sidebar.h"

#include "ui/theme.h"
#include "ui/widgets/icon_label.h"
#include "ui/widgets/ui_kit.h"

#include <QFrame>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QPushButton>
#include <QRadialGradient>
#include <QSignalBlocker>
#include <QStringList>
#include <QVBoxLayout>

namespace pulselab::ui {

QStringList Sidebar::pageNames()
{
    return {
        QStringLiteral("受测者与设备管理"),
        QStringLiteral("连接与校准"),
        QStringLiteral("实时脉搏监测"),
        QStringLiteral("异常告警"),
        QStringLiteral("历史趋势分析"),
        QStringLiteral("报告导出")
    };
}

QStringList Sidebar::pageKeys()
{
    return {
        QStringLiteral("subject_device"),
        QStringLiteral("connection"),
        QStringLiteral("monitoring"),
        QStringLiteral("alerts"),
        QStringLiteral("history"),
        QStringLiteral("report")
    };
}

Sidebar::Sidebar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("sidebar"));
    setFixedWidth(252);
    setAttribute(Qt::WA_StyledBackground, false);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(22, 29, 22, 23);
    root->setSpacing(0);

    // Brand lock-up.
    auto *brand = new QHBoxLayout;
    brand->setContentsMargins(0, 0, 0, 0);
    brand->setSpacing(12);
    auto *brandMark = makeCard(QStringLiteral("brandMark"), this);
    brandMark->setFixedSize(45, 45);
    auto *markLayout = new QHBoxLayout(brandMark);
    markLayout->setContentsMargins(0, 0, 0, 0);
    markLayout->setAlignment(Qt::AlignCenter);
    markLayout->addWidget(new IconLabel(QStringLiteral("heart-pulse"), Qt::white, 26, brandMark));
    brand->addWidget(brandMark);

    auto *brandText = new QVBoxLayout;
    brandText->setContentsMargins(0, 0, 0, 0);
    brandText->setSpacing(1);
    auto *brandName = makeLabel(QStringLiteral("脉迹"), QStringLiteral("sideBrand"), this);
    auto *brandEnglish = makeLabel(QStringLiteral("PULSELAB · HEALTH LAB"), QStringLiteral("sideBrandEn"), this);
    brandText->addWidget(brandName);
    brandText->addWidget(brandEnglish);
    brand->addLayout(brandText);
    brand->addStretch();
    root->addLayout(brand);
    root->addSpacing(38);

    auto *section = makeLabel(QStringLiteral("健康工作台"), QStringLiteral("sideSection"), this);
    root->addWidget(section);
    root->addSpacing(11);

    const QStringList names = pageNames();
    const QStringList keys = pageKeys();
    const QStringList icons = {
        QStringLiteral("users"),
        QStringLiteral("link"),
        QStringLiteral("heart-pulse"),
        QStringLiteral("shield-alert"),
        QStringLiteral("trend"),
        QStringLiteral("file-text")
    };
    const QColor idleInk(QStringLiteral("#8CA7CC"));
    const QColor activeInk(QStringLiteral("#2E6FEA"));

    for (int i = 0; i < names.size(); ++i) {
        auto *button = new QPushButton(names.at(i), this);
        button->setObjectName(QStringLiteral("navButton"));
        button->setProperty("pageKey", keys.at(i));
        button->setAccessibleName(names.at(i));
        button->setCheckable(true);
        button->setAutoExclusive(true);
        button->setFixedHeight(50);
        button->setIconSize(QSize(21, 21));
        button->setIcon(theme::icon(icons.at(i), idleInk, 21));
        button->setCursor(Qt::PointingHandCursor);
        button->setFocusPolicy(Qt::StrongFocus);
        m_items.push_back({button, icons.at(i)});
        root->addWidget(button);
        if (i + 1 < names.size()) {
            root->addSpacing(8);
        }
        connect(button, &QPushButton::toggled, this, [this, i, activeInk, idleInk](bool checked) {
            m_items.at(i).button->setIcon(theme::icon(m_items.at(i).iconName,
                                                        checked ? activeInk : idleInk, 21));
            if (checked && m_currentIndex != i) {
                m_currentIndex = i;
                emit navigationRequested(i);
            }
        });
    }

    root->addStretch(1);

    m_userButton = new QPushButton(this);
    m_userButton->setObjectName(QStringLiteral("userMenuButton"));
    m_userButton->setFixedHeight(68);
    m_userButton->setCursor(Qt::PointingHandCursor);
    m_userButton->setFocusPolicy(Qt::StrongFocus);
    m_userButton->setAccessibleDescription(
        QStringLiteral("打开账户设置：修改昵称、登录密码、绑定手机号或退出登录"));
    auto *userLayout = new QHBoxLayout(m_userButton);
    userLayout->setContentsMargins(8, 8, 8, 8);
    userLayout->setSpacing(9);

    m_userAvatar = new QLabel(m_userButton);
    m_userAvatar->setObjectName(QStringLiteral("userAvatarLabel"));
    m_userAvatar->setFixedSize(36, 36);
    m_userAvatar->setAlignment(Qt::AlignCenter);
    m_userAvatar->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    userLayout->addWidget(m_userAvatar);

    auto *userText = new QVBoxLayout;
    userText->setContentsMargins(0, 0, 0, 0);
    userText->setSpacing(0);
    m_userNickname = new QLabel(m_userButton);
    m_userNickname->setObjectName(QStringLiteral("userNicknameLabel"));
    m_userNickname->setTextFormat(Qt::PlainText);
    m_userNickname->setMaximumWidth(146);
    m_userNickname->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_userRole = new QLabel(m_userButton);
    m_userRole->setObjectName(QStringLiteral("userRoleLabel"));
    m_userRole->setTextFormat(Qt::PlainText);
    m_userRole->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    userText->addWidget(m_userNickname);
    userText->addWidget(m_userRole);
    userLayout->addLayout(userText, 1);

    auto *chevron = new QLabel(QStringLiteral("›"), m_userButton);
    chevron->setObjectName(QStringLiteral("userMenuChevron"));
    chevron->setAlignment(Qt::AlignCenter);
    chevron->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    userLayout->addWidget(chevron);
    root->addWidget(m_userButton);
    root->addSpacing(14);

    connect(m_userButton, &QPushButton::clicked, this, &Sidebar::accountMenuRequested);

    auto *note = makeCard(QStringLiteral("sidebarNote"), this);
    auto *noteLayout = new QVBoxLayout(note);
    noteLayout->setContentsMargins(15, 14, 15, 14);
    noteLayout->setSpacing(7);
    auto *noteTop = new QHBoxLayout;
    noteTop->setContentsMargins(0, 0, 0, 0);
    noteTop->setSpacing(8);
    noteTop->addWidget(new IconLabel(QStringLiteral("shield"), QColor(QStringLiteral("#70E3CC")), 18, note));
    noteTop->addWidget(makeLabel(QStringLiteral("教学观察模式"), QStringLiteral("sideNoteTitle"), note));
    noteTop->addStretch();
    noteLayout->addLayout(noteTop);
    auto *noteBody = makeLabel(
        QStringLiteral("测量仅用于教学演示，\n不作为医疗诊断依据。"),
        QStringLiteral("sideNoteBody"), note);
    noteBody->setWordWrap(true);
    noteLayout->addWidget(noteBody);
    noteLayout->addSpacing(2);
    noteLayout->addWidget(makeLabel(QStringLiteral("●  本地原生界面 · 离线预览"),
                                    QStringLiteral("sideOnline"), note));
    root->addWidget(note);
    root->addSpacing(17);

    auto *version = makeLabel(QStringLiteral("PULSELAB  /  v0.2.0 · UI PREVIEW"),
                              QStringLiteral("sideVersion"), this);
    root->addWidget(version);
    setUserProfile(QStringLiteral("本地访客"), QStringLiteral("预览模式"));
}

int Sidebar::currentIndex() const
{
    return m_currentIndex;
}

void Sidebar::setCurrentIndex(int index)
{
    if (index < 0 || index >= m_items.size()) {
        return;
    }
    m_currentIndex = index;
    for (int i = 0; i < m_items.size(); ++i) {
        QSignalBlocker blocker(m_items.at(i).button);
        m_items.at(i).button->setChecked(i == index);
        m_items.at(i).button->setIcon(theme::icon(m_items.at(i).iconName,
            i == index ? QColor(QStringLiteral("#2E6FEA")) : QColor(QStringLiteral("#8CA7CC")), 21));
    }
}

void Sidebar::setUserProfile(const QString &nickname, const QString &roleLabel)
{
    if (!m_userButton || !m_userAvatar || !m_userNickname || !m_userRole) {
        return;
    }
    const QString cleanNickname = nickname.trimmed().isEmpty()
        ? QStringLiteral("本地用户") : nickname.trimmed();
    const QString cleanRole = roleLabel.trimmed().isEmpty()
        ? QStringLiteral("普通用户") : roleLabel.trimmed();
    QString initial = cleanNickname.left(1);
    if (initial.size() == 1 && initial.at(0).isHighSurrogate()) {
        initial = cleanNickname.left(2);
    }
    m_userAvatar->setText(initial.toUpper());
    m_userButton->ensurePolished();
    m_userNickname->setText(QFontMetrics(m_userNickname->font()).elidedText(
        cleanNickname, Qt::ElideRight, 146));
    m_userRole->setText(cleanRole);
    m_userButton->setAccessibleName(
        QStringLiteral("账户设置：%1（%2）").arg(cleanNickname, cleanRole));
    m_userButton->setToolTip(
        QStringLiteral("%1 · %2\n点击打开账户设置").arg(cleanNickname, cleanRole));
}

void Sidebar::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    QLinearGradient background(0, 0, width(), height());
    background.setColorAt(0.0, QColor(QStringLiteral("#0C1830")));
    background.setColorAt(0.48, QColor(QStringLiteral("#112848")));
    background.setColorAt(1.0, QColor(QStringLiteral("#0D3048")));
    painter.fillRect(rect(), background);

    // Soft ambient teal/blue light behind the header and bottom note.
    QRadialGradient topGlow(QPointF(width() + 4, 112), 250);
    topGlow.setColorAt(0.0, QColor(49, 169, 231, 75));
    topGlow.setColorAt(1.0, QColor(49, 169, 231, 0));
    painter.fillRect(rect(), topGlow);

    QRadialGradient bottomGlow(QPointF(8, height() - 98), 236);
    bottomGlow.setColorAt(0.0, QColor(32, 201, 178, 52));
    bottomGlow.setColorAt(1.0, QColor(32, 201, 178, 0));
    painter.fillRect(rect(), bottomGlow);

    // A quiet constellation of dots adds depth without competing with text.
    painter.setPen(Qt::NoPen);
    for (int row = 0; row < 5; ++row) {
        for (int col = 0; col < 5; ++col) {
            painter.setBrush(QColor(166, 225, 255, row + col < 4 ? 20 : 10));
            painter.drawEllipse(QPointF(165 + col * 16, 39 + row * 16), 1.15, 1.15);
        }
    }
}

} // namespace pulselab::ui
