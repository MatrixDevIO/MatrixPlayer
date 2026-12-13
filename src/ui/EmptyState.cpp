#include "ui/EmptyState.h"

#include "ui/BrandLogo.h"
#include "ui/Theme.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadialGradient>
#include <QVBoxLayout>

EmptyState::EmptyState(QWidget* parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setAutoFillBackground(false);
    setMouseTracking(true);

    auto* button = new QPushButton(QStringLiteral("打开视频"), this);
    button->setCursor(Qt::PointingHandCursor);
    button->setFixedSize(150, 42);
    connect(button, &QPushButton::clicked, this, &EmptyState::openClicked);
    button->setObjectName(QStringLiteral("emptyOpenButton"));
    button->move((width() - button->width()) / 2, height() / 2 + 52);
    button->show();
    refreshTheme();
}

void EmptyState::refreshTheme()
{
    if (auto* button = findChild<QPushButton*>(QStringLiteral("emptyOpenButton"))) {
        const QString accent = Theme::accentHex();
        const QString deep = Theme::deepHex();
        const QString hover = Theme::hoverHex();
        const QString deepHover = Theme::accentDeep().lighter(112).name();
        const QString pressed = Theme::accentDeep().darker(110).name();
        button->setStyleSheet(QStringLiteral(
            "QPushButton { background: qlineargradient(x1:0, y1:0, x2:1, y2:1,"
            " stop:0 %1, stop:1 %2); color: white; border: none;"
            " border-radius: 21px; font-size: 13px; font-weight: 600; }"
            "QPushButton:hover { background: qlineargradient(x1:0, y1:0, x2:1, y2:1,"
            " stop:0 %3, stop:1 %4); }"
            "QPushButton:pressed { background: %5; }")
            .arg(accent, deep, hover, deepHover, pressed));
    }
    update();
}

void EmptyState::resizeEvent(QResizeEvent*)
{
    if (auto* button = findChild<QPushButton*>(QStringLiteral("emptyOpenButton")))
        button->move((width() - button->width()) / 2, height() / 2 + 52);
}

void EmptyState::enterEvent(QEnterEvent*)
{
    m_hover = true;
    update();
}

void EmptyState::leaveEvent(QEvent*)
{
    m_hover = false;
    update();
}

void EmptyState::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    painter.fillRect(rect(), Theme::background());

    const QPointF center(width() / 2.0, height() / 2.0);
    QRadialGradient glow(center + QPointF(0, -130), 330);
    glow.setColorAt(0.0, Theme::withAlpha(Theme::accent(), m_hover ? 46 : 34));
    glow.setColorAt(1.0, Theme::withAlpha(Theme::background(), 0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(glow);
    painter.drawEllipse(center + QPointF(0, -130), 330, 330);

    const QRectF iconRect(center.x() - 46, center.y() - 198, 92, 92);
    BrandLogo::paint(painter, iconRect, true, 0.55);

    QFont titleFont = font();
    titleFont.setPixelSize(27);
    titleFont.setWeight(QFont::DemiBold);
    painter.setFont(titleFont);
    painter.setPen(QColor(240, 244, 252));
    painter.drawText(QRectF(0, center.y() - 78, width(), 40), Qt::AlignCenter,
                     QStringLiteral("MatrixPlayer"));

    QFont subtitleFont = font();
    subtitleFont.setPixelSize(13);
    painter.setFont(subtitleFont);
    painter.setPen(QColor(150, 160, 180));
    painter.drawText(QRectF(0, center.y() - 36, width(), 28), Qt::AlignCenter,
                     QStringLiteral("拖入视频文件，或点击下方按钮开始播放"));
}
