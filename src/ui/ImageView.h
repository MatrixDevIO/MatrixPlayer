#pragma once

#include <QImage>
#include <QPoint>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QWidget>

class QMovie;

// 图片浏览画布：居中绘制，支持适应窗口 / 1:1 / 滚轮缩放平移 / 顺时针旋转 / GIF 动图。
// 滚轮直接以光标为锚点放大缩小，翻页由方向键、工具栏或外部驱动。
class ImageView : public QWidget {
    Q_OBJECT

public:
    explicit ImageView(QWidget* parent = nullptr);

    // 载入图片：静态图走 QImageReader（应用 EXIF 方向、超大图自动降采样），
    // gif/mng 等动图走 QMovie。失败时返回 false 并写 error。
    bool loadFile(const QString& path, QString* error = nullptr);
    void clear();
    bool hasImage() const { return !m_image.isNull() || m_movie != nullptr; }
    QSize sourceSize() const;

    bool fitMode() const { return m_fit; }
    double scale() const;
    void setFitMode();
    void setActualScale();
    void zoomBy(double factor);
    // 以控件坐标 anchor 指向的图像点为锚缩放，滚轮缩放时保持光标下的内容不跑位。
    void zoomAt(const QPointF& anchor, double factor);
    void zoomStep(int direction);
    void rotateClockwise();

    // 底部信息条的文字（文件名 / 尺寸 / 序号），缩放比例由本控件自行追加。
    void setInfoText(const QString& text);
    void setSlideshowActive(bool active);
    // 底部信息条距画布底边的距离：浮动工具栏显示时上移，避免重叠。
    void setInfoBottomMargin(int margin);

signals:
    void stepRequested(int delta);
    void contextMenuRequested(const QPoint& globalPos);
    void zoomChanged(double scale, bool fit);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    QSizeF rotatedSize() const;
    double fitScale() const;
    bool canPan() const;
    void clampOffset();
    void updateCursorShape();
    QSize currentSourceSize() const;

    QImage m_image;
    QMovie* m_movie = nullptr;
    int m_rotation = 0;           // 0 / 90 / 180 / 270
    bool m_fit = true;            // 适应窗口
    double m_manualScale = 1.0;   // 非适应模式下的缩放（相对原始像素）
    QPointF m_offset;             // 图像中心相对画布中心的偏移
    bool m_panning = false;
    QPoint m_panStart;
    QPointF m_panOffsetStart;
    QString m_infoText;
    bool m_slideshow = false;
    int m_infoBottomMargin = 18;
};
