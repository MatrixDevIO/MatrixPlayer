#include "ui/SeekSlider.h"

#include "core/FFmpegUtils.h"
#include "ui/Theme.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFontMetrics>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QStandardPaths>

#include <algorithm>

static void seekLog(const QString& message)
{
    QFile f(QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                .filePath(QStringLiteral("mp_seek.log")));
    if (f.open(QIODevice::Append | QIODevice::Text))
        f.write((QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz "))
                 + message + QLatin1Char('\n')).toUtf8());
}

SeekSlider::SeekSlider(QWidget* parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setMinimumHeight(30);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setCursor(Qt::PointingHandCursor);
}

void SeekSlider::setRange(qint64 minimum, qint64 maximum)
{
    m_minimum = std::max<qint64>(0, minimum);
    m_maximum = std::max(m_minimum, maximum);
    m_value = std::max(m_minimum, std::min(m_value, m_maximum));
    update();
}

void SeekSlider::setValue(qint64 value)
{
    if (m_dragging) {
        seekLog(QStringLiteral("setValue ignored (dragging) value=%1").arg(value));
        return;
    }
    const qint64 clamped = std::max(m_minimum, std::min(value, m_maximum));
    if (m_value == clamped)
        return;
    if (qAbs(clamped - m_value) > 1500)
        seekLog(QStringLiteral("setValue jump %1 -> %2").arg(m_value).arg(clamped));
    m_value = clamped;
    update();
}

void SeekSlider::setSeekable(bool seekable)
{
    if (m_seekable == seekable)
        return;
    m_seekable = seekable;
    if (!seekable) {
        m_dragging = false;
        m_hovered = false;
    }
    setCursor(seekable ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update();
}

QRectF SeekSlider::trackRect() const
{
    const double side = 8.0;
    return QRectF(side, height() - 10.0, std::max(1.0, width() - side * 2.0), 4.0);
}

int SeekSlider::positionToX(qint64 value) const
{
    const QRectF track = trackRect();
    if (m_maximum <= m_minimum)
        return static_cast<int>(track.left());
    const double ratio =
        static_cast<double>(value - m_minimum) / static_cast<double>(m_maximum - m_minimum);
    return static_cast<int>(track.left() + ratio * track.width());
}

qint64 SeekSlider::xToValue(int x) const
{
    const QRectF track = trackRect();
    if (track.width() <= 0.0 || m_maximum <= m_minimum)
        return m_minimum;
    double ratio = (x - track.left()) / track.width();
    ratio = std::max(0.0, std::min(1.0, ratio));
    return m_minimum + static_cast<qint64>(ratio * (m_maximum - m_minimum));
}

void SeekSlider::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF track = trackRect();
    const bool active = m_seekable && m_maximum > m_minimum && isEnabled();
    const bool thick = m_hovered || m_dragging;

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 255, 255, thick ? 38 : 28));
    painter.drawRoundedRect(track.adjusted(0, thick ? -1 : 0, 0, thick ? 1 : 0),
                            (track.height() + (thick ? 2 : 0)) / 2.0,
                            (track.height() + (thick ? 2 : 0)) / 2.0);

    const int progressX = positionToX(m_dragging ? m_value : m_value);
    if (active && progressX > track.left()) {
        QRectF progress = track;
        progress.setWidth(progressX - track.left());
        QLinearGradient gradient(progress.topLeft(), progress.topRight());
        gradient.setColorAt(0.0, Theme::accent());
        gradient.setColorAt(1.0, Theme::accentSecondary());
        painter.setBrush(gradient);
        painter.drawRoundedRect(progress.adjusted(0, thick ? -1 : 0, 0, thick ? 1 : 0),
                                progress.height() / 2.0, progress.height() / 2.0);
    }

    if (active) {
        const double thumbRadius = m_dragging ? 6.5 : (m_hovered ? 5.5 : 4.0);
        const QPointF center(progressX, track.center().y());
        if (m_hovered || m_dragging) {
            painter.setBrush(Theme::withAlpha(Theme::accent(), 60));
            painter.drawEllipse(center, thumbRadius + 4.0, thumbRadius + 4.0);
        }
        painter.setBrush(QColor(255, 255, 255));
        painter.drawEllipse(center, thumbRadius, thumbRadius);
    }

    if (active && (m_hovered || m_dragging)) {
        const int x = m_dragging ? progressX : m_hoverX;
        const qint64 timeValue = m_dragging ? m_value : xToValue(x);
        const QString text = FFmpegUtils::formatTime(timeValue);
        QFont font = painter.font();
        font.setPixelSize(11);
        painter.setFont(font);
        const QFontMetrics metrics(font);
        const int textWidth = metrics.horizontalAdvance(text);
        const int bubbleWidth = textWidth + 18;
        const int bubbleHeight = 22;
        int bubbleX = x - bubbleWidth / 2;
        bubbleX = std::max(2, std::min(bubbleX, width() - bubbleWidth - 2));
        const QRectF bubble(bubbleX, 0, bubbleWidth, bubbleHeight);

        painter.setPen(QPen(QColor(255, 255, 255, 26), 1));
        painter.setBrush(QColor(0x1B, 0x1E, 0x27, 245));
        painter.drawRoundedRect(bubble, 7, 7);
        painter.setPen(QColor(0xEC, 0xEF, 0xF7));
        painter.drawText(bubble, Qt::AlignCenter, text);
    }
}

void SeekSlider::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || m_maximum <= m_minimum || !m_seekable)
        return;
    m_dragging = true;
    m_value = xToValue(static_cast<int>(event->position().x()));
    seekLog(QStringLiteral("press local=%1,%2 global=%3,%4 value=%5")
                .arg(event->position().x()).arg(event->position().y())
                .arg(event->globalPosition().x()).arg(event->globalPosition().y())
                .arg(m_value));
    emit scrubStarted();
    emit scrubbing(m_value);
    update();
}

void SeekSlider::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_seekable) {
        if (m_hovered) {
            m_hovered = false;
            update();
        }
        return;
    }
    m_hoverX = static_cast<int>(event->position().x());
    m_hovered = true;
    if (m_dragging) {
        m_value = xToValue(m_hoverX);
        seekLog(QStringLiteral("move local=%1,%2 dragging=1 value=%3 trackWidth=%4")
                    .arg(m_hoverX).arg(event->position().y()).arg(m_value)
                    .arg(trackRect().width()));
        emit scrubbing(m_value);
    }
    update();
}

void SeekSlider::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || !m_dragging || !m_seekable)
        return;
    m_dragging = false;
    m_value = xToValue(static_cast<int>(event->position().x()));
    seekLog(QStringLiteral("release local=%1,%2 global=%3,%4 value=%5")
                .arg(event->position().x()).arg(event->position().y())
                .arg(event->globalPosition().x()).arg(event->globalPosition().y())
                .arg(m_value));
    emit scrubEnded();
    emit seekRequested(m_value);
    update();
}

void SeekSlider::leaveEvent(QEvent* event)
{
    m_hovered = false;
    if (!m_dragging)
        update();
    QWidget::leaveEvent(event);
}
