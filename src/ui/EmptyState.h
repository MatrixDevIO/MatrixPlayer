#pragma once

#include <QWidget>

class QEnterEvent;
class QResizeEvent;

class EmptyState : public QWidget {
    Q_OBJECT

public:
    explicit EmptyState(QWidget* parent = nullptr);
    // 主题切换后重建按钮渐变并重绘光晕（主题色在 ctor / paint 时读取）。
    void refreshTheme();

signals:
    void openClicked();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    bool m_hover = false;
};
