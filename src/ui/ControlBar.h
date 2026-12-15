#pragma once

#include <QFrame>

class IconButton;
class SeekSlider;
class VolumeSlider;
class QLabel;
class QPushButton;
class QHBoxLayout;
class QTimer;
class QGraphicsOpacityEffect;
class QPropertyAnimation;

class ControlBar : public QFrame {
    Q_OBJECT

public:
    explicit ControlBar(QWidget* parent = nullptr);

    // 主题切换后重建音量弹层底色。
    void refreshTheme();

    void setPlaying(bool playing);
    void setTime(qint64 positionMs, qint64 durationMs);
    void setScrubTime(qint64 positionMs);
    void setSeekable(bool seekable);
    void setVolume(int volume, bool muted);
    void setSpeed(double speed);
    void setQuality(const QString& label, bool enabled);
    void setPlaylistVisible(bool visible);
    void setFullscreen(bool fullscreen);
    void setLoopMode(int mode); // 0 顺序 1 列表 2 单个循环 3 单个播放 4 随机
    void setHasAudio(bool hasAudio);
    void setSubtitleState(bool hasTracks, bool active);
    void setWallpaperSupported(bool supported);
    void setWallpaperMode(bool active);
    // 音乐模式：隐藏截图 / 字幕 / 清晰度 / 壁纸等只对视频有意义的入口。
    void setMusicMode(bool music);
    // 迷你模式：小窗下不提供播放列表面板入口。
    void setMiniMode(bool mini);
    // 无边框模式：只留画面，控制栏不显示播放列表入口。
    void setPlaylistButtonHidden(bool hidden);

signals:
    void playPauseClicked();
    void previousClicked();
    void nextClicked();
    void stopClicked();
    void seekRequested(qint64 positionMs);
    void scrubbing(qint64 positionMs);
    void scrubStarted();
    void scrubEnded();
    void volumeChanged(int volume);
    void muteToggled();
    void speedMenuRequested();
    void qualityMenuRequested();
    void subtitleMenuRequested();
    void audioMenuRequested();
    void screenshotClicked();
    // 下载当前视频到本地（站点视频由 yt-dlp 下载，本地文件直接复制）。
    void downloadClicked();
    void settingsRequested();
    void playlistToggled();
    void loopToggled();
    void fullscreenToggled();
    void wallpaperToggled();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void reflow();
    void showVolumePopup();
    void scheduleHideVolumePopup();
    void hideVolumePopup();

    QWidget* m_buttonRow = nullptr;
    QWidget* m_leftGroup = nullptr;
    QWidget* m_centerGroup = nullptr;
    QWidget* m_rightGroup = nullptr;

    IconButton* m_previousButton = nullptr;
    IconButton* m_playButton = nullptr;
    IconButton* m_nextButton = nullptr;
    IconButton* m_stopButton = nullptr;
    IconButton* m_volumeButton = nullptr;
    VolumeSlider* m_volumeSlider = nullptr;
    QLabel* m_volumeLabel = nullptr;
    QWidget* m_volumePopup = nullptr;
    QTimer* m_volumeHideTimer = nullptr;
    QGraphicsOpacityEffect* m_volumeOpacity = nullptr;
    QPropertyAnimation* m_volumeFade = nullptr;
    IconButton* m_subtitleButton = nullptr;
    IconButton* m_audioButton = nullptr;
    IconButton* m_screenshotButton = nullptr;
    IconButton* m_downloadButton = nullptr;
    IconButton* m_settingsButton = nullptr;
    IconButton* m_wallpaperButton = nullptr;
    IconButton* m_loopButton = nullptr;
    IconButton* m_playlistButton = nullptr;
    IconButton* m_fullscreenButton = nullptr;
    SeekSlider* m_seekSlider = nullptr;
    QLabel* m_currentTime = nullptr;
    QLabel* m_totalTime = nullptr;
    QPushButton* m_speedButton = nullptr;
    QPushButton* m_qualityButton = nullptr;

    int m_volumeValue = 100;
    bool m_muted = false;
    int m_loopMode = 1;
    qint64 m_duration = 0;
    bool m_wallpaperSupported = false;
    bool m_musicMode = false;
    bool m_miniMode = false;
    bool m_playlistButtonHidden = false;
};
