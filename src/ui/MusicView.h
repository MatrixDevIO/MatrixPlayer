#pragma once

#include <QColor>
#include <QImage>
#include <QPixmap>
#include <QString>
#include <QWidget>

class QTimer;

// 音乐播放模式的主画面：圆形封面 + 曲目信息，替代视频渲染区域。
// 播放列表与进度条仍复用 PlaylistPanel / ControlBar。
class MusicView : public QWidget {
    Q_OBJECT

public:
    explicit MusicView(QWidget* parent = nullptr);

    void setTrack(const QString& title, const QString& artist, const QString& album);
    void setCover(const QImage& cover);
    void setPlaying(bool playing);
    void clearTrack();
    // 主题切换后刷新无封面时的强调色。
    void refreshTheme();

signals:
    void doubleClicked();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    qreal coverSide() const;
    void rebuildCoverPixmap(qreal side);
    void refreshAccent();
    void updateSpinTimer();
    void drawDisc(QPainter& painter, const QRectF& rect);

    QString m_title;
    QString m_artist;
    QString m_album;
    QImage m_cover;
    QPixmap m_coverPixmap;
    int m_coverPixmapSide = 0;
    QColor m_accent;
    bool m_playing = false;
    qreal m_rotation = 0.0;
    QTimer* m_spinTimer = nullptr;
};
