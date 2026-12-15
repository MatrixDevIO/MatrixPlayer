#include "core/VideoDecoder.h"

#include "core/FFmpegUtils.h"
#include "core/PacketQueue.h"

#include <algorithm>
#include <cmath>

extern "C" {
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
}

namespace {

bool isHardwareFormat(AVPixelFormat format)
{
    switch (format) {
    case AV_PIX_FMT_D3D11:
    case AV_PIX_FMT_VAAPI:
    case AV_PIX_FMT_VIDEOTOOLBOX:
    case AV_PIX_FMT_VULKAN:
    case AV_PIX_FMT_CUDA:
        return true;
    default:
        return false;
    }
}

} // namespace

VideoDecoder::VideoDecoder() = default;

VideoDecoder::~VideoDecoder()
{
    stop();
    freeScaler();
}

bool VideoDecoder::start(AVCodecParameters* parameters, AVRational timeBase,
                         PacketQueue* packetQueue, VideoFrameQueue* frameQueue,
                         double fallbackFps, bool hardware, int maxThreads,
                         int maxDimension, std::string* error)
{
    stop();

    m_queue = packetQueue;
    m_frames = frameQueue;
    m_tb = timeBase;
    m_fallbackFps = fallbackFps > 1.0 && fallbackFps < 240.0 ? fallbackFps : 30.0;
    m_maxThreads = maxThreads;
    m_maxDimension = maxDimension;
    m_lastPts = 0.0;
    m_serial = m_queue ? m_queue->serial() : 0;
    m_errorCount = 0;
    m_eos.store(false);

    if (!m_decoder.open(parameters, timeBase, hardware, maxThreads, error))
        return false;

    m_running.store(true);
    m_thread = std::thread(&VideoDecoder::decodeLoop, this);
    return true;
}

void VideoDecoder::stop()
{
    m_running.store(false);
    if (m_queue)
        m_queue->abort();
    if (m_frames)
        m_frames->abortPush();

    if (m_thread.joinable())
        m_thread.join();

    if (m_frames)
        m_frames->clearAbortPush();

    m_decoder.close();
    m_queue = nullptr;
    m_frames = nullptr;
    m_eos.store(false);
}

void VideoDecoder::decodeLoop()
{
    AVFrame* frame = av_frame_alloc();
    AVFrame* swFrame = av_frame_alloc();
    if (!frame || !swFrame) {
        av_frame_free(&frame);
        av_frame_free(&swFrame);
        return;
    }

    while (m_running.load()) {
        Packet packet;
        if (!m_queue || !m_queue->pop(packet))
            break;

        if (!packet.pkt) {
            // End of stream: drain the decoder but stay alive so a seek can
            // revive playback.
            m_decoder.sendPacket(nullptr);
            drainFrames();
            m_eos.store(true);
            continue;
        }

        if (packet.serial != m_serial) {
            m_serial = packet.serial;
            m_eos.store(false);
            m_errorCount = 0;
            m_decoder.flush();
        }

        if (!m_decoder.isOpen()) {
            av_packet_free(&packet.pkt);
            continue;
        }

        int ret = m_decoder.sendPacket(packet.pkt);
        av_packet_free(&packet.pkt);

        if (ret == AVERROR(EAGAIN)) {
            drainFrames();
            // Packet was not consumed; it is lost.  This should be rare for
            // video since we drain after every packet.
        } else if (ret < 0) {
            ++m_errorCount;
            if (m_decoder.isHardware() && m_errorCount >= 3) {
                std::string error;
                if (m_decoder.reopenSoftware(&error)) {
                    m_decoder.flush();
                    m_errorCount = 0;
                }
            }
            continue;
        }

        drainFrames();
    }

    av_frame_free(&frame);
    av_frame_free(&swFrame);
}

void VideoDecoder::drainFrames()
{
    AVFrame* decoded = av_frame_alloc();
    if (!decoded)
        return;

    while (m_running.load()) {
        const int ret = m_decoder.receiveFrame(decoded);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            av_frame_unref(decoded);
            break;
        }
        if (ret < 0) {
            ++m_errorCount;
            av_frame_unref(decoded);
            break;
        }
        processFrame(decoded);
        av_frame_unref(decoded);
    }
    av_frame_free(&decoded);
}

void VideoDecoder::processFrame(AVFrame* frame)
{
    if (!frame || frame->width <= 0 || frame->height <= 0)
        return;

    AVFrame* source = frame;
    AVFrame* swFrame = nullptr;

    const AVPixelFormat format = static_cast<AVPixelFormat>(frame->format);
    if (isHardwareFormat(format)) {
        swFrame = av_frame_alloc();
        if (!swFrame)
            return;
        const int ret = av_hwframe_transfer_data(swFrame, frame, 0);
        if (ret < 0) {
            av_frame_free(&swFrame);
            ++m_errorCount;
            if (m_decoder.isHardware() && m_errorCount >= 3) {
                std::string error;
                if (m_decoder.reopenSoftware(&error)) {
                    m_decoder.flush();
                    m_errorCount = 0;
                }
            }
            return;
        }
        source = swFrame;
    }

    const int width = source->width;
    const int height = source->height;
    const AVPixelFormat srcFormat = static_cast<AVPixelFormat>(source->format);
    if (width <= 0 || height <= 0 || srcFormat == AV_PIX_FMT_NONE) {
        av_frame_free(&swFrame);
        return;
    }

    // 低内存模式：把输出帧缩到长边不超过上限，4K 的全尺寸 RGBA（33MB/帧）
    // 变成 1080p 的 8.3MB/帧，队列里几帧帧缓冲的差距就是上百 MB。
    int outWidth = width;
    int outHeight = height;
    if (m_maxDimension > 0 && (width > m_maxDimension || height > m_maxDimension)) {
        const double scale = static_cast<double>(m_maxDimension) /
                             static_cast<double>(std::max(width, height));
        outWidth = std::max(2, static_cast<int>(std::lround(width * scale)) & ~1);
        outHeight = std::max(2, static_cast<int>(std::lround(height * scale)) & ~1);
    }

    resetScaler(width, height, srcFormat, outWidth, outHeight);
    if (!m_sws) {
        av_frame_free(&swFrame);
        return;
    }

    QImage image(outWidth, outHeight, QImage::Format_RGBA8888);
    if (image.isNull()) {
        av_frame_free(&swFrame);
        return;
    }

    uint8_t* dstData[4] = {image.bits(), nullptr, nullptr, nullptr};
    int dstLines[4] = {static_cast<int>(image.bytesPerLine()), 0, 0, 0};
    sws_scale(m_sws, source->data, source->linesize, 0, height, dstData, dstLines);

    int64_t rawPts = frame->best_effort_timestamp;
    if (rawPts == AV_NOPTS_VALUE)
        rawPts = frame->pts;

    double pts = m_lastPts;
    if (rawPts != AV_NOPTS_VALUE && m_tb.den > 0) {
        pts = static_cast<double>(rawPts) * av_q2d(m_tb);
    }

    double duration = 0.0;
    if (frame->duration > 0 && m_tb.den > 0)
        duration = static_cast<double>(frame->duration) * av_q2d(m_tb);
    if (duration <= 0.0)
        duration = 1.0 / m_fallbackFps;

    if (pts < 0.0)
        pts = 0.0;
    m_lastPts = pts;

    double aspect = 1.0;
    if (frame->sample_aspect_ratio.num > 0 && frame->sample_aspect_ratio.den > 0) {
        const double sar = av_q2d(frame->sample_aspect_ratio);
        if (sar > 0.1 && sar < 10.0)
            aspect = static_cast<double>(width) * sar / static_cast<double>(height);
        else
            aspect = static_cast<double>(width) / static_cast<double>(height);
    } else {
        aspect = static_cast<double>(width) / static_cast<double>(height);
    }

    auto output = std::make_shared<VideoFrame>();
    output->image = image;
    output->pts = pts;
    output->duration = duration;
    output->aspect = aspect;
    output->serial = m_serial;

    if (m_frames && !m_frames->push(output)) {
        // Queue aborted (stop / seek wake-up).
    }

    av_frame_free(&swFrame);
}

void VideoDecoder::resetScaler(int width, int height, AVPixelFormat format,
                              int outWidth, int outHeight)
{
    if (m_sws && m_swsWidth == width && m_swsHeight == height && m_swsFormat == format &&
        m_swsOutWidth == outWidth && m_swsOutHeight == outHeight)
        return;

    freeScaler();
    m_sws = sws_getContext(width, height, format, outWidth, outHeight, AV_PIX_FMT_RGBA,
                           SWS_BILINEAR, nullptr, nullptr, nullptr);
    m_swsWidth = width;
    m_swsHeight = height;
    m_swsFormat = format;
    m_swsOutWidth = outWidth;
    m_swsOutHeight = outHeight;
}

void VideoDecoder::freeScaler()
{
    if (m_sws) {
        sws_freeContext(m_sws);
        m_sws = nullptr;
    }
    m_swsWidth = 0;
    m_swsHeight = 0;
    m_swsFormat = AV_PIX_FMT_NONE;
    m_swsOutWidth = 0;
    m_swsOutHeight = 0;
}
