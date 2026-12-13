#include "ui/AdOverlay.h"

#include "ui/BrandLogo.h"
#include "ui/Theme.h"

#include <QGraphicsDropShadowEffect>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadialGradient>

namespace {

constexpr int kCardWidth = 282;
constexpr int kCardHeight = 110;

} // namespace

AdOverlay::AdOverlay(QWidget* parent)
    : QWidget(parent)
{
    setFixedSize(kCardWidth, kCardHeight);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setFocusPolicy(Qt::NoFocus);

    auto* shadow = new QGraphicsDropShadowEffect(this);
    shadow->setBlurRadius(26.0);
    shadow->setOffset(0.0, 6.0);
    shadow->setColor(QColor(0, 0, 0, 180));
    setGraphicsEffect(shadow);

    m_badge = new QLabel(QStringLiteral("广告"), this);
    m_badge->setAlignment(Qt::AlignCenter);
    m_badge->setFixedSize(34, 18);
    m_badge->move(14, 12);
    m_badge->setStyleSheet(QStringLiteral(
        "color: #B9C0D0; font-size: 11px; background: rgba(255,255,255,28);"
        " border-radius: 4px;"));

    m_closeButton = new QPushButton(QStringLiteral("\u00D7"), this);
    m_closeButton->setFixedSize(22, 22);
    m_closeButton->move(kCardWidth - 22 - 10, 10);
    m_closeButton->setCursor(Qt::PointingHandCursor);
    m_closeButton->setFocusPolicy(Qt::NoFocus);
    m_closeButton->setToolTip(QStringLiteral("关闭广告"));
    m_closeButton->setStyleSheet(QStringLiteral(
        "QPushButton { background: rgba(255,255,255,30); border: none;"
        " border-radius: 11px; color: #DCE0EA; font-size: 13px; padding: 0; }"
        "QPushButton:hover { background: rgba(255,255,255,70); color: #FFFFFF; }"
        "QPushButton:pressed { background: rgba(255,255,255,110); }"));
    connect(m_closeButton, &QPushButton::clicked, this, &AdOverlay::hideAd);

    m_title = new QLabel(QStringLiteral("MatrixPlayer PRO"), this);
    m_title->setStyleSheet(QStringLiteral(
        "color: #F4F6FC; font-size: 16px; font-weight: 700;"));
    m_title->move(64, 36);
    m_title->adjustSize();

    m_subtitle = new QLabel(QStringLiteral("去广告 · 4K 超清 · 全格式播放"), this);
    m_subtitle->setStyleSheet(QStringLiteral("color: #9AA2B6; font-size: 12px;"));
    m_subtitle->move(64, 64);
    m_subtitle->adjustSize();

    hide();
}

void AdOverlay::showAd()
{
    show();
    raise();
}

void AdOverlay::hideAd()
{
    hide();
}

void AdOverlay::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF card = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
    QPainterPath cardPath;
    cardPath.addRoundedRect(card, 14, 14);

    painter.setPen(Qt::NoPen);
    QLinearGradient background(card.topLeft(), card.bottomRight());
    background.setColorAt(0.0, Theme::withAlpha(Theme::elevated().lighter(112), 242));
    background.setColorAt(1.0, Theme::withAlpha(Theme::background().lighter(105), 242));
    painter.setBrush(background);
    painter.drawPath(cardPath);

    // 右上角品牌色光晕：让卡片在深色画面上有一点层次，但不抢画面。
    painter.save();
    painter.setClipPath(cardPath);
    QRadialGradient glow(card.right() - 46, card.top() + 30, 120);
    glow.setColorAt(0.0, Theme::withAlpha(Theme::accent(), 46));
    glow.setColorAt(0.55, Theme::withAlpha(Theme::accentSecondary(), 16));
    glow.setColorAt(1.0, Theme::withAlpha(Theme::accentSecondary(), 0));
    painter.fillRect(card, glow);
    painter.restore();

    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(255, 255, 255, 34), 1.0));
    painter.drawPath(cardPath);

    BrandLogo::paint(painter, QRectF(14, 42, 38, 38), true, 0.35);
}
