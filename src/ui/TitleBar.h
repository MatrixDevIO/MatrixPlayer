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

signals:
    void minimizeClicked();
    void maximizeToggle();
    void closeClicked();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    void updateElidedTitle();

    QLabel* m_titleLabel = nullptr;
    IconButton* m_minimizeButton = nullptr;
    IconButton* m_maximizeButton = nullptr;
    IconButton* m_closeButton = nullptr;
    QString m_fullTitle;
};
