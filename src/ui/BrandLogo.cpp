#include "ui/BrandLogo.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPointF>
#include <QRadialGradient>
#include <QTransform>

namespace {

QPainterPath hexagonPath()
{
    QPainterPath path;
    path.moveTo(50, 16);
    path.lineTo(79, 33);
    path.lineTo(79, 67);
    path.lineTo(50, 84);
    path.lineTo(21, 67);
    path.lineTo(21, 33);
    path.closeSubpath();
    return path;
}

} // namespace

namespace BrandLogo {

void paint(QPainter& painter, const QRectF& rect, bool withBackground, qreal glow)
{
    if (!rect.isValid())
        return;

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.translate(rect.topLeft());
    painter.scale(rect.width() / 100.0, rect.height() / 100.0);

    if (withBackground) {
        QLinearGradient background(0, 0, 100, 100);
        background.setColorAt(0.0, QColor(0x1B, 0x1E, 0x2C));
        background.setColorAt(0.55, QColor(0x10, 0x12, 0x1A));
        background.setColorAt(1.0, QColor(0x07, 0x08, 0x0D));
        painter.setPen(Qt::NoPen);
        painter.setBrush(background);
        painter.drawRoundedRect(QRectF(1.5, 1.5, 97, 97), 24, 24);

        QLinearGradient border(0, 0, 100, 100);
        border.setColorAt(0.0, QColor(255, 255, 255, 60));
        border.setColorAt(0.45, QColor(255, 255, 255, 16));
        border.setColorAt(1.0, QColor(124, 92, 255, 90));
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QBrush(border), 1.6));
        painter.drawRoundedRect(QRectF(1.5, 1.5, 97, 97), 24, 24);
    }

    if (glow > 0.0) {
        QRadialGradient halo(50, 50, 52);
        halo.setColorAt(0.0, QColor(124, 92, 255, static_cast<int>(110 * glow)));
        halo.setColorAt(0.55, QColor(53, 207, 255, static_cast<int>(40 * glow)));
        halo.setColorAt(1.0, QColor(53, 207, 255, 0));
        painter.setPen(Qt::NoPen);
        painter.setBrush(halo);
        painter.drawEllipse(QRectF(-4, -4, 108, 108));
    }

    const QPainterPath hex = hexagonPath();

    QLinearGradient ring(21, 16, 79, 84);
    ring.setColorAt(0.0, QColor(0x8B, 0x6E, 0xFF));
    ring.setColorAt(0.5, QColor(0x7C, 0x5C, 0xFF));
    ring.setColorAt(1.0, QColor(0x35, 0xCF, 0xFF));

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(10, 12, 19, 210));
    painter.drawPath(hex);

    QPen ringPen(QBrush(ring), 4.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(ringPen);
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(hex);

    QPainterPath inner = hexagonPath();
    QTransform shrink;
    shrink.translate(50, 50);
    shrink.scale(0.72, 0.72);
    shrink.translate(-50, -50);
    inner = shrink.map(inner);
    painter.setPen(QPen(QColor(255, 255, 255, 26), 1.2));
    painter.drawPath(inner);

    QLinearGradient core(39, 35, 67, 65);
    core.setColorAt(0.0, QColor(0xA9, 0x92, 0xFF));
    core.setColorAt(0.55, QColor(0x7C, 0x5C, 0xFF));
    core.setColorAt(1.0, QColor(0x35, 0xCF, 0xFF));

    QPainterPath play;
    play.moveTo(41.5, 34.5);
    play.lineTo(67.5, 50.0);
    play.lineTo(41.5, 65.5);
    play.closeSubpath();

    painter.setPen(QPen(QBrush(core), 3.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(QBrush(core));
    painter.drawPath(play);

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0x35, 0xCF, 0xFF));
    painter.drawEllipse(QPointF(76.5, 23.5), 2.8, 2.8);

    painter.restore();
}

QPixmap pixmap(int size, bool withBackground)
{
    const int pixelSize = qMax(1, size);
    QPixmap pm(pixelSize, pixelSize);
    pm.fill(Qt::transparent);
    QPainter painter(&pm);
    paint(painter, QRectF(0, 0, pixelSize, pixelSize), withBackground, 0.0);
    return pm;
}

QIcon icon()
{
    QIcon result;
    for (int size : {16, 24, 32, 48, 64, 128, 256})
        result.addPixmap(pixmap(size));
    return result;
}

} // namespace BrandLogo
