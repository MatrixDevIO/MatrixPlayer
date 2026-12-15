#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <windows.h>
#include <psapi.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
}

static size_t peakRssMb()
{
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)))
        return static_cast<size_t>(pmc.PeakWorkingSetSize) / (1024 * 1024);
    return 0;
}

int main(int argc, char** argv)
{
    if (argc < 3) { std::printf("usage: probe <file> <mode 0=old 1=new>\n"); return 2; }
    const char* file = argv[1];
    const int mode = std::atoi(argv[2]);

    AVFormatContext* fmt = nullptr;
    if (avformat_open_input(&fmt, file, nullptr, nullptr) < 0) { std::printf("open fail\n"); return 1; }
    avformat_find_stream_info(fmt, nullptr);

    int vs = -1;
    for (unsigned i = 0; i < fmt->nb_streams; ++i)
        if (fmt->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) { vs = i; break; }
    if (vs < 0) { std::printf("no video\n"); return 1; }

    const AVCodec* codec = avcodec_find_decoder(fmt->streams[vs]->codecpar->codec_id);
    AVCodecContext* ctx = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(ctx, fmt->streams[vs]->codecpar);

    if (mode == 0) {
        ctx->thread_count = 0;                       // 旧行为：按核数自动
    } else {
        const bool sliceCapable = (codec->capabilities & AV_CODEC_CAP_SLICE_THREADS) != 0;
        ctx->thread_count = sliceCapable ? 6 : 2;
        if (sliceCapable)
            ctx->thread_type = FF_THREAD_SLICE;
    }

    if (avcodec_open2(ctx, codec, nullptr) < 0) { std::printf("open codec fail\n"); return 1; }
    std::printf("mode=%d sliceCapable=%d thread_count=%d active_thread_type=%d (FRAME=1 SLICE=2)\n",
                mode, (codec->capabilities & AV_CODEC_CAP_SLICE_THREADS) ? 1 : 0,
                ctx->thread_count, ctx->active_thread_type);

    AVPacket* pkt = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    int decoded = 0;
    while (av_read_frame(fmt, pkt) >= 0) {
        if (pkt->stream_index == vs) {
            avcodec_send_packet(ctx, pkt);
            while (avcodec_receive_frame(ctx, frame) >= 0) { ++decoded; av_frame_unref(frame); }
        }
        av_packet_unref(pkt);
    }
    avcodec_send_packet(ctx, nullptr);
    while (avcodec_receive_frame(ctx, frame) >= 0) { ++decoded; av_frame_unref(frame); }

    std::printf("decoded=%d peakRSS=%zuMB\n", decoded, peakRssMb());
    av_frame_free(&frame); av_packet_free(&pkt);
    avcodec_free_context(&ctx); avformat_close_input(&fmt);
    return 0;
}
