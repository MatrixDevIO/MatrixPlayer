#pragma once

#include <string>

extern "C" {
#include <libavcodec/avcodec.h>
}

// Thin wrapper around AVCodecContext with optional hardware acceleration.
// Hardware decoding is attempted first and transparently falls back to
// software when the device / codec combination is unavailable.
class Decoder {
public:
    Decoder();
    ~Decoder();

    // maxThreads <= 0 表示按分辨率自动决定（见 chooseDecoderThreads）。
    bool open(AVCodecParameters* parameters, AVRational timeBase, bool hwPreferred,
              int maxThreads, std::string* error);
    bool reopenSoftware(std::string* error);
    void close();

    bool isOpen() const { return m_ctx != nullptr; }
    bool isHardware() const;
    bool isVideo() const { return m_isVideo; }

    AVCodecContext* context() const { return m_ctx; }
    AVRational timeBase() const { return m_tb; }

    int sendPacket(const AVPacket* packet)
    {
        return m_ctx ? avcodec_send_packet(m_ctx, packet) : AVERROR(EINVAL);
    }
    int receiveFrame(AVFrame* frame)
    {
        return m_ctx ? avcodec_receive_frame(m_ctx, frame) : AVERROR(EINVAL);
    }
    void flush();

private:
    bool openInternal(bool hardware, int maxThreads, std::string* error);
    bool initHardware(std::string* error);
    void closeContext();

    AVCodecContext* m_ctx = nullptr;
    AVCodecParameters* m_codecPar = nullptr;
    AVBufferRef* m_hwDevice = nullptr;
    AVRational m_tb{0, 1};
    bool m_isVideo = false;
    bool m_hwActive = false;
};
