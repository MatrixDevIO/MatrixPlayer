#pragma once

#include <QElapsedTimer>
#include <QRectF>
#include <QWidget>

class QTimer;
class QMouseEvent;
class QKeyEvent;
class QCloseEvent;

// Full-window animated brand intro.  Everything is painted with QPainter and
// driven by a single timeline, so no external media or codecs are required.
class IntroScreen : public QWidget {
    Q_OBJECT

public:
    explicit IntroScreen(QWidget* parent = nullptr);

    void finish();

signals:
    void finished();

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void tick();
    QRectF skipRect() const;
    qreal elapsedSeconds() const;

    QElapsedTimer m_clock;
    QTimer* m_frameTimer = nullptr;
    bool m_started = false;
    bool m_done = false;
};
