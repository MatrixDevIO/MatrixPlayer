#pragma once

#include "core/MediaTypes.h"
#include "core/Decoder.h"

#include <atomic>
#include <string>
#include <thread>

extern "C" {
#include <libswscale/swscale.h>
}

class PacketQueue;

// Decodes video packets in a dedicated thread and converts frames to RGBA
// QImages which are handed to the render thread through a bounded queue.
class VideoDecoder {
public:
    VideoDecoder();
    ~VideoDecoder();

    // maxThreads <= 0 表示按分辨率自动决定；maxDimension > 0 时输出帧会被
    // 缩放到长边不超过该值（低内存模式用，避免 4K 的全尺寸 RGBA 帧）。
    bool start(AVCodecParameters* parameters, AVRational timeBase, PacketQueue* packetQueue,
               VideoFrameQueue* frameQueue, double fallbackFps, bool hardware,
               int maxThreads, int maxDimension, std::string* error);
    void setMaxDimension(int dimension) { m_maxDimension = dimension; }
    void stop();

    bool isRunning() const { return m_running.load(); }
    bool isEos() const { return m_eos.load(); }
    bool isHardware() const { return m_decoder.isHardware(); }

private:
    void decodeLoop();
    void drainFrames();
    void processFrame(AVFrame* frame);
    void resetScaler(int width, int height, AVPixelFormat format, int outWidth, int outHeight);
    void freeScaler();

    PacketQueue* m_queue = nullptr;
    VideoFrameQueue* m_frames = nullptr;
    Decoder m_decoder;
    AVRational m_tb{0, 1};
    double m_fallbackFps = 30.0;
    int m_maxThreads = 0;
    int m_maxDimension = 0;

    std::thread m_thread;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_eos{false};

    int m_serial = 0;
    double m_lastPts = 0.0;
    int m_errorCount = 0;

    SwsContext* m_sws = nullptr;
    int m_swsWidth = 0;
    int m_swsHeight = 0;
    int m_swsOutWidth = 0;
    int m_swsOutHeight = 0;
    AVPixelFormat m_swsFormat = AV_PIX_FMT_NONE;
};
