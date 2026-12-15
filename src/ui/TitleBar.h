#pragma once

#include <QFrame>

class QLabel;
class IconButton;

class TitleBar : public QFrame {
    Q_OBJECT

public:
    explicit TitleBar(QWidget* parent = nullptr);

    void setTitle(const QString& title);
    void setMaximized(bool maximized);
    // 迷你模式下标题栏浮动显示：背景改为半透明渐变，这里同步按钮状态与提示文字。
    void setMiniMode(bool mini);

signals:
    void minimizeClicked();
    void maximizeToggle();
    void closeClicked();
    void miniClicked();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    void updateElidedTitle();

    QLabel* m_titleLabel = nullptr;
    IconButton* m_miniButton = nullptr;
    IconButton* m_minimizeButton = nullptr;
    IconButton* m_maximizeButton = nullptr;
    IconButton* m_closeButton = nullptr;
    QString m_fullTitle;
    // 迷你模式浮动透明标题栏：置位后绘制更透明的渐变背景。
    bool m_miniMode = false;
};
