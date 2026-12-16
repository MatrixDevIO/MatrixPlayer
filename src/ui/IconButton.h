#pragma once

#include <QAbstractButton>
#include <QIcon>

class QVariantAnimation;

class IconButton : public QAbstractButton {
    Q_OBJECT

public:
    enum class Icon {
        Play,
        Pause,
        Stop,
        Previous,
        Next,
        VolumeHigh,
        VolumeMedium,
        VolumeLow,
        Muted,
        Fullscreen,
        ExitFullscreen,
        Playlist,
        Settings,
        Screenshot,
        Download,
        Subtitle,
        Audio,
        Wallpaper,
        Folder,
        Trash,
        Close,
        Minimize,
        Maximize,
        Restore,
        Mini,
        LoopAll,
        LoopOne,
        ChevronLeft,
        ChevronRight,
        More,
        FilePlus,
        Sort,
        ZoomIn,
        ZoomOut,
        Fit,
        ActualSize,
        Rotate,
        Slideshow,
    };
    Q_ENUM(Icon)

    explicit IconButton(Icon icon, QWidget* parent = nullptr);

    void setIconType(Icon icon);
    Icon iconType() const { return m_icon; }

    void setIconSize(int size);
    void setAccent(bool accent);
    void setFlatBackground(bool flat);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    void drawIcon(QPainter& painter, const QRectF& area, const QColor& color) const;

    Icon m_icon = Icon::Play;
    int m_iconSize = 20;
    bool m_accent = false;
    bool m_flatBackground = false;
    qreal m_hoverProgress = 0.0;
    QVariantAnimation* m_hoverAnim = nullptr;
};
