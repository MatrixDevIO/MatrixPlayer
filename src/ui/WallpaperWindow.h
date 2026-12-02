#pragma once

#include <QWidget>

class VideoRender;
class QResizeEvent;

// Borderless window that only owns a video surface.  In wallpaper mode its
// native handle is reparented under Explorer's WorkerW window.
class WallpaperWindow : public QWidget {
    Q_OBJECT

public:
    explicit WallpaperWindow(QWidget* parent = nullptr);

    VideoRender* render() const { return m_render; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    VideoRender* m_render = nullptr;
};
