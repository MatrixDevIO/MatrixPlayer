#pragma once

#include <QWidget>

class SeekSlider : public QWidget {
    Q_OBJECT

public:
    explicit SeekSlider(QWidget* parent = nullptr);

    void setRange(qint64 minimum, qint64 maximum);
    void setValue(qint64 value);
    void setSeekable(bool seekable);
    qint64 value() const { return m_value; }
    qint64 maximum() const { return m_maximum; }
    bool isDragging() const { return m_dragging; }

signals:
    void seekRequested(qint64 positionMs);
    void scrubbing(qint64 positionMs);
    void scrubStarted();
    void scrubEnded();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    QRectF trackRect() const;
    int positionToX(qint64 value) const;
    qint64 xToValue(int x) const;

    qint64 m_minimum = 0;
    qint64 m_maximum = 0;
    qint64 m_value = 0;
    bool m_dragging = false;
    bool m_hovered = false;
    bool m_seekable = true;
    int m_hoverX = 0;
};
