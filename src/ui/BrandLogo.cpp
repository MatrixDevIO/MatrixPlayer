#include "ui/BrandLogo.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPointF>
#include <QRadialGradient>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

// 标记画在 100x100 的坐标系里：一块「矩阵」底纹（等距圆角方格）托着渐变播放三角。
// 方格在高分辨率下清晰可见，缩到 16px 会淡成一层微光，只剩播放键 —— 小图标也不会花。
constexpr int kGrid = 6;
constexpr qreal kGridMargin = 12.0;
constexpr qreal kPlayTipX = 79.0;
constexpr qreal kPlayLeftX = 34.0;
constexpr qreal kPlayTopY = 26.0;
constexpr qreal kPlayBottomY = 74.0;

QPainterPath playPath()
{
    QPainterPath path;
    path.moveTo(kPlayLeftX, kPlayTopY);
    path.lineTo(kPlayTipX, (kPlayTopY + kPlayBottomY) / 2.0);
    path.lineTo(kPlayLeftX, kPlayBottomY);
    path.closeSubpath();
    return path;
}

QLinearGradient accentGradient()
{
    QLinearGradient gradient(kPlayLeftX, kPlayTopY, kPlayTipX, kPlayBottomY);
    gradient.setColorAt(0.0, QColor(0xB4, 0x9E, 0xFF));
    gradient.setColorAt(0.55, QColor(0x7C, 0x5C, 0xFF));
    gradient.setColorAt(1.0, QColor(0x35, 0xCF, 0xFF));
    return gradient;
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
        // 深紫 → 近黑的底片，在纯黑界面上也能浮起来（空状态 / 启动页都用它）。
        QLinearGradient background(0, 0, 100, 100);
        background.setColorAt(0.0, QColor(0x2A, 0x23, 0x4A));
        background.setColorAt(0.55, QColor(0x12, 0x13, 0x22));
        background.setColorAt(1.0, QColor(0x08, 0x09, 0x12));
        painter.setPen(Qt::NoPen);
        painter.setBrush(background);
        painter.drawRoundedRect(QRectF(1.5, 1.5, 97, 97), 24, 24);

        QLinearGradient border(0, 0, 100, 100);
        border.setColorAt(0.0, QColor(255, 255, 255, 70));
        border.setColorAt(0.45, QColor(255, 255, 255, 18));
        border.setColorAt(1.0, QColor(124, 92, 255, 120));
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QBrush(border), 1.6));
        painter.drawRoundedRect(QRectF(1.5, 1.5, 97, 97), 24, 24);
    }

    if (glow > 0.0) {
        QRadialGradient halo(50, 50, 52);
        halo.setColorAt(0.0, QColor(124, 92, 255, static_cast<int>(120 * glow)));
        halo.setColorAt(0.55, QColor(53, 207, 255, static_cast<int>(44 * glow)));
        halo.setColorAt(1.0, QColor(53, 207, 255, 0));
        painter.setPen(Qt::NoPen);
        painter.setBrush(halo);
        painter.drawEllipse(QRectF(-6, -6, 112, 112));
    }

    // 底纹：等距的圆角方格，像一块“矩阵”面板；缩到小尺寸会淡成一层微光。
    painter.setPen(Qt::NoPen);
    const qreal step = (100.0 - 2.0 * kGridMargin) / (kGrid - 1);
    const qreal cellSide = 12.6;
    for (int row = 0; row < kGrid; ++row) {
        for (int col = 0; col < kGrid; ++col) {
            const qreal dx = col - (kGrid - 1) / 2.0;
            const qreal dy = row - (kGrid - 1) / 2.0;
            const qreal distance = std::sqrt(dx * dx + dy * dy);
            const int alpha = static_cast<int>(std::max(6.0, 46.0 - distance * 10.0));
            painter.setBrush(QColor(158, 148, 214, alpha));
            painter.drawRoundedRect(QRectF(kGridMargin + col * step - cellSide / 2.0,
                                           kGridMargin + row * step - cellSide / 2.0,
                                           cellSide, cellSide),
                                    3.2, 3.2);
        }
    }

    const QPainterPath play = playPath();

    // 极淡的外发光：让播放键从矩阵底纹里浮起来。
    painter.setBrush(Qt::NoBrush);
    for (const auto& layer : {std::pair<qreal, int>{9.0, 20}, {16.0, 12}, {24.0, 6}}) {
        QColor haloColor = QColor(124, 92, 255);
        haloColor.setAlpha(layer.second);
        painter.setPen(QPen(haloColor, layer.first, Qt::SolidLine, Qt::RoundCap,
                            Qt::RoundJoin));
        painter.drawPath(play);
    }

    // 三角外面留一圈深色描边，把底纹和图形分开，缩小时边界更干净。
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(10, 11, 20, 220), 3.4, Qt::SolidLine, Qt::RoundCap,
                        Qt::RoundJoin));
    painter.drawPath(play);

    painter.setPen(QPen(QBrush(accentGradient()), 2.0, Qt::SolidLine, Qt::RoundCap,
                        Qt::RoundJoin));
    painter.setBrush(QBrush(accentGradient()));
    painter.drawPath(play);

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
