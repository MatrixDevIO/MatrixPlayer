#pragma once

extern "C" {
#include <libavcodec/avcodec.h>
}

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>

struct Packet {
    AVPacket* pkt = nullptr;  // nullptr marks end-of-stream
    int serial = 0;
};

// Thread-safe bounded packet queue shared between the demuxer thread and a
// decoder thread.  flush() bumps the serial number so decoders know that they
// have to reset their internal state (seek).
class PacketQueue {
public:
    explicit PacketQueue(size_t maxCount = 512)
        : m_max(maxCount) {}

    ~PacketQueue()
    {
        abort();
        clear();
    }

    bool push(AVPacket* pkt, int serial)
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_notFull.wait(lock, [this] { return m_abort || m_queue.size() < m_max; });
        if (m_abort) {
            if (pkt)
                av_packet_free(&pkt);
            return false;
        }
        Packet p;
        p.pkt = pkt;
        p.serial = serial;
        m_queue.push_back(p);
        m_count.store(m_queue.size());
        m_notEmpty.notify_one();
        return true;
    }

    bool pop(Packet& out)
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_notEmpty.wait(lock, [this] { return m_abort || !m_queue.empty(); });
        if (m_queue.empty())
            return false;
        out = m_queue.front();
        m_queue.pop_front();
        m_count.store(m_queue.size());
        m_notFull.notify_one();
        return true;
    }

    void flush()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        clearLocked();
        ++m_serial;
        m_notFull.notify_all();
    }

    void abort()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_abort = true;
        m_notFull.notify_all();
        m_notEmpty.notify_all();
    }

    void reset()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        clearLocked();
        m_abort = false;
        m_serial.store(0);
    }

    void clear()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        clearLocked();
    }

    // 调整队列上限（低内存模式用）。上限变小后已入队的包继续保留，
    // 只是不再接收新的，直到消费掉。
    void setMax(size_t maxCount)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_max = std::max<size_t>(1, maxCount);
    }

    int serial() const { return m_serial.load(); }
    bool isAborted() const { return m_abort; }
    size_t size() const { return m_count.load(); }
    bool isEmpty() const { return m_count.load() == 0; }

private:
    void clearLocked()
    {
        for (auto& p : m_queue) {
            if (p.pkt)
                av_packet_free(&p.pkt);
        }
        m_queue.clear();
        m_count.store(0);
    }

    mutable std::mutex m_mutex;
    std::condition_variable m_notFull;
    std::condition_variable m_notEmpty;
    std::deque<Packet> m_queue;
    std::atomic<size_t> m_count{0};
    size_t m_max = 512;
    std::atomic<int> m_serial{0};
    bool m_abort = false;
};
