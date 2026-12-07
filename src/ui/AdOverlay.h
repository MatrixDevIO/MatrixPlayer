#pragma once

#include <QWidget>

class QLabel;
class QPushButton;

// 播放画面右下角的广告卡片。点击右上角关闭按钮后隐藏当前视频的广告，
// 切换到新视频时由主窗口重新展示。
class AdOverlay : public QWidget {
    Q_OBJECT

public:
    explicit AdOverlay(QWidget* parent = nullptr);

    // 播放视频时展示广告，并重新允许关闭（每次开始新视频都展示一次）。
    void showAd();
    void hideAd();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QLabel* m_badge = nullptr;
    QLabel* m_title = nullptr;
    QLabel* m_subtitle = nullptr;
    QPushButton* m_closeButton = nullptr;
};
