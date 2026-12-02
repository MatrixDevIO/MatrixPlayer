#include "ui/VolumeSlider.h"

#include "ui/Theme.h"

#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

VolumeSlider::VolumeSlider(QWidget* parent)
    : QWidget(parent)
{
    setFixedSize(64, 24);
    setCursor(Qt::PointingHandCursor);
    setMouseTracking(true);
}

void VolumeSlider::setValue(int value)
{
    value = std::max(0, std::min(100, value));
    if (m_value == value)
        return;
    m_value = value;
    update();
}

void VolumeSlider::setVertical(bool vertical)
{
    if (m_vertical == vertical)
        return;
    m_vertical = vertical;
    setFixedSize(vertical ? 26 : 64, vertical ? 128 : 24);
    update();
}

QRectF VolumeSlider::trackRect() const
{
    if (m_vertical)
        return QRectF(width() / 2.0 - 2.5, 6.0, 5.0, height() - 12.0);
    return QRectF(4.0, height() / 2.0 - 2.0, width() - 8.0, 4.0);
}

void VolumeSlider::updateFromPosition(const QPointF& position)
{
    const QRectF track = trackRect();
    double ratio = 0.0;
    if (m_vertical)
        ratio = (track.bottom() - position.y()) / track.height();
    else
        ratio = (position.x() - track.left()) / track.width();
    ratio = std::max(0.0, std::min(1.0, ratio));
    const int value = static_cast<int>(std::lround(ratio * 100.0));
    if (value != m_value) {
        m_value = value;
        emit valueChanged(m_value);
        update();
    }
}

void VolumeSlider::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF track = trackRect();
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 255, 255, m_hovered ? 46 : 32));
    painter.drawRoundedRect(track, 2.5, 2.5);

    if (m_value > 0) {
        QRectF progress = track;
        if (m_vertical) {
            const qreal filled = track.height() * m_value / 100.0;
            progress.setTop(track.bottom() - filled);
        } else {
            progress.setWidth(track.width() * m_value / 100.0);
        }

        QLinearGradient gradient = m_vertical
            ? QLinearGradient(progress.bottomLeft(), progress.topLeft())
            : QLinearGradient(progress.topLeft(), progress.topRight());
        gradient.setColorAt(0.0, Theme::accent());
        gradient.setColorAt(1.0, Theme::accentSecondary());
        painter.setBrush(gradient);
        painter.drawRoundedRect(progress, 2.5, 2.5);

        const QPointF center = m_vertical
            ? QPointF(track.center().x(), progress.top())
            : QPointF(progress.right(), track.center().y());
        painter.setBrush(QColor(255, 255, 255));
        painter.drawEllipse(center, m_hovered ? 5.0 : 3.8, m_hovered ? 5.0 : 3.8);
    }
}

void VolumeSlider::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
        updateFromPosition(event->position());
}

void VolumeSlider::mouseMoveEvent(QMouseEvent* event)
{
    if (event->buttons() & Qt::LeftButton)
        updateFromPosition(event->position());
}

void VolumeSlider::wheelEvent(QWheelEvent* event)
{
    const int steps = event->angleDelta().y() / 120;
    if (steps == 0) {
        event->ignore();
        return;
    }
    const int value = std::max(0, std::min(100, m_value + steps * 5));
    if (value != m_value) {
        m_value = value;
        emit valueChanged(m_value);
        update();
    }
    event->accept();
}

void VolumeSlider::enterEvent(QEnterEvent* event)
{
    m_hovered = true;
    update();
    QWidget::enterEvent(event);
}

void VolumeSlider::leaveEvent(QEvent* event)
{
    m_hovered = false;
    update();
    QWidget::leaveEvent(event);
}
