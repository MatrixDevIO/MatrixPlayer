#pragma once

#include "core/AudioPlayer.h"
#include "core/Demuxer.h"
#include "core/MediaClock.h"
#include "core/MediaTypes.h"
#include "core/SubtitleService.h"
#include "core/VideoDecoder.h"

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QString>
#include <QTimer>

#include <atomic>
#include <memory>
#include <thread>

class PlayerEngine : public QObject {
    Q_OBJECT

public:
    enum class State {
        Stopped,
        Playing,
        Paused,
    };
    Q_ENUM(State)

    explicit PlayerEngine(QObject* parent = nullptr);
    ~PlayerEngine() override;

    // 本地文件同步打开；http/https 地址在后台线程完成阻塞的建连与探测，
    // 打开结果通过 mediaOpened / errorOccurred 异步通知，期间 UI 线程保持响应。
    bool open(const QString& path, qint64 startPositionMs = 0);
    void stop();

    // 边下边播的容器没有总时长信息，这里补一个“已知时长”，
    // 让进度条能显示长度（仍不可拖动，先缓冲完再说）。
    void setDurationHint(qint64 durationMs) { m_durationHintMs = durationMs; }

    void play();
    void pause();
    void togglePlayPause();

    void seek(qint64 positionMs);

    State state() const { return m_state; }
    bool hasMedia() const { return m_demuxer.isOpen(); }
    QString mediaPath() const { return m_path; }
    MediaInfo mediaInfo() const { return m_info; }

    qint64 positionMs() const { return m_positionMs; }
    qint64 durationMs() const { return m_durationMs; }
    bool isSeekable() const { return m_seekable; }

    double speed() const { return m_speed; }
    void setSpeed(double speed);

    int volume() const { return m_volume; }
    void setVolume(int volume);
    bool isMuted() const { return m_muted; }
    void setMuted(bool muted);

    void setAudioTrack(int streamIndex);
    int currentAudioTrack() const { return m_audioTrackStream; }

    void setSubtitleTrack(int index);
    SubtitleService* subtitles() { return &m_subtitles; }

    void setHardwareDecoding(bool enabled);
    bool hardwareDecoding() const { return m_hwEnabled; }

    // 低内存模式：限制解码输出分辨率、收窄帧队列与视频包队列、减少解码线程。
    // 4K 全尺寸 RGBA 帧每帧 33MB，4K 视频在默认模式下稳态要 600MB 以上，
    // 低内存模式能把这一部分压到十分之一。
    void setLowMemoryMode(bool enabled);
    bool lowMemoryMode() const { return m_lowMemoryMode; }
    bool isHardwareDecodingActive() const { return m_videoDecoder.isHardware(); }

    void setPictureParams(int brightness, int contrast, int saturation);
    int brightness() const { return m_brightness; }
    int contrast() const { return m_contrast; }
    int saturation() const { return m_saturation; }

    QImage currentFrame() const { return m_lastFrame; }
    double currentAspect() const { return m_lastAspect; }

signals:
    void mediaOpened(const MediaInfo& info);
    void stateChanged(PlayerEngine::State state);
    void positionChanged(qint64 positionMs);
    void durationChanged(qint64 durationMs);
    void seekableChanged(bool seekable);
    void videoFrameReady(const QImage& image, double aspect);
    void volumeChanged(int volume);
    void mutedChanged(bool muted);
    void speedChanged(double speed);
    void audioTrackChanged(int streamIndex);
    void subtitleTracksChanged();
    void subtitleTrackChanged(int index);
    void pictureParamsChanged(int brightness, int contrast, int saturation);
    void playbackFinished();
    void warningOccurred(const QString& message);
    void errorOccurred(const QString& message);

private:
    struct AsyncOpenResult;

    bool startPlayback(const QString& path, qint64 startPositionMs);
    void beginNetworkOpen(const QString& path, qint64 startPositionMs);
    void handleNetworkOpenFinished(quint64 generation);
    void cancelPendingOpen();

    void onTick();
    void presentDueFrames(double clockSeconds);
    double masterClock();
    void emitPosition(bool force = false);
    void resetPlaybackState();
    void checkFinished();

    Demuxer m_demuxer;
    AudioPlayer m_audio;
    VideoDecoder m_videoDecoder;
    VideoFrameQueue m_frames;
    SubtitleService m_subtitles;
    MediaClock m_videoClock;
    QTimer m_tickTimer;

    State m_state = State::Stopped;
    QString m_path;
    MediaInfo m_info;
    qint64 m_durationMs = 0;
    qint64 m_durationHintMs = 0;
    qint64 m_positionMs = 0;
    bool m_seekable = false;

    bool m_hasVideo = false;
    bool m_hasAudio = false;
    int m_audioTrackStream = -1;

    double m_speed = 1.0;
    int m_volume = 100;
    bool m_muted = false;
    bool m_hwEnabled = true;
    bool m_lowMemoryMode = false;

    int m_brightness = 0;
    int m_contrast = 0;
    int m_saturation = 0;

    QImage m_lastFrame;
    double m_lastAspect = 16.0 / 9.0;
    double m_lastPresentedPts = 0.0;
    // seek 后从关键帧解码，目标位置之前解出的帧只作参考、不呈现；
    // < 0 表示没有限制。
    double m_presentFromSeconds = -1.0;

    bool m_audioDrainedHandled = false;
    bool m_finishedEmitted = false;

    QElapsedTimer m_positionTimer;
    int m_lastEmittedMs = -1;

    std::thread m_openThread;
    std::shared_ptr<std::atomic<bool>> m_openCancel;
    std::shared_ptr<AsyncOpenResult> m_openResult;
    quint64 m_openGeneration = 0;
    QString m_pendingOpenPath;
    qint64 m_pendingOpenStartMs = 0;
    // 网络异步打开完成前用户已要求暂停（切换硬解等），开播后立即补上暂停。
    bool m_pendingPauseAfterOpen = false;
};
