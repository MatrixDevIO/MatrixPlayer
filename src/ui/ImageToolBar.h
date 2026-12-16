#pragma once

#include <QFrame>

class IconButton;
class QLabel;

// 图片浏览浮动工具栏：浮在画面底部居中的半透明胶囊，
// 提供上一张 / 下一张、缩小 / 放大、适应窗口、1:1、旋转、幻灯片与退出。
class ImageToolBar : public QFrame {
    Q_OBJECT

public:
    explicit ImageToolBar(QWidget* parent = nullptr);

    // 只有一张图片时禁用翻页与幻灯片入口。
    void setHasMultiple(bool multiple);
    void setSlideshowActive(bool active);
    void setZoom(double scale, bool fit);

signals:
    void previousRequested();
    void nextRequested();
    void zoomOutRequested();
    void zoomInRequested();
    void fitRequested();
    void actualRequested();
    void rotateRequested();
    void slideshowRequested();
    void exitRequested();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    IconButton* m_previousButton = nullptr;
    IconButton* m_nextButton = nullptr;
    IconButton* m_zoomOutButton = nullptr;
    IconButton* m_zoomInButton = nullptr;
    IconButton* m_fitButton = nullptr;
    IconButton* m_actualButton = nullptr;
    IconButton* m_rotateButton = nullptr;
    IconButton* m_slideshowButton = nullptr;
    IconButton* m_exitButton = nullptr;
    QLabel* m_zoomLabel = nullptr;
};
