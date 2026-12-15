#include "core/PlayerEngine.h"

#include "core/FFmpegUtils.h"

#include <QFileInfo>
#include <QMetaObject>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
}

struct PlayerEngine::AsyncOpenResult {
    AVFormatContext* format = nullptr;
    std::string error;
};

namespace {

// 低内存模式下的解码输出上限：输出帧长边不超过 1080，
// 4K 的 33MB/帧变成 1080p 的 8.3MB/帧。
constexpr int kLowMemoryDimension = 1080;
// 低内存模式下的视频包队列上限（个）。
constexpr size_t kLowMemoryPacketLimit = 96;
// 低内存模式下的解码线程数。
constexpr int kLowMemoryThreads = 2;

// 视频帧队列深度：队列里放的是全尺寸 RGBA8888 帧，4K 一帧 33MB。
// 深度每多一帧就多一份全尺寸缓冲，高分辨率必须收紧。
int frameQueueDepth(int width, int height, bool lowMemory)
{
    if (lowMemory)
        return 2;
    const long long pixels = static_cast<long long>(width) * height;
    if (pixels >= 3840LL * 2160LL)
        return 3;
    if (pixels >= 2560LL * 1440LL)
        return 4;
    return 6;
}

} // namespace

PlayerEngine::PlayerEngine(QObject* parent)
    : QObject(parent)
{
    m_tickTimer.setTimerType(Qt::PreciseTimer);
    m_tickTimer.setInterval(10);
    connect(&m_tickTimer, &QTimer::timeout, this, &PlayerEngine::onTick);

    connect(&m_subtitles, &SubtitleService::tracksChanged, this,
            &PlayerEngine::subtitleTracksChanged);
    connect(&m_subtitles, &SubtitleService::activeTrackChanged, this,
            &PlayerEngine::subtitleTrackChanged);
    connect(&m_subtitles, &SubtitleService::subtitleError, this,
            [this](const QString& message) { emit warningOccurred(message); });
}

PlayerEngine::~PlayerEngine()
{
    stop();
    m_tickTimer.stop();
}

bool PlayerEngine::open(const QString& path, qint64 startPositionMs)
{
    stop();

    const QString lowerPath = path.toLower();
    const bool network = lowerPath.startsWith(QStringLiteral("http://")) ||
                         lowerPath.startsWith(QStringLiteral("https://"));
    if (network) {
        // avformat_open_input / find_stream_info 在网络上可能阻塞几十秒，
        // 放到后台线程，主窗口在这期间仍然可以拖动、点击和重绘。
        beginNetworkOpen(path, startPositionMs);
        return true;
    }

    std::string error;
    if (!m_demuxer.open(path, &error)) {
        emit errorOccurred(QString::fromStdString(error));
        return false;
    }
    return startPlayback(path, startPositionMs);
}

void PlayerEngine::beginNetworkOpen(const QString& path, qint64 startPositionMs)
{
    m_pendingOpenPath = path;
    m_pendingOpenStartMs = startPositionMs;
    const quint64 generation = ++m_openGeneration;

    m_openCancel = std::make_shared<std::atomic<bool>>(false);
    m_openResult = std::make_shared<AsyncOpenResult>();

    auto result = m_openResult;
    auto cancel = m_openCancel;
    m_openThread = std::thread([this, path, generation, result, cancel] {
        std::string error;
        result->format = Demuxer::openInputBlocking(path, cancel.get(), &error);
        result->error = std::move(error);
        QMetaObject::invokeMethod(
            this, [this, generation] { handleNetworkOpenFinished(generation); },
            Qt::QueuedConnection);
    });
}

void PlayerEngine::handleNetworkOpenFinished(quint64 generation)
{
    if (generation != m_openGeneration || !m_openResult)
        return;

    if (m_openThread.joinable())
        m_openThread.join();

    const auto result = m_openResult;
    m_openResult.reset();
    m_openCancel.reset();

    if (!result->format) {
        m_pendingOpenPath.clear();
        emit errorOccurred(result->error.empty()
                               ? QStringLiteral("无法打开网络媒体")
                               : QString::fromStdString(result->error));
        return;
    }

    std::string error;
    const bool adopted = m_demuxer.adoptInput(result->format, m_pendingOpenPath, &error);
    // adoptInput 成功后所有权已转给 Demuxer；失败时它也会自行关闭。
    result->format = nullptr;
    if (!adopted) {
        m_pendingOpenPath.clear();
        emit errorOccurred(QString::fromStdString(error));
        return;
    }

    const QString path = m_pendingOpenPath;
    const qint64 startPositionMs = m_pendingOpenStartMs;
    m_pendingOpenPath.clear();
    startPlayback(path, startPositionMs);
}

void PlayerEngine::cancelPendingOpen()
{
    // 使在途的打开结果失效，并通知 FFmpeg 中断阻塞中的网络读写。
    ++m_openGeneration;
    if (m_openCancel)
        m_openCancel->store(true);
    if (m_openThread.joinable())
        m_openThread.join();
    if (m_openResult) {
        Demuxer::closeInput(m_openResult->format);
        m_openResult.reset();
    }
    m_openCancel.reset();
    m_pendingOpenPath.clear();
    m_pendingOpenStartMs = 0;
}

bool PlayerEngine::startPlayback(const QString& path, qint64 startPositionMs)
{
    m_path = path;
    m_info = MediaInfo{};
    m_info.path = path;
    m_info.title = QFileInfo(path).fileName();
    m_durationMs = static_cast<qint64>(std::llround(m_demuxer.duration() * 1000.0));
    // 流式容器读不到时长时用外部提示值补上，进度条至少知道总长度。
    if (m_durationMs <= 0 && m_durationHintMs > 0)
        m_durationMs = m_durationHintMs;
    m_durationHintMs = 0;
    m_info.durationMs = m_durationMs;
    m_seekable = m_demuxer.isSeekable();

    if (AVStream* video = m_demuxer.videoStream()) {
        m_info.hasVideo = true;
        m_info.width = video->codecpar->width;
        m_info.height = video->codecpar->height;
        m_info.fps = m_demuxer.fps();
        m_info.videoCodec = FFmpegUtils::codecName(video->codecpar->codec_id);
        if (m_info.width > 0 && m_info.height > 0)
            m_lastAspect = static_cast<double>(m_info.width) / m_info.height;
    }

    int ordinal = 1;
    for (int index : m_demuxer.audioStreamIndices()) {
        AVStream* stream = m_demuxer.audioStream(index);
        if (!stream)
            continue;
        AudioTrackInfo track;
        track.streamIndex = index;
        track.name = FFmpegUtils::audioTrackDisplayName(stream, ordinal++);
        track.codec = FFmpegUtils::codecName(stream->codecpar->codec_id);
        track.language = FFmpegUtils::streamLanguage(stream);
        m_info.audioTracks.push_back(track);
        if (m_info.audioCodec.isEmpty())
            m_info.audioCodec = track.codec;
    }
    m_info.hasAudio = !m_info.audioTracks.isEmpty();

    QVector<EmbeddedSubtitleInfo> embeddedSubtitles;
    int subtitleOrdinal = 1;
    for (int index : m_demuxer.subtitleStreamIndices()) {
        AVStream* stream = m_demuxer.streamAt(index);
        if (!stream)
            continue;
        const AVCodecDescriptor* descriptor =
            avcodec_descriptor_get(stream->codecpar->codec_id);
        if (!descriptor || !(descriptor->props & AV_CODEC_PROP_TEXT_SUB))
            continue;

        EmbeddedSubtitleInfo info;
        info.streamIndex = index;
        info.language = FFmpegUtils::streamLanguage(stream);
        info.name = QStringLiteral("内嵌字幕 %1").arg(subtitleOrdinal++);
        if (!info.language.isEmpty())
            info.name += QStringLiteral(" · ") + info.language;
        embeddedSubtitles.push_back(info);
    }

    double startSeconds = static_cast<double>(std::max<qint64>(0, startPositionMs)) / 1000.0;
    if (m_demuxer.duration() > 0.0) {
        const double maximum = std::max(0.0, m_demuxer.duration() - 0.5);
        startSeconds = std::min(startSeconds, maximum);
    }

    m_frames.reset();
    // 队列深度跟着分辨率走：4K 的全尺寸帧每帧 33MB，深度必须收紧。
    m_frames.setMaxFrames(frameQueueDepth(m_info.width, m_info.height, m_lowMemoryMode));
    // 刚打开的输入本来就在开头；对网络源执行 seek 会额外发起一次阻塞的
    // Range 请求，这里只在确实需要跳转时才 seek。
    if (startSeconds > 0.0)
        m_demuxer.seekImmediate(startSeconds);
    m_videoClock.set(startSeconds, false);
    m_videoClock.setSpeed(m_speed);

    m_lastPresentedPts = startSeconds;
    m_presentFromSeconds = startSeconds > 0.0 ? startSeconds : -1.0;
    m_audioDrainedHandled = false;
    m_finishedEmitted = false;
    m_lastFrame = QImage();
    m_lastAspect = m_info.width > 0 && m_info.height > 0
                       ? static_cast<double>(m_info.width) / m_info.height
                       : 16.0 / 9.0;
    m_positionMs = static_cast<qint64>(std::llround(startSeconds * 1000.0));
    m_lastEmittedMs = -1;

    m_hasVideo = m_demuxer.hasVideo();
    m_hasAudio = m_demuxer.hasAudio();
    m_audioTrackStream = m_demuxer.audioStreamIndex();

    bool videoStarted = false;
    if (m_hasVideo) {
        AVStream* stream = m_demuxer.videoStream();
        std::string videoError;
        videoStarted = m_videoDecoder.start(stream->codecpar, stream->time_base,
                                            m_demuxer.videoQueue(), &m_frames,
                                            m_demuxer.fps(), m_hwEnabled,
                                            m_lowMemoryMode ? kLowMemoryThreads : 0,
                                            m_lowMemoryMode ? kLowMemoryDimension : 0,
                                            &videoError);
        if (!videoStarted) {
            m_hasVideo = false;
            m_demuxer.setVideoEnabled(false);
            emit warningOccurred(QStringLiteral("视频解码启动失败：%1")
                                     .arg(QString::fromStdString(videoError)));
        }
    }

    bool audioStarted = false;
    if (m_hasAudio) {
        AVStream* stream = m_demuxer.audioStream(m_audioTrackStream);
        std::string audioError;
        audioStarted =
            stream && m_audio.open(stream->codecpar, stream->time_base,
                                   m_demuxer.audioQueue(), startSeconds, &audioError);
        if (audioStarted) {
            m_audio.setVolume(m_volume / 100.0f);
            m_audio.setMuted(m_muted);
            m_audio.setSpeed(m_speed);
        } else {
            m_hasAudio = false;
            m_demuxer.setAudioEnabled(false);
            emit warningOccurred(QStringLiteral("音频输出不可用：%1")
                                     .arg(QString::fromStdString(audioError)));
        }
    }

    if (!videoStarted && !audioStarted) {
        emit errorOccurred(QStringLiteral("无法启动音视频解码"));
        m_demuxer.close();
        m_path.clear();
        m_subtitles.reset();
        return false;
    }

    m_info.hasVideo = videoStarted;
    m_info.hasAudio = audioStarted;

    m_demuxer.start();
    if (audioStarted)
        m_audio.start();

    m_subtitles.loadForMedia(path, embeddedSubtitles);

    m_state = State::Playing;
    m_videoClock.setRunning(true);
    m_tickTimer.start();
    m_positionTimer.start();

    emit mediaOpened(m_info);
    emit durationChanged(m_durationMs);
    emit seekableChanged(m_seekable);
    emit stateChanged(m_state);
    emit positionChanged(m_positionMs);
    emit volumeChanged(m_volume);
    emit mutedChanged(m_muted);
    emit speedChanged(m_speed);
    emit audioTrackChanged(m_audioTrackStream);

    if (m_hwEnabled && videoStarted && !m_videoDecoder.isHardware()) {
        emit warningOccurred(QStringLiteral("硬件解码不可用，已自动切换为软件解码"));
    }

    if (m_pendingPauseAfterOpen) {
        m_pendingPauseAfterOpen = false;
        pause();
    }

    return true;
}

void PlayerEngine::stop()
{
    // 先取消可能在后台阻塞的网络打开，避免切换视频 / 退出时留下悬挂线程。
    cancelPendingOpen();

    const bool hadMedia = m_demuxer.isOpen();

    m_tickTimer.stop();
    m_demuxer.stop();
    m_videoDecoder.stop();
    m_audio.stop();
    m_frames.abort();
    m_frames.reset();
    m_demuxer.close();
    m_subtitles.reset();

    m_state = State::Stopped;
    m_path.clear();
    m_info = MediaInfo{};
    m_durationMs = 0;
    m_positionMs = 0;
    m_seekable = false;
    m_hasVideo = false;
    m_hasAudio = false;
    m_audioTrackStream = -1;
    m_audioDrainedHandled = false;
    m_finishedEmitted = false;
    m_lastFrame = QImage();
    m_lastAspect = 16.0 / 9.0;
    m_lastPresentedPts = 0.0;
    m_presentFromSeconds = -1.0;
    m_lastEmittedMs = -1;
    m_pendingPauseAfterOpen = false;

    if (hadMedia) {
        emit stateChanged(m_state);
        emit positionChanged(0);
        emit durationChanged(0);
        emit seekableChanged(false);
        emit videoFrameReady(QImage(), m_lastAspect);
    }
}

void PlayerEngine::play()
{
    if (!m_demuxer.isOpen() || m_state == State::Playing)
        return;

    m_state = State::Playing;
    m_videoClock.setRunning(true);
    if (m_hasAudio)
        m_audio.setPaused(false);
    if (!m_tickTimer.isActive())
        m_tickTimer.start();
    m_positionTimer.restart();
    emit stateChanged(m_state);
    emitPosition(true);
}

void PlayerEngine::pause()
{
    if (m_state != State::Playing)
        return;

    m_state = State::Paused;
    if (m_hasAudio)
        m_audio.setPaused(true);
    m_videoClock.setRunning(false);
    emit stateChanged(m_state);
    emitPosition(true);
}

void PlayerEngine::togglePlayPause()
{
    if (m_state == State::Playing)
        pause();
    else if (m_state == State::Paused)
        play();
}

void PlayerEngine::seek(qint64 positionMs)
{
    if (!m_demuxer.isOpen() || !m_seekable)
        return;

    qint64 target = std::max<qint64>(0, positionMs);
    if (m_durationMs > 0)
        target = std::min(target, m_durationMs);

    const double seconds = static_cast<double>(target) / 1000.0;

    m_demuxer.requestSeek(seconds);
    m_frames.flush();
    m_audio.flush(seconds);

    m_videoClock.set(seconds, m_state == State::Playing);
    m_presentFromSeconds = seconds;
    m_audioDrainedHandled = false;
    m_finishedEmitted = false;
    m_lastPresentedPts = seconds;
    m_positionMs = target;
    m_lastEmittedMs = -1;

    emit positionChanged(target);
}

void PlayerEngine::setSpeed(double speed)
{
    speed = std::max(0.25, std::min(4.0, speed));
    if (std::fabs(speed - m_speed) < 0.0001)
        return;

    m_speed = speed;
    m_videoClock.setSpeed(speed);
    if (m_audio.isOpen())
        m_audio.setSpeed(speed);
    emit speedChanged(speed);
}

void PlayerEngine::setVolume(int volume)
{
    m_volume = std::max(0, std::min(100, volume));
    m_audio.setVolume(m_volume / 100.0f);
    emit volumeChanged(m_volume);
}

void PlayerEngine::setMuted(bool muted)
{
    if (m_muted == muted)
        return;
    m_muted = muted;
    m_audio.setMuted(muted);
    emit mutedChanged(muted);
}

void PlayerEngine::setAudioTrack(int streamIndex)
{
    if (!m_demuxer.isOpen() || streamIndex == m_audioTrackStream)
        return;
    AVStream* stream = m_demuxer.audioStream(streamIndex);
    if (!stream)
        return;

    const qint64 position = m_positionMs;
    m_demuxer.setAudioStream(streamIndex);
    m_audioTrackStream = streamIndex;

    if (m_hasAudio) {
        m_audio.switchStream(stream->codecpar, stream->time_base, m_demuxer.audioQueue(),
                             static_cast<double>(position) / 1000.0);
        // Realign both streams so a track queued ahead does not break sync.
        seek(position);
    }

    emit audioTrackChanged(streamIndex);
}

void PlayerEngine::setSubtitleTrack(int index)
{
    m_subtitles.setActiveTrack(index);
}

void PlayerEngine::setHardwareDecoding(bool enabled)
{
    if (m_hwEnabled == enabled)
        return;
    m_hwEnabled = enabled;

    if (m_demuxer.isOpen()) {
        const QString path = m_path;
        const qint64 position = m_positionMs;
        const State previous = m_state;
        const bool opened = open(path, position);
        if (opened && previous == State::Paused) {
            // 本地文件已经同步打开完；网络地址仍在后台打开，等开播后补暂停。
            if (m_demuxer.isOpen())
                pause();
            else
                m_pendingPauseAfterOpen = true;
        }
    }
}

void PlayerEngine::setLowMemoryMode(bool enabled)
{
    if (m_lowMemoryMode == enabled)
        return;
    m_lowMemoryMode = enabled;

    // 解封装侧的包队列上限。
    m_demuxer.setVideoQueueLimit(enabled ? kLowMemoryPacketLimit : 384);
    // 解码输出分辨率上限。
    m_videoDecoder.setMaxDimension(enabled ? kLowMemoryDimension : 0);

    // 正在播放时按新策略重开一次，让设置立刻生效。
    if (m_demuxer.isOpen()) {
        const QString path = m_path;
        const qint64 position = m_positionMs;
        const State previous = m_state;
        const bool opened = open(path, position);
        if (opened && previous == State::Paused) {
            if (m_demuxer.isOpen())
                pause();
            else
                m_pendingPauseAfterOpen = true;
        }
    }
}

void PlayerEngine::setPictureParams(int brightness, int contrast, int saturation)
{
    m_brightness = std::max(-100, std::min(100, brightness));
    m_contrast = std::max(-100, std::min(100, contrast));
    m_saturation = std::max(-100, std::min(100, saturation));
    emit pictureParamsChanged(m_brightness, m_contrast, m_saturation);
}

double PlayerEngine::masterClock()
{
    if (m_hasAudio && m_audio.hasClock()) {
        if (!m_audio.isDrained())
            return m_audio.clock();

        if (!m_audioDrainedHandled) {
            m_audioDrainedHandled = true;
            const double fallback =
                std::max(m_lastPresentedPts, static_cast<double>(m_positionMs) / 1000.0);
            m_videoClock.set(fallback, m_state == State::Playing);
        }
    }
    return m_videoClock.value();
}

void PlayerEngine::presentDueFrames(double clockSeconds)
{
    PacketQueue* queue = m_demuxer.videoQueue();
    if (!queue)
        return;

    const int serial = queue->serial();
    const bool seekFilter = m_presentFromSeconds >= 0.0;
    std::shared_ptr<VideoFrame> latest;
    std::shared_ptr<VideoFrame> frame;

    while (m_frames.tryPeek(frame)) {
        if (frame->serial != serial) {
            m_frames.tryPop(frame);
            continue;
        }
        if (seekFilter) {
            // 关键帧到 seek 目标之间的帧直接丢掉；目标处的第一帧无论
            // 时钟是否已到都立即呈现（暂停状态下时钟是静止的）。
            if (frame->pts < m_presentFromSeconds - 0.0005) {
                m_frames.tryPop(frame);
                continue;
            }
            m_frames.tryPop(frame);
            latest = frame;
            break;
        }
        if (frame->pts > clockSeconds + 0.005)
            break;
        m_frames.tryPop(frame);
        latest = frame;
    }

    if (!latest)
        return;

    if (seekFilter)
        m_presentFromSeconds = -1.0;

    m_lastFrame = latest->image;
    m_lastAspect = latest->aspect;
    m_lastPresentedPts = latest->pts;

    const bool audioMaster = m_hasAudio && m_audio.hasClock() && !m_audio.isDrained();
    if (!audioMaster) {
        if (std::fabs(m_videoClock.value() - latest->pts) > 0.25)
            m_videoClock.set(latest->pts, m_state == State::Playing);
    }

    emit videoFrameReady(latest->image, latest->aspect);
}

void PlayerEngine::emitPosition(bool force)
{
    if (!force && m_positionTimer.isValid() && m_positionTimer.elapsed() < 70)
        return;

    if (force || m_positionMs != m_lastEmittedMs) {
        m_lastEmittedMs = m_positionMs;
        m_positionTimer.restart();
        emit positionChanged(m_positionMs);
    }
}

void PlayerEngine::onTick()
{
    if (!m_demuxer.isOpen())
        return;

    const double clock = masterClock();
    presentDueFrames(clock);

    if (m_state != State::Playing)
        return;

    qint64 position = static_cast<qint64>(std::llround(clock * 1000.0));
    position = std::max<qint64>(0, position);
    if (m_durationMs > 0)
        position = std::min(position, m_durationMs);
    m_positionMs = position;

    emitPosition();
    checkFinished();
}

void PlayerEngine::checkFinished()
{
    if (m_finishedEmitted)
        return;
    if (!m_demuxer.isEof())
        return;
    if (m_hasVideo && (!m_videoDecoder.isEos() || !m_frames.isEmpty()))
        return;
    if (m_hasAudio && !m_audio.isDrained())
        return;
    if (!m_hasVideo && !m_hasAudio)
        return;

    if (m_durationMs > 0)
        m_positionMs = m_durationMs;

    m_finishedEmitted = true;
    emit positionChanged(m_positionMs);
    emit playbackFinished();
}
