#include "core/Demuxer.h"

#include "core/FFmpegUtils.h"

#include <QHash>
#include <QUrl>

#include <algorithm>
#include <chrono>
#include <cmath>

extern "C" {
#include <libavutil/avutil.h>
#include <libavutil/opt.h>
}

namespace {
// 播放器同一时刻只放一路媒体，代理用进程内静态变量传递即可，
// 不必把它加到 PlayerEngine / MainWindow 的每一层接口上。
QString g_httpProxy;

// 播放本地 HLS 清单（爱奇艺的 m3u8）时，进程里残留的 http_proxy 会让
// FFmpeg 去连代理，而分片只接受直连。开播前摘掉这些变量，关闭时原样还原。
QHash<QString, QString>* g_savedProxyEnv = nullptr;

void suspendProxyEnvironment()
{
    if (g_savedProxyEnv)
        return;
    static const char* keys[] = {"http_proxy", "https_proxy", "all_proxy",
                                 "HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY"};
    auto* saved = new QHash<QString, QString>();
    for (const char* key : keys) {
        const QString name = QString::fromLatin1(key);
        if (!qEnvironmentVariableIsSet(key))
            continue;
        saved->insert(name, QString::fromLocal8Bit(qgetenv(key)));
        qunsetenv(key);
    }
    g_savedProxyEnv = saved;
}

void restoreProxyEnvironment()
{
    if (!g_savedProxyEnv)
        return;
    for (auto it = g_savedProxyEnv->cbegin(); it != g_savedProxyEnv->cend(); ++it)
        qputenv(it.key().toLocal8Bit(), it.value().toLocal8Bit());
    delete g_savedProxyEnv;
    g_savedProxyEnv = nullptr;
}

struct PathKind {
    bool network = false;
    bool localStream = false;
    bool hls = false;
    bool localPlaylist = false;
};

PathKind analyzePath(const QString& path)
{
    PathKind kind;
    const QString lowerPath = path.toLower();
    kind.network = lowerPath.startsWith(QStringLiteral("http://")) ||
                   lowerPath.startsWith(QStringLiteral("https://"));
    // 边下边播的本地管道：不能重连（会从流开头重发，导致数据错位），
    // 也不能把读超时设得太短（等待下载属于正常阻塞）。同时压缩探测长度，
    // 让第一帧尽快出来。
    kind.localStream = lowerPath.startsWith(QStringLiteral("http://127.0.0.1:")) ||
                       lowerPath.startsWith(QStringLiteral("http://localhost:")) ||
                       lowerPath.startsWith(QStringLiteral("http://[::1]:"));

    // HLS 清单：本地 .m3u8 / .m3u 与 http(s) 链接都交给 HLS 解封装。
    QString suffixPath = lowerPath;
    const int queryPos = suffixPath.indexOf(QLatin1Char('?'));
    if (queryPos >= 0)
        suffixPath.truncate(queryPos);
    const int fragmentPos = suffixPath.indexOf(QLatin1Char('#'));
    if (fragmentPos >= 0)
        suffixPath.truncate(fragmentPos);
    kind.hls = suffixPath.endsWith(QStringLiteral(".m3u8")) ||
               suffixPath.endsWith(QStringLiteral(".m3u"));
    kind.localPlaylist = kind.hls && !kind.network;
    return kind;
}

int interruptCallback(void* opaque)
{
    const auto* cancel = static_cast<const std::atomic<bool>*>(opaque);
    return cancel && cancel->load() ? 1 : 0;
}
}

void Demuxer::setHttpProxy(const QString& proxy)
{
    g_httpProxy = proxy.trimmed();
}

Demuxer::Demuxer() = default;

Demuxer::~Demuxer()
{
    close();
}

bool Demuxer::open(const QString& path, std::string* error)
{
    close();

    AVFormatContext* fmt = openInputBlocking(path, nullptr, error);
    if (!fmt)
        return false;
    return adoptInput(fmt, path, error);
}

AVFormatContext* Demuxer::openInputBlocking(const QString& path,
                                            const std::atomic<bool>* cancel,
                                            std::string* error)
{
    const PathKind kind = analyzePath(path);
    const QByteArray utf8Path = path.toUtf8();

    // 网络地址：开启 HTTP 重连与超时，交给 FFmpeg 协议栈处理缓冲与断线恢复。
    // 清单本身与分片、密钥可能分别来自 file / http / https，按白名单放行。
    AVDictionary* options = nullptr;
    if (kind.hls) {
        av_dict_set(&options, "protocol_whitelist",
                    "file,http,https,tcp,tls,crypto,httpproxy", 0);
        // 网络 HLS 的探测数据要真的从 CDN 下回来：腾讯等站点在慢速节点上
        // 一个分片只能跑到几十 KB/s，默认探测量会让首帧等上几十秒。
        // 这里压到 512KB / 2 秒，够识别容器与编码，又能明显缩短开播等待。
        if (kind.network) {
            av_dict_set(&options, "probesize", "524288", 0);
            av_dict_set(&options, "analyzeduration", "2000000", 0);
            av_dict_set(&options, "max_analyze_duration", "2000000", 0);
        }
        // 本地清单的分片只接受直连，临时摘掉进程里的代理环境变量。
        if (kind.localPlaylist)
            suspendProxyEnvironment();
    }
    if (kind.localStream) {
        av_dict_set(&options, "rw_timeout", "60000000", 0);
        av_dict_set(&options, "probesize", "524288", 0);
        av_dict_set(&options, "analyzeduration", "1000000", 0);
    } else if (kind.network) {
        av_dict_set(&options, "reconnect", "1", 0);
        av_dict_set(&options, "reconnect_streamed", "1", 0);
        av_dict_set(&options, "reconnect_delay_max", "4", 0);
        av_dict_set(&options, "rw_timeout", "15000000", 0);
        // 国内视频站的 CDN 只认浏览器 UA，直连 m3u8 时用自定义 UA 会被判为非法客户端。
        av_dict_set(&options, "user_agent",
                    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
                    "(KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36",
                    0);
        // 境外站点的 CDN 地址和解析时的出口 IP 绑定，必须走同一个代理。
        if (!g_httpProxy.isEmpty()) {
            av_dict_set(&options, "http_proxy", g_httpProxy.toUtf8().constData(), 0);
            // 经代理访问 googlevideo 时，Windows schannel 会去在线校验证书吊销，
            // 而吊销服务器在墙外不可达（0x80092013），握手直接失败。
            // 只对 YouTube 相关域名放开，国内站点仍保持完整校验。
            const QString host = QUrl(path).host().toLower();
            if (host.contains(QStringLiteral("googlevideo.com")) ||
                host.contains(QStringLiteral("youtube.com")) ||
                host.contains(QStringLiteral("ytimg.com")))
                av_dict_set(&options, "tls_verify", "0", 0);
        }
    }

    AVFormatContext* fmt = nullptr;
    if (cancel) {
        // 预分配上下文才能挂上中断回调：取消后 avformat_open_input /
        // avformat_find_stream_info 里的阻塞网络读写会尽快返回。
        fmt = avformat_alloc_context();
        if (!fmt) {
            av_dict_free(&options);
            if (error)
                *error = "无法分配媒体上下文";
            return nullptr;
        }
        fmt->interrupt_callback.callback = &interruptCallback;
        fmt->interrupt_callback.opaque = const_cast<std::atomic<bool>*>(cancel);
    }

    int ret = avformat_open_input(&fmt, utf8Path.constData(), nullptr, &options);
    av_dict_free(&options);
    if (ret < 0) {
        if (error)
            *error = "无法打开媒体: " + FFmpegUtils::errorString(ret);
        return nullptr;
    }

    ret = avformat_find_stream_info(fmt, nullptr);
    if (ret < 0) {
        if (error)
            *error = "无法读取媒体信息: " + FFmpegUtils::errorString(ret);
        avformat_close_input(&fmt);
        return nullptr;
    }
    return fmt;
}

bool Demuxer::adoptInput(AVFormatContext* fmt, const QString& path, std::string* error)
{
    if (!fmt)
        return false;
    if (m_fmt)
        close();

    const PathKind kind = analyzePath(path);
    m_fmt = fmt;
    m_path = path;
    m_hlsSource = kind.hls;
    m_transientRetries = 0;
    // 打开阶段的中断回调属于后台线程；接管后改指向本对象自己的标志，
    // 播放期停止 / 析构时可中断阻塞中的网络读，也避免悬空指针。
    m_ioCancel.store(false);
    m_fmt->interrupt_callback.callback = &interruptCallback;
    m_fmt->interrupt_callback.opaque = &m_ioCancel;

    m_videoIndex = av_find_best_stream(m_fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    const int bestAudio = av_find_best_stream(m_fmt, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);

    m_audioIndices.clear();
    m_subtitleIndices.clear();
    for (unsigned int i = 0; i < m_fmt->nb_streams; ++i) {
        AVStream* stream = m_fmt->streams[i];
        if (!stream || !stream->codecpar)
            continue;
        if (stream->codecpar->codec_type == AVMEDIA_TYPE_AUDIO)
            m_audioIndices.push_back(static_cast<int>(i));
        else if (stream->codecpar->codec_type == AVMEDIA_TYPE_SUBTITLE)
            m_subtitleIndices.push_back(static_cast<int>(i));
    }

    m_audioIndex.store(bestAudio);
    if (m_audioIndex.load() < 0 && !m_audioIndices.empty())
        m_audioIndex.store(m_audioIndices.front());

    if (m_videoIndex < 0 && m_audioIndex.load() < 0) {
        if (error)
            *error = "文件中没有可播放的音视频流";
        avformat_close_input(&m_fmt);
        m_path.clear();
        return false;
    }

    m_duration = 0.0;
    if (m_fmt->duration != AV_NOPTS_VALUE && m_fmt->duration > 0) {
        m_duration = static_cast<double>(m_fmt->duration) / AV_TIME_BASE;
    } else {
        for (unsigned int i = 0; i < m_fmt->nb_streams; ++i) {
            const double d = FFmpegUtils::streamDuration(m_fmt, m_fmt->streams[i]);
            m_duration = std::max(m_duration, d);
        }
    }
    if (!std::isfinite(m_duration) || m_duration < 0.0)
        m_duration = 0.0;

    m_fps = 0.0;
    if (AVStream* video = videoStream()) {
        const AVRational rate = av_guess_frame_rate(m_fmt, video, nullptr);
        if (rate.num > 0 && rate.den > 0)
            m_fps = av_q2d(rate);
    }

    m_videoQueue = std::make_unique<PacketQueue>(m_videoQueueLimit);
    m_audioQueue = std::make_unique<PacketQueue>(512);

    m_eof.store(false);
    m_seekPending.store(false);
    m_videoEnabled.store(true);
    m_audioEnabled.store(true);

    return true;
}

void Demuxer::closeInput(AVFormatContext*& fmt)
{
    if (fmt)
        avformat_close_input(&fmt);
}

bool Demuxer::isSeekable() const
{
    if (!m_fmt || m_duration <= 0.0)
        return false;
    return (m_fmt->ctx_flags & AVFMTCTX_UNSEEKABLE) == 0;
}

void Demuxer::close()
{
    stop();

    if (m_fmt) {
        avformat_close_input(&m_fmt);
        m_fmt = nullptr;
    }
    m_videoQueue.reset();
    m_audioQueue.reset();
    m_videoIndex = -1;
    m_audioIndex.store(-1);
    m_audioIndices.clear();
    m_subtitleIndices.clear();
    m_duration = 0.0;
    m_fps = 0.0;
    m_path.clear();
    m_eof.store(false);
    m_seekPending.store(false);
    restoreProxyEnvironment();
}

void Demuxer::start()
{
    if (!m_fmt || m_running.load())
        return;

    m_ioCancel.store(false);

    if (m_videoQueue)
        m_videoQueue->reset();
    if (m_audioQueue)
        m_audioQueue->reset();

    m_running.store(true);
    m_eof.store(false);
    m_thread = std::thread(&Demuxer::readLoop, this);
}

void Demuxer::stop()
{
    const bool wasRunning = m_running.exchange(false);
    // 中断可能正阻塞在网络读上的读线程，否则 join 要等 rw_timeout。
    m_ioCancel.store(true);

    if (!wasRunning) {
        if (m_videoQueue)
            m_videoQueue->abort();
        if (m_audioQueue)
            m_audioQueue->abort();
        if (m_thread.joinable())
            m_thread.join();
        return;
    }

    {
        std::lock_guard<std::mutex> lock(m_waitMutex);
        m_waitCv.notify_all();
    }
    if (m_videoQueue)
        m_videoQueue->abort();
    if (m_audioQueue)
        m_audioQueue->abort();

    if (m_thread.joinable())
        m_thread.join();
}

void Demuxer::readLoop()
{
    while (m_running.load()) {
        if (m_seekPending.exchange(false)) {
            const double target = m_seekTarget.load();
            std::lock_guard<std::mutex> lock(m_readMutex);
            doSeekLocked(target);
            continue;
        }

        if (m_eof.load()) {
            std::unique_lock<std::mutex> lock(m_waitMutex);
            m_waitCv.wait_for(lock, std::chrono::milliseconds(100), [this] {
                return !m_running.load() || m_seekPending.load();
            });
            continue;
        }

        AVPacket* pkt = av_packet_alloc();
        if (!pkt)
            break;

        int ret = 0;
        {
            std::lock_guard<std::mutex> lock(m_readMutex);
            ret = av_read_frame(m_fmt, pkt);
        }

        if (ret < 0) {
            av_packet_free(&pkt);
            if (!m_running.load())
                break;
            // HLS 的分片请求可能因为 CDN 跳转、抖动而失败，av_read_frame 会
            // 返回 EIO 之类的错误。直接当 EOF 会让播放提前停住，这里重试几次；
            // 连续失败太多次才认定播放结束。
            if (m_hlsSource && ret != AVERROR_EOF && m_transientRetries < 40) {
                ++m_transientRetries;
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                continue;
            }
            // AVERROR_EOF / EIO / invalid data: treat as end of stream so the
            // playback engine can drain and finish gracefully.
            m_eof.store(true);
            pushEos();
            continue;
        }
        m_transientRetries = 0;

        const int streamIndex = pkt->stream_index;
        if (streamIndex == m_videoIndex && m_videoQueue && m_videoEnabled.load()) {
            if (!m_videoQueue->push(pkt, m_videoQueue->serial()))
                break;
        } else if (streamIndex == m_audioIndex.load() && m_audioQueue &&
                   m_audioEnabled.load()) {
            if (!m_audioQueue->push(pkt, m_audioQueue->serial()))
                break;
        } else {
            av_packet_free(&pkt);
        }
    }
}

void Demuxer::pushEos()
{
    if (m_videoQueue && m_videoIndex >= 0 && m_videoEnabled.load())
        m_videoQueue->push(nullptr, m_videoQueue->serial());
    if (m_audioQueue && m_audioIndex.load() >= 0 && m_audioEnabled.load())
        m_audioQueue->push(nullptr, m_audioQueue->serial());
}

void Demuxer::requestSeek(double seconds)
{
    if (!m_fmt)
        return;
    m_seekTarget.store(std::max(0.0, std::min(seconds, m_duration > 0.0 ? m_duration : seconds)));
    m_seekPending.store(true);

    // Bump the queue serial immediately so decoders drop any packets that were
    // already in flight before the reading thread performs the actual seek.
    if (m_videoQueue)
        m_videoQueue->flush();
    if (m_audioQueue)
        m_audioQueue->flush();

    {
        std::lock_guard<std::mutex> lock(m_waitMutex);
        m_waitCv.notify_all();
    }
    if (!m_running.load())
        seekImmediate(m_seekTarget.load());
}

void Demuxer::seekImmediate(double seconds)
{
    if (!m_fmt)
        return;
    std::lock_guard<std::mutex> lock(m_readMutex);
    doSeekLocked(std::max(0.0, seconds));
    m_seekPending.store(false);
}

void Demuxer::doSeekLocked(double seconds)
{
    if (!m_fmt)
        return;

    int64_t timestamp = static_cast<int64_t>(seconds * AV_TIME_BASE);
    int ret = avformat_seek_file(m_fmt, -1, INT64_MIN, timestamp, INT64_MAX,
                                 AVSEEK_FLAG_BACKWARD);
    if (ret < 0) {
        ret = avformat_seek_file(m_fmt, -1, 0, timestamp,
                                 m_duration > 0.0
                                     ? static_cast<int64_t>(m_duration * AV_TIME_BASE)
                                     : INT64_MAX,
                                 0);
    }
    (void)ret;

    m_eof.store(false);
    if (m_videoQueue)
        m_videoQueue->flush();
    if (m_audioQueue)
        m_audioQueue->flush();
}

void Demuxer::setAudioStream(int streamIndex)
{
    if (!m_fmt)
        return;
    if (std::find(m_audioIndices.begin(), m_audioIndices.end(), streamIndex) ==
        m_audioIndices.end()) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_readMutex);
        m_audioIndex.store(streamIndex);
        if (m_audioQueue)
            m_audioQueue->flush();
    }
}

void Demuxer::setVideoEnabled(bool enabled)
{
    std::lock_guard<std::mutex> lock(m_readMutex);
    m_videoEnabled.store(enabled);
    if (!enabled && m_videoQueue)
        m_videoQueue->flush();
}

void Demuxer::setAudioEnabled(bool enabled)
{
    std::lock_guard<std::mutex> lock(m_readMutex);
    m_audioEnabled.store(enabled);
    if (!enabled && m_audioQueue)
        m_audioQueue->flush();
}

void Demuxer::setVideoQueueLimit(size_t packets)
{
    m_videoQueueLimit = std::max<size_t>(16, packets);
    if (m_videoQueue)
        m_videoQueue->setMax(m_videoQueueLimit);
}

AVStream* Demuxer::streamAt(int index) const{
    if (!m_fmt || index < 0 || static_cast<unsigned int>(index) >= m_fmt->nb_streams)
        return nullptr;
    return m_fmt->streams[index];
}

AVStream* Demuxer::videoStream() const
{
    return streamAt(m_videoIndex);
}

AVStream* Demuxer::audioStream(int index) const
{
    return streamAt(index);
}

int Demuxer::width() const
{
    AVStream* stream = videoStream();
    return stream && stream->codecpar ? stream->codecpar->width : 0;
}

int Demuxer::height() const
{
    AVStream* stream = videoStream();
    return stream && stream->codecpar ? stream->codecpar->height : 0;
}
