#include "ui/EmptyState.h"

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
    button->setStyleSheet(QStringLiteral(
        "QPushButton { background: qlineargradient(x1:0, y1:0, x2:1, y2:1,"
        " stop:0 #7C5CFF, stop:1 #4D7BFF); color: white; border: none;"
        " border-radius: 21px; font-size: 13px; font-weight: 600; }"
        "QPushButton:hover { background: qlineargradient(x1:0, y1:0, x2:1, y2:1,"
        " stop:0 #8C70FF, stop:1 #5D88FF); }"
        "QPushButton:pressed { background: #6A4CE8; }"));
    connect(button, &QPushButton::clicked, this, &EmptyState::openClicked);
    button->setObjectName(QStringLiteral("emptyOpenButton"));
    button->move((width() - button->width()) / 2, height() / 2 + 96);
    button->show();
}

void EmptyState::resizeEvent(QResizeEvent*)
{
    if (auto* button = findChild<QPushButton*>(QStringLiteral("emptyOpenButton")))
        button->move((width() - button->width()) / 2, height() / 2 + 96);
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

    painter.fillRect(rect(), QColor(9, 11, 16));

    const QPointF center(width() / 2.0, height() / 2.0);
    QRadialGradient glow(center + QPointF(0, -130), 330);
    glow.setColorAt(0.0, QColor(124, 92, 255, m_hover ? 46 : 34));
    glow.setColorAt(1.0, QColor(9, 11, 16, 0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(glow);
    painter.drawEllipse(center + QPointF(0, -130), 330, 330);

    const QRectF iconRect(center.x() - 46, center.y() - 198, 92, 92);
    QLinearGradient iconGradient(iconRect.topLeft(), iconRect.bottomRight());
    iconGradient.setColorAt(0.0, QColor(124, 92, 255));
    iconGradient.setColorAt(1.0, QColor(53, 207, 255));
    QPainterPath iconPath;
    iconPath.addRoundedRect(iconRect, 26, 26);
    painter.fillPath(iconPath, iconGradient);

    QPainterPath triangle;
    const QPointF triangleCenter = iconRect.center() + QPointF(3, 0);
    triangle.moveTo(triangleCenter + QPointF(-14, -20));
    triangle.lineTo(triangleCenter + QPointF(22, 0));
    triangle.lineTo(triangleCenter + QPointF(-14, 20));
    triangle.closeSubpath();
    painter.setBrush(QColor(255, 255, 255, 240));
    painter.drawPath(triangle);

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

    QFont hintFont = font();
    hintFont.setPixelSize(11);
    painter.setFont(hintFont);
    painter.setPen(QColor(96, 104, 122));
    painter.drawText(QRectF(0, center.y() + 32, width(), 22), Qt::AlignCenter,
                     QStringLiteral("支持 MP4 · MKV · AVI · MOV · WEBM · FLV 等格式"));
}
