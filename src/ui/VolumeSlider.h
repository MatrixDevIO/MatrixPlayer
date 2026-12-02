#pragma once

#include <QPointF>
#include <QWidget>

class QWheelEvent;

class VolumeSlider : public QWidget {
    Q_OBJECT

public:
    explicit VolumeSlider(QWidget* parent = nullptr);

    void setValue(int value);
    int value() const { return m_value; }
    void setVertical(bool vertical);
    bool isVertical() const { return m_vertical; }

signals:
    void valueChanged(int value);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    void updateFromPosition(const QPointF& position);
    QRectF trackRect() const;

    int m_value = 100;
    bool m_hovered = false;
    bool m_vertical = false;
};
