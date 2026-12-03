// 开发用：把 BrandLogo 按多个尺寸渲染成一张预览图，方便肉眼检查小尺寸表现。
#include "ui/BrandLogo.h"

#include <QGuiApplication>
#include <QImage>
#include <QPainter>

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    const QString out = argc > 1 ? QString::fromLocal8Bit(argv[1])
                                 : QStringLiteral("logo_preview.png");

    const int sizes[] = {512, 192, 96, 64, 48, 32, 24, 16};
    int width = 40;
    for (int s : sizes)
        width += s + 28;
    const int height = 320;

    QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
    image.fill(QColor(9, 11, 16));
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);

    int x = 20;
    QFont label = painter.font();
    label.setPixelSize(11);
    for (int s : sizes) {
        const int y = 40 + (256 - s) / 2;
        painter.drawPixmap(x, y, BrandLogo::pixmap(s, true));
        painter.setFont(label);
        painter.setPen(QColor(150, 160, 180));
        painter.drawText(QRect(x - 8, 305, s + 16, 16), Qt::AlignCenter, QString::number(s));
        x += s + 28;
    }

    // 标题栏那种「无底片」用法单独一行。
    const int y2 = 20;
    int x2 = 20;
    for (int s : {48, 32, 24}) {
        painter.drawPixmap(x2, y2 + (48 - s) / 2, BrandLogo::pixmap(s, false));
        x2 += s + 20;
    }

    painter.end();
    image.save(out);

    // 各尺寸单独存一份，供打包 .ico 使用。
    for (int s : {16, 24, 32, 48, 64, 128, 256}) {
        BrandLogo::pixmap(s, false).save(out + QStringLiteral(".%1.png").arg(s));
        BrandLogo::pixmap(s, true).save(out + QStringLiteral(".bg%1.png").arg(s));
    }
    return 0;
}
