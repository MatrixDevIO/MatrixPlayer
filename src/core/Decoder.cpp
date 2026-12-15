#include "core/Decoder.h"

#include "core/FFmpegUtils.h"

#include <algorithm>
#include <vector>

extern "C" {
#include <libavutil/cpu.h>
#include <libavutil/hwcontext.h>
#include <libavutil/pixfmt.h>
}

namespace {

AVPixelFormat pickPixelFormat(AVCodecContext* ctx, const AVPixelFormat* formats)
{
    if (ctx->hw_device_ctx) {
        for (const AVPixelFormat* p = formats; *p != AV_PIX_FMT_NONE; ++p) {
            switch (*p) {
            case AV_PIX_FMT_D3D11:
            case AV_PIX_FMT_VAAPI:
            case AV_PIX_FMT_VIDEOTOOLBOX:
            case AV_PIX_FMT_VULKAN:
                return *p;
            default:
                break;
            }
        }
    }
    return formats[0];
}

// 按分辨率和解码方式挑解码线程数。
//
// FFmpeg 的 thread_count = 0 表示「按 CPU 核数自动」，本机 16 核就是 16 个线程。
// 帧级多线程（FF_THREAD_FRAME）下，每个线程都要保留一份全尺寸的解码帧缓冲，
// 4K 视频在 16 线程下光帧缓冲就接近 450MB（实测），内存随核数线性膨胀。
//
// 切片线程（FF_THREAD_SLICE）把一帧拆给多个线程，不复制帧缓冲，内存占用与线程数
// 基本无关（实测 4K 切片 4 线程约 71MB，帧级 16 线程约 454MB），所以优先用切片线程，
// 只在编解码器不支持时才退回帧级多线程并相应收紧线程数。
int chooseDecoderThreads(int width, int height, bool sliceThreading)
{
    const int cores = std::max(1, av_cpu_count());
    const long long pixels = static_cast<long long>(width) * height;

    if (sliceThreading) {
        // 内存不吃线程数，4K 软解本身很吃 CPU，留 6 个线程够用。
        return std::min(cores, pixels >= 3840LL * 2160LL ? 6 : 4);
    }

    // 帧级多线程：帧缓冲随线程数线性增长，必须按分辨率收紧。
    if (pixels >= 3840LL * 2160LL)
        return std::min(cores, 2);
    if (pixels >= 2560LL * 1440LL)
        return std::min(cores, 3);
    return std::min(cores, 4);
}

struct HwCandidate {
    AVHWDeviceType type;
    const char* device;
};

std::vector<HwCandidate> hwCandidates()
{
    std::vector<HwCandidate> list;
#if defined(_WIN32)
    list.push_back({AV_HWDEVICE_TYPE_D3D11VA, nullptr});
    list.push_back({AV_HWDEVICE_TYPE_DXVA2, nullptr});
#elif defined(__APPLE__)
    list.push_back({AV_HWDEVICE_TYPE_VIDEOTOOLBOX, nullptr});
#else
    list.push_back({AV_HWDEVICE_TYPE_VAAPI, "/dev/dri/renderD128"});
    list.push_back({AV_HWDEVICE_TYPE_VAAPI, nullptr});
#endif
    return list;
}

} // namespace

Decoder::Decoder() = default;

Decoder::~Decoder()
{
    close();
}

bool Decoder::open(AVCodecParameters* parameters, AVRational timeBase, bool hwPreferred,
                   int maxThreads, std::string* error)
{
    close();
    if (!parameters) {
        if (error)
            *error = "无效的编解码参数";
        return false;
    }

    m_codecPar = avcodec_parameters_alloc();
    if (!m_codecPar) {
        if (error)
            *error = "内存分配失败";
        return false;
    }
    if (avcodec_parameters_copy(m_codecPar, parameters) < 0) {
        if (error)
            *error = "复制编解码参数失败";
        close();
        return false;
    }

    m_tb = timeBase;
    m_isVideo = parameters->codec_type == AVMEDIA_TYPE_VIDEO;

    const bool wantHardware = hwPreferred && m_isVideo;
    if (openInternal(wantHardware, maxThreads, error))
        return true;

    // Hardware path failed: retry in software.
    if (wantHardware) {
        closeContext();
        if (openInternal(false, maxThreads, error))
            return true;
    }

    close();
    return false;
}

bool Decoder::openInternal(bool hardware, int maxThreads, std::string* error)
{
    const AVCodec* codec = avcodec_find_decoder(m_codecPar->codec_id);
    if (!codec) {
        if (error)
            *error = "不支持的编码格式: " + FFmpegUtils::errorString(AVERROR_DECODER_NOT_FOUND);
        return false;
    }

    m_ctx = avcodec_alloc_context3(codec);
    if (!m_ctx) {
        if (error)
            *error = "无法创建解码上下文";
        return false;
    }

    if (avcodec_parameters_to_context(m_ctx, m_codecPar) < 0) {
        if (error)
            *error = "初始化解码上下文失败";
        closeContext();
        return false;
    }

    m_ctx->pkt_timebase = m_tb;

    // 线程策略：限制线程数，并优先使用切片线程，避免帧级多线程把全尺寸解码帧缓冲
    // 按核数复制一份（这正是播放 4K 时内存占用动辄几百 MB 的主因）。
    const bool sliceCapable = (codec->capabilities & AV_CODEC_CAP_SLICE_THREADS) != 0;
    m_ctx->thread_count = chooseDecoderThreads(m_ctx->width, m_ctx->height, sliceCapable);
    // 低内存模式下再压一档：解码线程少一点，帧缓冲就少几份。
    if (maxThreads > 0)
        m_ctx->thread_count = std::min(m_ctx->thread_count, maxThreads);
    if (sliceCapable)
        m_ctx->thread_type = FF_THREAD_SLICE;

    m_hwActive = false;
    if (hardware) {
        std::string hwError;
        if (initHardware(&hwError)) {
            m_hwActive = true;
        }
    }

    int ret = avcodec_open2(m_ctx, codec, nullptr);
    if (ret < 0) {
        if (error)
            *error = "打开解码器失败: " + FFmpegUtils::errorString(ret);
        closeContext();
        return false;
    }
    return true;
}

bool Decoder::initHardware(std::string* error)
{
    for (const HwCandidate& candidate : hwCandidates()) {
        AVBufferRef* device = nullptr;
        int ret = av_hwdevice_ctx_create(&device, candidate.type, candidate.device, nullptr, 0);
        if (ret < 0) {
            if (error)
                *error = FFmpegUtils::errorString(ret);
            continue;
        }

        m_hwDevice = device;
        m_ctx->hw_device_ctx = av_buffer_ref(m_hwDevice);
        m_ctx->get_format = pickPixelFormat;
        return true;
    }
    return false;
}

bool Decoder::reopenSoftware(std::string* error)
{
    if (!m_codecPar) {
        if (error)
            *error = "解码器尚未初始化";
        return false;
    }
    closeContext();
    return openInternal(false, 0, error);
}

void Decoder::closeContext()
{
    if (m_ctx) {
        avcodec_free_context(&m_ctx);
        m_ctx = nullptr;
    }
    if (m_hwDevice) {
        av_buffer_unref(&m_hwDevice);
        m_hwDevice = nullptr;
    }
    m_hwActive = false;
}

void Decoder::close()
{
    closeContext();
    if (m_codecPar) {
        avcodec_parameters_free(&m_codecPar);
        m_codecPar = nullptr;
    }
}

bool Decoder::isHardware() const
{
    return m_hwActive && m_ctx && m_ctx->hw_device_ctx != nullptr;
}

void Decoder::flush()
{
    if (m_ctx)
        avcodec_flush_buffers(m_ctx);
}
