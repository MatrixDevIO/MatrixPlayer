#pragma once

#include <QWidget>

class QLabel;
class QGraphicsOpacityEffect;
class QPropertyAnimation;

class Toast : public QWidget {
    Q_OBJECT

public:
    explicit Toast(QWidget* parent);

    void showMessage(const QString& text, int durationMs = 2200);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void reposition();

    QLabel* m_label = nullptr;
    QGraphicsOpacityEffect* m_effect = nullptr;
    QPropertyAnimation* m_fade = nullptr;
};
