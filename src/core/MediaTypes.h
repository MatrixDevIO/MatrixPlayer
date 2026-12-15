#pragma once

#include <QImage>
#include <QString>
#include <QVector>
#include <QMetaType>

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>

struct VideoFrame {
    QImage image;
    double pts = 0.0;        // media time, seconds
    double duration = 0.0;   // media time, seconds
    double aspect = 1.0;     // display aspect (width / height)
    int serial = 0;          // demux serial, used to drop stale frames
};

// Bounded frame queue between the video decoding thread and the UI thread.
class VideoFrameQueue {
public:
    explicit VideoFrameQueue(size_t maxFrames = 6)
        : m_max(maxFrames) {}

    bool push(const std::shared_ptr<VideoFrame>& frame)
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_notFull.wait(lock, [this] { return m_abort || m_abortPush || m_queue.size() < m_max; });
        if (m_abort || m_abortPush)
            return false;
        m_queue.push_back(frame);
        m_notEmpty.notify_all();
        return true;
    }

    bool tryPop(std::shared_ptr<VideoFrame>& out)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_queue.empty())
            return false;
        out = m_queue.front();
        m_queue.pop_front();
        m_notFull.notify_all();
        return true;
    }

    bool tryPeek(std::shared_ptr<VideoFrame>& out) const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_queue.empty())
            return false;
        out = m_queue.front();
        return true;
    }

    void flush()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_queue.clear();
        m_notFull.notify_all();
    }

    // 调整队列深度：超过上限的旧帧直接丢弃。
    // 队列里放的是全尺寸 RGBA8888 帧，4K 一帧 33MB，深度从 6 降到 3 就是省下
    // 100MB 上下，所以深度要跟着分辨率走。
    void setMaxFrames(size_t max)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_max = std::max<size_t>(1, max);
        while (m_queue.size() > m_max)
            m_queue.pop_front();
        m_notFull.notify_all();
    }

    void abort()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_abort = true;
        m_abortPush = true;
        m_notFull.notify_all();
        m_notEmpty.notify_all();
    }

    void reset()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_abort = false;
        m_abortPush = false;
        m_queue.clear();
    }

    // Used by seek: wake up a producer blocked on a full queue but keep the
    // queue usable afterwards.
    void abortPush()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_abortPush = true;
        m_notFull.notify_all();
    }

    void clearAbortPush()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_abortPush = false;
    }

    size_t size() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_queue.size();
    }

    bool isEmpty() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_queue.empty();
    }

private:
    mutable std::mutex m_mutex;
    std::condition_variable m_notFull;
    std::condition_variable m_notEmpty;
    std::deque<std::shared_ptr<VideoFrame>> m_queue;
    size_t m_max = 6;
    bool m_abort = false;
    bool m_abortPush = false;
};

struct AudioTrackInfo {
    int streamIndex = -1;
    QString name;
    QString codec;
    QString language;
};

struct MediaInfo {
    QString path;
    QString title;
    qint64 durationMs = 0;
    int width = 0;
    int height = 0;
    double fps = 0.0;
    QString videoCodec;
    QString audioCodec;
    bool hasVideo = false;
    bool hasAudio = false;
    QVector<AudioTrackInfo> audioTracks;
};

Q_DECLARE_METATYPE(MediaInfo)
