#include "ui/IconButton.h"

#include "ui/Theme.h"

#include <QEnterEvent>
#include <QFont>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QVariantAnimation>

#include <algorithm>
#include <cmath>

IconButton::IconButton(Icon icon, QWidget* parent)
    : QAbstractButton(parent)
    , m_icon(icon)
{
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_Hover, true);
    setIconSize(20);

    m_hoverAnim = new QVariantAnimation(this);
    m_hoverAnim->setDuration(140);
    m_hoverAnim->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_hoverAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        m_hoverProgress = value.toReal();
        update();
    });
}

void IconButton::setIconType(Icon icon)
{
    if (m_icon == icon)
        return;
    m_icon = icon;
    update();
}

void IconButton::setIconSize(int size)
{
    m_iconSize = std::max(10, size);
    updateGeometry();
    update();
}

void IconButton::setAccent(bool accent)
{
    if (m_accent == accent)
        return;
    m_accent = accent;
    updateGeometry();
    update();
}

void IconButton::setFlatBackground(bool flat)
{
    m_flatBackground = flat;
    update();
}

QSize IconButton::sizeHint() const
{
    const int side = m_accent ? std::max(42, m_iconSize + 20) : std::max(30, m_iconSize + 14);
    return QSize(side, side);
}

void IconButton::enterEvent(QEnterEvent* event)
{
    QAbstractButton::enterEvent(event);
    m_hoverAnim->stop();
    m_hoverAnim->setStartValue(m_hoverProgress);
    m_hoverAnim->setEndValue(1.0);
    m_hoverAnim->start();
    update();
}

void IconButton::leaveEvent(QEvent* event)
{
    QAbstractButton::leaveEvent(event);
    m_hoverAnim->stop();
    m_hoverAnim->setStartValue(m_hoverProgress);
    m_hoverAnim->setEndValue(0.0);
    m_hoverAnim->start();
    update();
}

void IconButton::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF bounds = rect().adjusted(1, 1, -1, -1);
    const bool pressed = isDown();
    const bool checked = isChecked();
    const bool enabled = isEnabled();

    QColor iconColor = enabled ? QColor(0xC9, 0xCE, 0xDB) : QColor(0x5A, 0x60, 0x70);

    if (m_accent) {
        // 播放/暂停主按钮：默认无底板，仅白色图标；悬停时淡入轻微圆形高光。
        const QRectF circle = bounds.adjusted(1.5, 1.5, -1.5, -1.5);
        const qreal strength = pressed ? 1.0 : m_hoverProgress;
        if (enabled && strength > 0.01) {
            QRadialGradient glow(circle.center(), circle.width() / 2.0);
            const int alpha = int((pressed ? 30 : 18) * strength);
            glow.setColorAt(0.0, QColor(255, 255, 255, alpha));
            glow.setColorAt(1.0, QColor(255, 255, 255, 0));
            painter.setPen(Qt::NoPen);
            painter.setBrush(glow);
            painter.drawEllipse(circle);
        }

        iconColor = enabled ? Qt::white : QColor(0x6E, 0x73, 0x80);
    } else if (!m_flatBackground && (m_hoverProgress > 0.01 || checked)) {
        // 悬停 / 按压：竖直半透明渐变（上浅下略深），并随悬停进度淡入淡出。
        const qreal strength = pressed ? 1.0 : m_hoverProgress;
        const int topAlpha = int((checked ? 34 : 12) * strength);
        const int bottomAlpha = int((checked ? 62 : 30) * strength);
        QLinearGradient gradient(bounds.topLeft(), bounds.bottomLeft());
        if (checked) {
            const QColor accent = Theme::accent();
            gradient.setColorAt(0.0, Theme::withAlpha(accent, topAlpha));
            gradient.setColorAt(1.0, Theme::withAlpha(accent, bottomAlpha));
        } else {
            gradient.setColorAt(0.0, QColor(255, 255, 255, topAlpha));
            gradient.setColorAt(1.0, QColor(255, 255, 255, bottomAlpha));
        }
        painter.setPen(checked ? QPen(Theme::withAlpha(Theme::accent(), int(120 * strength)), 1.0)
                              : Qt::NoPen);
        painter.setBrush(gradient);
        painter.drawRoundedRect(bounds, 9, 9);
        if (enabled)
            iconColor = Qt::white;
    }

    if (m_flatBackground && enabled) {
        // 透明底板：仅用图标颜色反馈悬停/按压，不绘制任何底块。
        const qreal strength = pressed ? 1.0 : qBound<qreal>(0.0, m_hoverProgress, 0.7);
        iconColor = QColor(
            int(0xC9 + (255 - 0xC9) * strength),
            int(0xCE + (255 - 0xCE) * strength),
            int(0xDB + (255 - 0xDB) * strength));
    }

    const double side =
        std::min(bounds.width(), bounds.height()) * (m_accent ? 0.84 : 0.78);
    const QRectF iconArea(bounds.center().x() - side / 2.0,
                          bounds.center().y() - side / 2.0, side, side);
    drawIcon(painter, iconArea, iconColor);
}

void IconButton::drawIcon(QPainter& painter, const QRectF& area, const QColor& color) const
{
    painter.save();
    painter.translate(area.center());
    const double scale = area.width() / 24.0;
    painter.scale(scale, scale);

    QPen pen(color, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    const auto line = [&](double x1, double y1, double x2, double y2) {
        painter.drawLine(QPointF(x1, y1), QPointF(x2, y2));
    };

    switch (m_icon) {
    case Icon::Play: {
        QPainterPath path;
        path.moveTo(-4.5, -7.5);
        path.lineTo(8.0, 0.0);
        path.lineTo(-4.5, 7.5);
        path.closeSubpath();
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawPath(path);
        break;
    }
    case Icon::Pause: {
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawRoundedRect(QRectF(-7.0, -7.0, 4.5, 14.0), 1.6, 1.6);
        painter.drawRoundedRect(QRectF(2.5, -7.0, 4.5, 14.0), 1.6, 1.6);
        break;
    }
    case Icon::Stop: {
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawRoundedRect(QRectF(-6, -6, 12, 12), 2.5, 2.5);
        break;
    }
    case Icon::Previous: {
        line(-8.5, -7.0, -8.5, 7.0);
        QPainterPath path;
        path.moveTo(7.0, -7.5);
        path.lineTo(-6.0, 0.0);
        path.lineTo(7.0, 7.5);
        path.closeSubpath();
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawPath(path);
        break;
    }
    case Icon::Next: {
        line(8.5, -7.0, 8.5, 7.0);
        QPainterPath path;
        path.moveTo(-7.0, -7.5);
        path.lineTo(6.0, 0.0);
        path.lineTo(-7.0, 7.5);
        path.closeSubpath();
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawPath(path);
        break;
    }
    case Icon::VolumeHigh:
    case Icon::VolumeMedium:
    case Icon::VolumeLow:
    case Icon::Muted: {
        QPainterPath speaker;
        speaker.moveTo(-9.0, -3.2);
        speaker.lineTo(-5.0, -3.2);
        speaker.lineTo(-1.5, -7.0);
        speaker.lineTo(1.0, -7.0);
        speaker.lineTo(1.0, 7.0);
        speaker.lineTo(-1.5, 7.0);
        speaker.lineTo(-5.0, 3.2);
        speaker.lineTo(-9.0, 3.2);
        speaker.closeSubpath();
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawPath(speaker);

        painter.setBrush(Qt::NoBrush);
        painter.setPen(pen);
        if (m_icon == Icon::VolumeHigh) {
            painter.drawArc(QRectF(-1.5, -8.0, 12.0, 16.0), -55 * 16, 110 * 16);
            painter.drawArc(QRectF(-1.5, -5.0, 18.0, 10.0), -45 * 16, 90 * 16);
        } else if (m_icon == Icon::VolumeMedium) {
            painter.drawArc(QRectF(-1.5, -6.0, 13.0, 12.0), -50 * 16, 100 * 16);
        } else if (m_icon == Icon::VolumeLow) {
            painter.drawArc(QRectF(-1.5, -4.0, 10.0, 8.0), -50 * 16, 100 * 16);
        } else {
            line(4.0, -5.0, 9.5, 5.0);
            line(9.5, -5.0, 4.0, 5.0);
        }
        break;
    }
    case Icon::Fullscreen: {
        const double len = 5.0;
        line(-9.0, -9.0, -9.0 + len, -9.0);
        line(-9.0, -9.0, -9.0, -9.0 + len);
        line(9.0, -9.0, 9.0 - len, -9.0);
        line(9.0, -9.0, 9.0, -9.0 + len);
        line(-9.0, 9.0, -9.0 + len, 9.0);
        line(-9.0, 9.0, -9.0, 9.0 - len);
        line(9.0, 9.0, 9.0 - len, 9.0);
        line(9.0, 9.0, 9.0, 9.0 - len);
        break;
    }
    case Icon::ExitFullscreen: {
        const double len = 5.0;
        line(-9.0, -4.0, -4.0, -4.0);
        line(-4.0, -4.0, -4.0, -9.0);
        line(9.0, -4.0, 4.0, -4.0);
        line(4.0, -4.0, 4.0, -9.0);
        line(-9.0, 4.0, -4.0, 4.0);
        line(-4.0, 4.0, -4.0, 9.0);
        line(9.0, 4.0, 4.0, 4.0);
        line(4.0, 4.0, 4.0, 9.0);
        break;
    }
    case Icon::Playlist: {
        line(-9.0, -6.5, 2.0, -6.5);
        line(-9.0, 0.0, 2.0, 0.0);
        line(-9.0, 6.5, 0.0, 6.5);
        QPainterPath path;
        path.moveTo(2.0, 2.2);
        path.lineTo(9.0, 5.8);
        path.lineTo(2.0, 9.4);
        path.closeSubpath();
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawPath(path);
        break;
    }
    case Icon::Settings: {
        // 齿轮：8 齿圆角外轮廓 + 内圈，与其它图标共用同一套描边参数。
        constexpr int teeth = 8;
        constexpr double pi = 3.14159265358979323846;
        constexpr double outerRadius = 9.3;
        constexpr double rootRadius = 6.9;
        constexpr double toothHalfAngle = 12.0;
        constexpr double rootHalfAngle = 6.0;
        const double stepAngle = 360.0 / teeth;
        const QRectF outerRect(-outerRadius, -outerRadius, outerRadius * 2.0,
                               outerRadius * 2.0);
        const QRectF rootRect(-rootRadius, -rootRadius, rootRadius * 2.0, rootRadius * 2.0);

        QPainterPath gear;
        for (int i = 0; i < teeth; ++i) {
            const double centerAngle = -90.0 + i * stepAngle;
            const double rootStartAngle = centerAngle - stepAngle / 2.0 - rootHalfAngle;
            if (i == 0) {
                const double startRad = rootStartAngle * pi / 180.0;
                gear.moveTo(rootRadius * std::cos(startRad), -rootRadius * std::sin(startRad));
            }
            gear.arcTo(rootRect, rootStartAngle, rootHalfAngle * 2.0);
            gear.arcTo(outerRect, centerAngle - toothHalfAngle, toothHalfAngle * 2.0);
        }
        gear.closeSubpath();
        painter.drawPath(gear);
        painter.drawEllipse(QPointF(0, 0), 3.4, 3.4);
        break;
    }
    case Icon::Screenshot: {
        painter.drawRoundedRect(QRectF(-9, -5.5, 18, 13), 2.5, 2.5);
        painter.drawEllipse(QPointF(0, 1), 3.6, 3.6);
        painter.drawLine(QPointF(-3.0, -7.8), QPointF(3.0, -7.8));
        break;
    }
    case Icon::Download: {
        // 向下箭头落入托盘：表示“保存到本地”。
        line(0.0, -8.5, 0.0, 3.5);
        QPainterPath arrow;
        arrow.moveTo(-3.6, 0.0);
        arrow.lineTo(0.0, 3.8);
        arrow.lineTo(3.6, 0.0);
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(arrow);
        line(-8.0, 6.0, -8.0, 8.5);
        line(-8.0, 8.5, 8.0, 8.5);
        line(8.0, 8.5, 8.0, 6.0);
        break;
    }
    case Icon::Wallpaper: {
        painter.drawRoundedRect(QRectF(-9.5, -8.0, 19, 13), 2.4, 2.4);
        line(-3.0, 8.0, 3.0, 8.0);
        line(0.0, 5.0, 0.0, 8.0);
        QPainterPath play;
        play.moveTo(-2.4, -4.6);
        play.lineTo(4.0, -1.5);
        play.lineTo(-2.4, 1.6);
        play.closeSubpath();
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawPath(play);
        break;
    }
    case Icon::Subtitle: {
        painter.drawRoundedRect(QRectF(-9.5, -6.5, 19, 13), 2.5, 2.5);
        line(-6.0, 0.0, 1.5, 0.0);
        line(-6.0, 4.0, 6.0, 4.0);
        break;
    }
    case Icon::Audio: {
        QPainterPath path;
        path.moveTo(6.5, -8.0);
        path.lineTo(0.5, -6.2);
        path.lineTo(0.5, 3.5);
        path.cubicTo(0.5, 6.5, -5.5, 8.5, -6.5, 4.0);
        path.cubicTo(-7.5, -0.5, -1.0, -2.0, 0.5, -1.0);
        painter.drawPath(path);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawEllipse(QPointF(-3.2, 5.2), 3.0, 2.2);
        break;
    }
    case Icon::Folder: {
        QPainterPath path;
        path.moveTo(-9.5, -6.5);
        path.lineTo(-3.5, -6.5);
        path.lineTo(-1.8, -4.2);
        path.lineTo(9.0, -4.2);
        path.lineTo(9.0, 6.8);
        path.lineTo(-9.5, 6.8);
        path.closeSubpath();
        painter.drawPath(path);
        break;
    }
    case Icon::Trash: {
        line(-9.0, -6.0, 9.0, -6.0);
        line(-3.5, -8.5, 3.5, -8.5);
        line(-6.5, -6.0, -5.5, 8.0);
        line(6.5, -6.0, 5.5, 8.0);
        line(-5.5, 8.0, 5.5, 8.0);
        break;
    }
    case Icon::Close: {
        line(-6.5, -6.5, 6.5, 6.5);
        line(6.5, -6.5, -6.5, 6.5);
        break;
    }
    case Icon::Minimize: {
        line(-7.0, 0.0, 7.0, 0.0);
        break;
    }
    case Icon::Maximize: {
        painter.drawRoundedRect(QRectF(-6.5, -6.5, 13, 13), 1.8, 1.8);
        break;
    }
    case Icon::Restore: {
        painter.drawRoundedRect(QRectF(-7.0, -7.0, 10.5, 10.5), 1.8, 1.8);
        painter.drawRoundedRect(QRectF(-3.5, -3.5, 10.5, 10.5), 1.8, 1.8);
        break;
    }
    case Icon::Mini: {
        // 大窗口 + 右下角小窗口，表示收起成紧凑小窗。
        painter.drawRoundedRect(QRectF(-9.0, -8.0, 18.0, 16.0), 2.4, 2.4);
        painter.drawRoundedRect(QRectF(0.5, -0.5, 6.5, 6.0), 1.4, 1.4);
        break;
    }
    case Icon::LoopAll: {
        painter.drawRoundedRect(QRectF(-8.5, -5.0, 17, 10), 4.0, 4.0);
        QPainterPath arrow;
        arrow.moveTo(5.5, -8.5);
        arrow.lineTo(9.0, -5.0);
        arrow.lineTo(5.5, -1.5);
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(arrow);
        break;
    }
    case Icon::LoopOne: {
        painter.drawRoundedRect(QRectF(-8.5, -5.0, 17, 10), 4.0, 4.0);
        QFont font = painter.font();
        font.setPixelSize(9);
        font.setBold(true);
        painter.setFont(font);
        painter.drawText(QRectF(-4.5, -4.5, 9, 9), Qt::AlignCenter, QStringLiteral("1"));
        break;
    }
    case Icon::ChevronLeft: {
        QPainterPath path;
        path.moveTo(3.0, -7.0);
        path.lineTo(-4.0, 0.0);
        path.lineTo(3.0, 7.0);
        painter.drawPath(path);
        break;
    }
    case Icon::ChevronRight: {
        QPainterPath path;
        path.moveTo(-3.0, -7.0);
        path.lineTo(4.0, 0.0);
        path.lineTo(-3.0, 7.0);
        painter.drawPath(path);
        break;
    }
    case Icon::More: {
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawEllipse(QPointF(-6.0, 0), 1.6, 1.6);
        painter.drawEllipse(QPointF(0.0, 0), 1.6, 1.6);
        painter.drawEllipse(QPointF(6.0, 0), 1.6, 1.6);
        break;
    }
    case Icon::FilePlus: {
        QPainterPath page;
        page.moveTo(-7.5, -9.0);
        page.lineTo(2.0, -9.0);
        page.lineTo(7.5, -3.5);
        page.lineTo(7.5, 9.0);
        page.lineTo(-7.5, 9.0);
        page.closeSubpath();
        painter.drawPath(page);
        line(2.0, -9.0, 2.0, -3.5);
        line(2.0, -3.5, 7.5, -3.5);
        line(-3.0, 3.5, 3.0, 3.5);
        line(0.0, 0.5, 0.0, 6.5);
        break;
    }
    case Icon::Sort: {
        line(-9.0, -6.0, 4.0, -6.0);
        line(-9.0, 0.0, 0.0, 0.0);
        line(-9.0, 6.0, -4.0, 6.0);
        QPainterPath arrow;
        arrow.moveTo(6.0, -7.0);
        arrow.lineTo(10.0, -2.0);
        arrow.lineTo(6.0, -2.0);
        arrow.closeSubpath();
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawPath(arrow);
        break;
    }
    case Icon::ZoomIn:
    case Icon::ZoomOut: {
        // 放大镜 + 加号 / 减号。
        painter.drawEllipse(QPointF(-1.5, -1.5), 6.0, 6.0);
        line(3.0, 3.0, 8.5, 8.5);
        line(-4.5, -1.5, 1.5, -1.5);
        if (m_icon == Icon::ZoomIn)
            line(-1.5, -4.5, -1.5, 1.5);
        break;
    }
    case Icon::Fit: {
        // 四角括号表示视口，中间小画面表示整图适应窗口。
        line(-8.0, -4.0, -8.0, -8.0);
        line(-8.0, -8.0, -4.0, -8.0);
        line(8.0, -4.0, 8.0, -8.0);
        line(8.0, -8.0, 4.0, -8.0);
        line(-8.0, 4.0, -8.0, 8.0);
        line(-8.0, 8.0, -4.0, 8.0);
        line(8.0, 4.0, 8.0, 8.0);
        line(8.0, 8.0, 4.0, 8.0);
        painter.setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawRoundedRect(QRectF(-4.5, -3.5, 9.0, 7.0), 1.2, 1.2);
        break;
    }
    case Icon::ActualSize: {
        // 外框 + 居中实心像素块：原始 1:1。
        painter.drawRoundedRect(QRectF(-8.0, -8.0, 16.0, 16.0), 2.4, 2.4);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawRoundedRect(QRectF(-3.0, -3.0, 6.0, 6.0), 1.2, 1.2);
        break;
    }
    case Icon::Rotate: {
        // 顺时针接近一圈的圆弧 + 箭头。
        painter.drawArc(QRectF(-7.5, -7.5, 15.0, 15.0), 70 * 16, 285 * 16);
        line(7.6, -4.4, 7.6, 0.6);
        line(7.6, -4.4, 2.6, -4.4);
        break;
    }
    case Icon::Slideshow: {
        // 相框 + 播放三角。
        painter.drawRoundedRect(QRectF(-8.5, -6.5, 17.0, 13.0), 2.2, 2.2);
        QPainterPath tri;
        tri.moveTo(-2.2, -3.2);
        tri.lineTo(3.4, 0.0);
        tri.lineTo(-2.2, 3.2);
        tri.closeSubpath();
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawPath(tri);
        break;
    }
    }

    painter.restore();
}
