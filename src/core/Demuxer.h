#pragma once

#include "core/PacketQueue.h"

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <QString>

extern "C" {
#include <libavformat/avformat.h>
}

// Demuxer owns an AVFormatContext and a reading thread.  It pushes packets of
// the selected video / audio streams into bounded packet queues.
class Demuxer {
public:
    Demuxer();
    ~Demuxer();

    bool open(const QString& path, std::string* error);
    void close();

    // 网络输入（http/https）的打开与探测会阻塞若干秒到几十秒，不能放在 UI
    // 线程。这里把阻塞部分拆成两步：后台线程调用 openInputBlocking() 得到
    // AVFormatContext（cancel 置位时通过 FFmpeg 中断回调尽快退出），再由
    // 主线程调用 adoptInput() 接管并建立播放队列。
    static AVFormatContext* openInputBlocking(const QString& path,
                                              const std::atomic<bool>* cancel,
                                              std::string* error);
    bool adoptInput(AVFormatContext* fmt, const QString& path,
                    std::string* error);
    static void closeInput(AVFormatContext*& fmt);

    // 网络地址需要走的 HTTP 代理（如 http://127.0.0.1:7890）。
    // YouTube 的 CDN 地址带出口 IP 签名，必须与解析时用同一个代理，否则 5xx。
    static void setHttpProxy(const QString& proxy);

    void start();
    void stop();

    bool isOpen() const { return m_fmt != nullptr; }
    bool isRunning() const { return m_running.load(); }
    bool isEof() const { return m_eof.load(); }
    // 网络直链 / 公开 HLS 在时长未知（直播）或容器声明不可 seek 时返回 false，
    // 用于禁用进度条，避免无效 seek。
    bool isSeekable() const;

    AVFormatContext* formatContext() const { return m_fmt; }
    AVStream* videoStream() const;
    AVStream* audioStream(int index) const;
    AVStream* streamAt(int index) const;

    int videoStreamIndex() const { return m_videoIndex; }
    int audioStreamIndex() const { return m_audioIndex.load(); }
    const std::vector<int>& audioStreamIndices() const { return m_audioIndices; }
    const std::vector<int>& subtitleStreamIndices() const { return m_subtitleIndices; }

    bool hasVideo() const { return m_videoIndex >= 0; }
    bool hasAudio() const { return m_audioIndex.load() >= 0; }

    double duration() const { return m_duration; }
    double fps() const { return m_fps; }
    int width() const;
    int height() const;

    PacketQueue* videoQueue() const { return m_videoQueue.get(); }
    PacketQueue* audioQueue() const { return m_audioQueue.get(); }

    // Asynchronous seek request (processed by the reading thread).
    void requestSeek(double seconds);
    // Blocking seek, must be called before start() or while stopped.
    void seekImmediate(double seconds);

    // Switches the audio stream; flushes pending audio packets.
    void setAudioStream(int streamIndex);

    // Allows disabling packet delivery for a stream whose decoder failed to
    // start, so the queues cannot fill up and stall playback.
    void setVideoEnabled(bool enabled);
    void setAudioEnabled(bool enabled);

    // 低内存模式：收窄视频包队列上限，减少解封装侧缓存。
    void setVideoQueueLimit(size_t packets);
    size_t videoQueueLimit() const { return m_videoQueueLimit; }

    const QString& path() const { return m_path; }

private:
    void readLoop();
    void doSeekLocked(double seconds);
    void pushEos();

    AVFormatContext* m_fmt = nullptr;
    QString m_path;

    std::unique_ptr<PacketQueue> m_videoQueue;
    std::unique_ptr<PacketQueue> m_audioQueue;
    size_t m_videoQueueLimit = 384;

    int m_videoIndex = -1;
    std::atomic<int> m_audioIndex{-1};
    std::vector<int> m_audioIndices;
    std::vector<int> m_subtitleIndices;

    double m_duration = 0.0;
    double m_fps = 0.0;

    std::thread m_thread;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_eof{false};
    std::mutex m_readMutex;      // guards av_read_frame / seek / stream switch
    std::mutex m_waitMutex;
    std::condition_variable m_waitCv;

    std::atomic<bool> m_seekPending{false};
    std::atomic<double> m_seekTarget{0.0};
    std::atomic<bool> m_videoEnabled{true};
    std::atomic<bool> m_audioEnabled{true};
    // 本地 HLS 清单：分片层面的偶发错误可以重试，不能立刻当作播放结束。
    bool m_hlsSource = false;
    int m_transientRetries = 0;
    // 停止播放时通过 FFmpeg 中断回调唤醒阻塞在网络读上的读线程，
    // 避免切换视频 / 退出时卡在 rw_timeout 上。
    std::atomic<bool> m_ioCancel{false};
};
