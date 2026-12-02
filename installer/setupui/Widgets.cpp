#include "Widgets.h"

#include <QEnterEvent>
#include <QFontMetrics>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QTimer>

namespace {

QFont uiFont(int pixelSize, QFont::Weight weight = QFont::Normal)
{
    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setPixelSize(pixelSize);
    font.setWeight(weight);
    return font;
}

QColor withAlpha(QColor color, int alpha)
{
    color.setAlpha(alpha);
    return color;
}

} // namespace

// ---------------------------------------------------------------------------
// FlatButton
// ---------------------------------------------------------------------------

FlatButton::FlatButton(const QString& text, Role role, QWidget* parent)
    : QAbstractButton(parent)
    , m_role(role)
{
    setText(text);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_Hover, true);

    m_animation = new QPropertyAnimation(this, "hover", this);
    m_animation->setDuration(140);
    m_animation->setEasingCurve(QEasingCurve::OutCubic);

    connect(this, &QAbstractButton::pressed, this, qOverload<>(&QWidget::update));
    connect(this, &QAbstractButton::released, this, qOverload<>(&QWidget::update));
}

QSize FlatButton::sizeHint() const
{
    QFontMetrics metrics(uiFont(m_compact ? 12 : 13, QFont::DemiBold));
    if (m_compact)
        return QSize(qMax(52, metrics.horizontalAdvance(text()) + 28), 30);
    return QSize(qMax(108, metrics.horizontalAdvance(text()) + 52), 40);
}

void FlatButton::setCompact(bool compact)
{
    m_compact = compact;
    setFixedHeight(compact ? 30 : 40);
    updateGeometry();
    update();
}

void FlatButton::setHover(qreal value)
{
    m_hover = value;
    update();
}

void FlatButton::enterEvent(QEnterEvent* event)
{
    Q_UNUSED(event);
    m_animation->stop();
    m_animation->setEndValue(1.0);
    m_animation->start();
}

void FlatButton::leaveEvent(QEvent* event)
{
    Q_UNUSED(event);
    m_animation->stop();
    m_animation->setEndValue(0.0);
    m_animation->start();
}

void FlatButton::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setOpacity(isEnabled() ? 1.0 : 0.45);

    const QRectF bounds = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
    const qreal radius = m_compact ? 8.0 : 10.0;
    const bool down = isDown();
    const qreal hover = m_hover;

    if (m_role == Role::Primary) {
        if (hover > 0.01) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(124, 92, 255, static_cast<int>(70 * hover)));
            painter.drawRoundedRect(bounds.adjusted(-2.0, -2.0, 2.0, 2.0), radius + 2,
                                    radius + 2);
        }

        QLinearGradient gradient(bounds.topLeft(), bounds.bottomRight());
        gradient.setColorAt(0.0, QColor(0x9B, 0x7B, 0xFF));
        gradient.setColorAt(0.55, QColor(0x7C, 0x5C, 0xFF));
        gradient.setColorAt(1.0, QColor(0x35, 0xCF, 0xFF));
        painter.setPen(Qt::NoPen);
        painter.setBrush(gradient);
        painter.drawRoundedRect(bounds, radius, radius);

        if (hover > 0.01) {
            painter.setBrush(QColor(255, 255, 255, static_cast<int>(22 * hover)));
            painter.drawRoundedRect(bounds, radius, radius);
        }
        if (down) {
            painter.setBrush(QColor(0, 0, 0, 30));
            painter.drawRoundedRect(bounds, radius, radius);
        }

        painter.setPen(QPen(QColor(255, 255, 255, 70), 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(bounds, radius, radius);

        painter.setPen(QColor(255, 255, 255));
    } else {
        const int alpha = static_cast<int>(12 + 18 * hover + (down ? 8 : 0));
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(255, 255, 255, alpha));
        painter.drawRoundedRect(bounds, radius, radius);

        painter.setPen(QPen(QColor(255, 255, 255, static_cast<int>(26 + 30 * hover)), 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(bounds, radius, radius);

        painter.setPen(QColor(0xDD, 0xE1, 0xEC));
    }

    painter.setFont(uiFont(m_compact ? 12 : 13, QFont::DemiBold));
    painter.drawText(bounds, Qt::AlignCenter, text());
}

// ---------------------------------------------------------------------------
// CheckRow
// ---------------------------------------------------------------------------

CheckRow::CheckRow(const QString& text, QWidget* parent)
    : QAbstractButton(parent)
{
    setText(text);
    setCheckable(true);
    setChecked(true);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_Hover, true);

    m_animation = new QPropertyAnimation(this, "hover", this);
    m_animation->setDuration(120);
    m_animation->setEasingCurve(QEasingCurve::OutCubic);

    connect(this, &QAbstractButton::toggled, this, qOverload<>(&QWidget::update));
}

QSize CheckRow::sizeHint() const
{
    QFontMetrics metrics(uiFont(13));
    return QSize(26 + metrics.horizontalAdvance(text()) + 8, 30);
}

void CheckRow::setHover(qreal value)
{
    m_hover = value;
    update();
}

void CheckRow::enterEvent(QEnterEvent* event)
{
    Q_UNUSED(event);
    m_animation->stop();
    m_animation->setEndValue(1.0);
    m_animation->start();
}

void CheckRow::leaveEvent(QEvent* event)
{
    Q_UNUSED(event);
    m_animation->stop();
    m_animation->setEndValue(0.0);
    m_animation->start();
}

void CheckRow::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF box(1.0, (height() - 20.0) / 2.0, 20.0, 20.0);
    const qreal radius = 6.0;

    if (isChecked()) {
        QLinearGradient gradient(box.topLeft(), box.bottomRight());
        gradient.setColorAt(0.0, QColor(0x9B, 0x7B, 0xFF));
        gradient.setColorAt(1.0, QColor(0x35, 0xCF, 0xFF));
        painter.setPen(Qt::NoPen);
        painter.setBrush(gradient);
        painter.drawRoundedRect(box, radius, radius);

        QPainterPath check;
        check.moveTo(box.left() + 5.0, box.top() + 10.5);
        check.lineTo(box.left() + 8.8, box.top() + 14.0);
        check.lineTo(box.left() + 15.2, box.top() + 6.4);
        painter.setPen(QPen(QColor(255, 255, 255), 2.0, Qt::SolidLine, Qt::RoundCap,
                            Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(check);
    } else {
        painter.setPen(QPen(QColor(255, 255, 255, static_cast<int>(56 + 60 * m_hover)), 1.2));
        painter.setBrush(QColor(255, 255, 255, 10));
        painter.drawRoundedRect(box, radius, radius);
    }

    painter.setPen(QColor(0xD3, 0xD9, 0xE8));
    painter.setFont(uiFont(13));
    painter.drawText(QRectF(32.0, 0.0, width() - 32.0, height()),
                     Qt::AlignLeft | Qt::AlignVCenter, text());
}

// ---------------------------------------------------------------------------
// ProgressStrip
// ---------------------------------------------------------------------------

ProgressStrip::ProgressStrip(QWidget* parent)
    : QWidget(parent)
{
    setFixedHeight(10);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    m_timer = new QTimer(this);
    m_timer->setInterval(16);
    connect(m_timer, &QTimer::timeout, this, &ProgressStrip::tick);
    m_timer->start();
}

QSize ProgressStrip::sizeHint() const
{
    return QSize(320, 10);
}

void ProgressStrip::setValue(int value)
{
    m_value = qBound(0, value, 100);
    update();
}

void ProgressStrip::setIndeterminate(bool indeterminate)
{
    m_indeterminate = indeterminate;
    update();
}

void ProgressStrip::tick()
{
    if (!m_indeterminate)
        return;
    m_phase += 0.018;
    if (m_phase > 1.0)
        m_phase -= 1.0;
    update();
}

void ProgressStrip::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF track = QRectF(rect()).adjusted(0.0, 1.0, 0.0, -1.0);
    const qreal radius = track.height() / 2.0;

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0x1C, 0x20, 0x30));
    painter.drawRoundedRect(track, radius, radius);

    QRectF chunk;
    if (m_indeterminate) {
        const qreal chunkWidth = track.width() * 0.34;
        const qreal travel = track.width() + chunkWidth;
        const qreal x = track.left() - chunkWidth + travel * m_phase;
        chunk = QRectF(x, track.top(), chunkWidth, track.height());
    } else {
        const qreal width = track.width() * m_value / 100.0;
        chunk = QRectF(track.left(), track.top(), qMax<qreal>(width, m_value > 0 ? 8.0 : 0.0),
                       track.height());
    }

    painter.save();
    QPainterPath clip;
    clip.addRoundedRect(track, radius, radius);
    painter.setClipPath(clip);

    QLinearGradient gradient(track.topLeft(), track.topRight());
    gradient.setColorAt(0.0, QColor(0x9B, 0x7B, 0xFF));
    gradient.setColorAt(0.55, QColor(0x7C, 0x5C, 0xFF));
    gradient.setColorAt(1.0, QColor(0x35, 0xCF, 0xFF));
    painter.setBrush(gradient);
    painter.drawRoundedRect(chunk, radius, radius);

    if (m_indeterminate) {
        // 流光：右侧更亮的窄条
        QRectF glow(chunk.right() - chunk.width() * 0.35, chunk.top(),
                    chunk.width() * 0.35, chunk.height());
        painter.setBrush(QColor(255, 255, 255, 50));
        painter.drawRoundedRect(glow, radius, radius);
    }
    painter.restore();
}
