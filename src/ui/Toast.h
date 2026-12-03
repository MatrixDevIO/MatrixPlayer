#pragma once

#include <QRect>
#include <QWidget>

class QLabel;
class QPushButton;
class QTimer;
class QGraphicsOpacityEffect;
class QPropertyAnimation;

class Toast : public QWidget {
    Q_OBJECT

public:
    explicit Toast(QWidget* parent);

    void showMessage(const QString& text, int durationMs = 2200);
    // 带可点击操作的提示（如“是否播放该链接”）；点击后发出 actionTriggered。
    void showAction(const QString& text, const QString& actionText, int durationMs = 8000);

    // 提示条相对哪块区域居中。播放列表展开时视频区域比窗口窄，
    // 由主窗口传入视频区域，提示才会落在画面正中间。
    void setAnchorRect(const QRect& rect);

signals:
    void actionTriggered();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void present(const QString& text, int durationMs);
    void fadeOut();
    void reposition();

    QLabel* m_label = nullptr;
    QPushButton* m_actionButton = nullptr;
    QTimer* m_hideTimer = nullptr;
    QGraphicsOpacityEffect* m_effect = nullptr;
    QPropertyAnimation* m_fade = nullptr;
    QRect m_anchor;
};
