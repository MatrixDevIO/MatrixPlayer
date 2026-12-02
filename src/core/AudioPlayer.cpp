#include "core/AudioPlayer.h"

#include "core/FFmpegUtils.h"
#include "core/PacketQueue.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <vector>

extern "C" {
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libavutil/samplefmt.h>
}

AudioPlayer::AudioPlayer() = default;

AudioPlayer::~AudioPlayer()
{
    close();
    if (m_sdlInitialized) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        m_sdlInitialized = false;
    }
}

bool AudioPlayer::ensureDevice(std::string* error)
{
    if (m_device != 0)
        return true;

    if (SDL_WasInit(SDL_INIT_AUDIO) == 0) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
            if (error)
                *error = std::string("SDL 音频初始化失败: ") + SDL_GetError();
            return false;
        }
        m_sdlInitialized = true;
    }

    SDL_AudioSpec desired{};
    SDL_AudioSpec obtained{};
    desired.freq = 48000;
    desired.format = AUDIO_F32SYS;
    desired.channels = 2;
    desired.samples = 1024;
    desired.callback = &AudioPlayer::sdlAudioCallback;
    desired.userdata = this;

    m_device = SDL_OpenAudioDevice(nullptr, 0, &desired, &obtained,
                                   SDL_AUDIO_ALLOW_FREQUENCY_CHANGE |
                                       SDL_AUDIO_ALLOW_CHANNELS_CHANGE);
    if (m_device == 0) {
        if (error)
            *error = std::string("无法打开音频设备: ") + SDL_GetError();
        return false;
    }

    if (obtained.format != AUDIO_F32SYS) {
        if (error)
            *error = "音频设备不支持 32bit float 输出";
        SDL_CloseAudioDevice(m_device);
        m_device = 0;
        return false;
    }

    m_outRate = obtained.freq > 0 ? obtained.freq : 48000;
    m_outChannels = obtained.channels > 0 ? obtained.channels : 2;
    SDL_PauseAudioDevice(m_device, 1);
    return true;
}

void AudioPlayer::closeDevice()
{
    if (m_device != 0) {
        SDL_CloseAudioDevice(m_device);
        m_device = 0;
    }
}

bool AudioPlayer::open(AVCodecParameters* parameters, AVRational timeBase, PacketQueue* queue,
                       double startTime, std::string* error)
{
    stop();

    if (!ensureDevice(error))
        return false;

    m_queue = queue;
    m_tb = timeBase;
    m_lastFedPts = startTime;
    m_serial = queue ? queue->serial() : 0;
    m_flushEpoch.store(0);
    m_eos.store(false);
    m_volume.store(1.0f);
    m_muted.store(false);

    std::string decoderError;
    if (!m_decoder.open(parameters, timeBase, false, &decoderError)) {
        if (error)
            *error = decoderError;
        closeDevice();
        return false;
    }

    SDL_LockAudioDevice(m_device);
    rebuildStreamLocked();
    SDL_UnlockAudioDevice(m_device);

    if (!m_stream) {
        if (error)
            *error = "无法创建音频重采样流";
        m_decoder.close();
        closeDevice();
        return false;
    }

    return true;
}

void AudioPlayer::start()
{
    if (m_running.load() || m_device == 0 || !m_decoder.isOpen())
        return;

    m_running.store(true);
    m_thread = std::thread(&AudioPlayer::decodeLoop, this);
    setPaused(false);
}

void AudioPlayer::stop()
{
    m_running.store(false);
    m_reopenRequested.store(false);
    if (m_queue)
        m_queue->abort();
    {
        std::lock_guard<std::mutex> lock(m_waitMutex);
        m_waitCv.notify_all();
    }

    if (m_thread.joinable())
        m_thread.join();

    if (m_device != 0) {
        SDL_LockAudioDevice(m_device);
        if (m_stream) {
            SDL_FreeAudioStream(m_stream);
            m_stream = nullptr;
        }
        SDL_UnlockAudioDevice(m_device);
        SDL_PauseAudioDevice(m_device, 1);
    }

    {
        std::lock_guard<std::mutex> lock(m_decoderMutex);
        m_decoder.close();
    }
    freeResampler();
    {
        std::lock_guard<std::mutex> lock(m_switchMutex);
        if (m_pendingParameters) {
            avcodec_parameters_free(&m_pendingParameters);
            m_pendingParameters = nullptr;
        }
    }
    m_eos.store(false);
    m_paused.store(true);
    m_queue = nullptr;
}

void AudioPlayer::close()
{
    stop();
    closeDevice();
    m_queue = nullptr;
    m_lastFedPts = 0.0;
    m_serial = 0;
}

void AudioPlayer::setPaused(bool paused)
{
    if (m_device == 0)
        return;
    m_paused.store(paused);
    SDL_PauseAudioDevice(m_device, paused ? 1 : 0);
}

void AudioPlayer::setVolume(float volume)
{
    m_volume.store(std::max(0.0f, std::min(1.0f, volume)));
}

void AudioPlayer::setMuted(bool muted)
{
    m_muted.store(muted);
}

void AudioPlayer::setSpeed(double speed)
{
    speed = std::max(0.25, std::min(4.0, speed));
    if (std::fabs(speed - m_speed.load()) < 0.001)
        return;

    if (m_device != 0)
        SDL_LockAudioDevice(m_device);

    if (m_stream) {
        const int available = SDL_AudioStreamAvailable(m_stream);
        const double bytesPerSecond =
            static_cast<double>(m_outRate) * m_outChannels * sizeof(float);
        const double queuedMedia = (available / bytesPerSecond) * m_speed.load();
        m_lastFedPts -= queuedMedia;
        if (m_lastFedPts < 0.0)
            m_lastFedPts = 0.0;
        SDL_FreeAudioStream(m_stream);
        m_stream = nullptr;
    }

    m_speed.store(speed);
    rebuildStreamLocked();

    if (m_device != 0)
        SDL_UnlockAudioDevice(m_device);

    {
        std::lock_guard<std::mutex> lock(m_waitMutex);
        m_waitCv.notify_all();
    }
}

void AudioPlayer::flush(double mediaTime)
{
    if (m_device != 0) {
        SDL_LockAudioDevice(m_device);
        if (m_stream)
            SDL_AudioStreamClear(m_stream);
        m_lastFedPts = std::max(0.0, mediaTime);
        SDL_UnlockAudioDevice(m_device);
    } else {
        m_lastFedPts = std::max(0.0, mediaTime);
    }

    // The demuxer already bumped the queue serial synchronously; adopt it so
    // packets decoded before the seek are discarded instead of rewinding the
    // audio clock.
    if (m_queue)
        m_serial = m_queue->serial();

    {
        std::lock_guard<std::mutex> lock(m_decoderMutex);
        m_decoder.flush();
    }
    m_eos.store(false);
    m_flushEpoch.fetch_add(1);

    std::lock_guard<std::mutex> lock(m_waitMutex);
    m_waitCv.notify_all();
}

void AudioPlayer::switchStream(AVCodecParameters* parameters, AVRational timeBase,
                               PacketQueue* queue, double mediaTime)
{
    if (!parameters)
        return;
    if (m_device == 0) {
        // Audio device is unavailable; nothing to switch.
        return;
    }

    AVCodecParameters* copy = avcodec_parameters_alloc();
    if (!copy)
        return;
    if (avcodec_parameters_copy(copy, parameters) < 0) {
        avcodec_parameters_free(&copy);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(m_switchMutex);
        if (m_pendingParameters)
            avcodec_parameters_free(&m_pendingParameters);
        m_pendingParameters = copy;
        m_pendingTimeBase = timeBase;
        m_pendingTime = mediaTime;
    }

    m_queue = queue;
    m_reopenRequested.store(true);
    m_eos.store(false);

    SDL_LockAudioDevice(m_device);
    if (m_stream)
        SDL_AudioStreamClear(m_stream);
    m_lastFedPts = std::max(0.0, mediaTime);
    SDL_UnlockAudioDevice(m_device);
    m_flushEpoch.fetch_add(1);

    std::lock_guard<std::mutex> lock(m_waitMutex);
    m_waitCv.notify_all();
}

double AudioPlayer::clock() const
{
    if (!hasClock() || m_device == 0)
        return -1.0;

    double lastFed = 0.0;
    int available = 0;
    SDL_LockAudioDevice(m_device);
    lastFed = m_lastFedPts;
    if (m_stream)
        available = SDL_AudioStreamAvailable(m_stream);
    SDL_UnlockAudioDevice(m_device);

    const double bytesPerSecond =
        static_cast<double>(m_outRate) * m_outChannels * sizeof(float);
    const double queuedMedia = (available / bytesPerSecond) * m_speed.load();
    double result = lastFed - queuedMedia;
    if (result < 0.0)
        result = 0.0;
    return result;
}

bool AudioPlayer::isDrained() const
{
    if (!m_eos.load())
        return false;

    const SDL_AudioDeviceID device = m_device;
    SDL_AudioStream* stream = m_stream;
    if (device == 0 || !stream)
        return true;

    int available = 0;
    SDL_LockAudioDevice(device);
    if (m_stream)
        available = SDL_AudioStreamAvailable(m_stream);
    SDL_UnlockAudioDevice(device);
    return available <= 0;
}

int AudioPlayer::outputSampleRateForSpeed(double speed) const
{
    speed = std::max(0.25, std::min(4.0, speed));
    int dst = static_cast<int>(std::lround(m_outRate / speed));
    dst = std::max(4000, std::min(192000, dst));
    return dst;
}

void AudioPlayer::rebuildStreamLocked()
{
    if (m_device == 0)
        return;
    m_stream = SDL_NewAudioStream(AUDIO_F32SYS, m_outChannels, m_outRate, AUDIO_F32SYS,
                                  m_outChannels, outputSampleRateForSpeed(m_speed.load()));
}

void AudioPlayer::reopenDecoder()
{
    AVCodecParameters* parameters = nullptr;
    AVRational timeBase{0, 1};
    double time = 0.0;

    {
        std::lock_guard<std::mutex> lock(m_switchMutex);
        parameters = m_pendingParameters;
        m_pendingParameters = nullptr;
        timeBase = m_pendingTimeBase;
        time = m_pendingTime;
    }

    if (!parameters)
        return;

    {
        std::lock_guard<std::mutex> lock(m_decoderMutex);
        m_decoder.close();
        std::string error;
        m_decoder.open(parameters, timeBase, false, &error);
    }
    avcodec_parameters_free(&parameters);

    m_tb = timeBase;
    m_serial = m_queue ? m_queue->serial() : 0;
    m_eos.store(false);
    freeResampler();

    if (m_device != 0) {
        SDL_LockAudioDevice(m_device);
        if (m_stream)
            SDL_AudioStreamClear(m_stream);
        m_lastFedPts = std::max(0.0, time);
        SDL_UnlockAudioDevice(m_device);
    }
}

void AudioPlayer::decodeLoop()
{
    AVFrame* frame = av_frame_alloc();
    if (!frame)
        return;

    while (m_running.load()) {
        Packet packet;
        if (!m_queue || !m_queue->pop(packet))
            break;

        const int epoch = m_flushEpoch.load();

        if (!packet.pkt) {
            if (epoch != m_flushEpoch.load())
                continue;
            {
                std::lock_guard<std::mutex> lock(m_decoderMutex);
                m_decoder.sendPacket(nullptr);
            }
            drainFrames(epoch);
            m_eos.store(true);
            continue;
        }

        if (m_reopenRequested.exchange(false))
            reopenDecoder();

        if (epoch != m_flushEpoch.load()) {
            av_packet_free(&packet.pkt);
            continue;
        }

        if (packet.serial != m_serial) {
            m_serial = packet.serial;
            m_eos.store(false);
            {
                std::lock_guard<std::mutex> lock(m_decoderMutex);
                m_decoder.flush();
            }
            freeResampler();
        }

        int ret = AVERROR(EINVAL);
        {
            std::lock_guard<std::mutex> lock(m_decoderMutex);
            if (m_decoder.isOpen())
                ret = m_decoder.sendPacket(packet.pkt);
        }
        av_packet_free(&packet.pkt);

        if (ret == AVERROR(EAGAIN)) {
            drainFrames(epoch);
        } else if (ret < 0) {
            continue;
        }

        drainFrames(epoch);
    }

    av_frame_free(&frame);
}

void AudioPlayer::drainFrames(int epoch)
{
    AVFrame* decoded = av_frame_alloc();
    if (!decoded)
        return;

    while (m_running.load()) {
        if (epoch != m_flushEpoch.load())
            break;

        int ret = AVERROR(EAGAIN);
        {
            std::lock_guard<std::mutex> lock(m_decoderMutex);
            ret = m_decoder.receiveFrame(decoded);
        }
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            av_frame_unref(decoded);
            break;
        }
        if (ret < 0) {
            av_frame_unref(decoded);
            break;
        }

        if (epoch != m_flushEpoch.load()) {
            av_frame_unref(decoded);
            break;
        }

        feedFrame(decoded);
        av_frame_unref(decoded);
    }
    av_frame_free(&decoded);
}

bool AudioPlayer::ensureResampler(AVFrame* frame)
{
    if (!frame || frame->sample_rate <= 0 || frame->nb_samples <= 0)
        return false;

    int inChannels = frame->ch_layout.nb_channels;
    if (inChannels <= 0 && m_decoder.context())
        inChannels = m_decoder.context()->ch_layout.nb_channels;

    const AVSampleFormat inFormat = static_cast<AVSampleFormat>(frame->format);

    if (m_swr && m_swrInFormat == inFormat && m_swrInRate == frame->sample_rate &&
        m_swrInLayout.nb_channels == inChannels) {
        return true;
    }

    freeResampler();

    AVChannelLayout inLayout{};
    if (frame->ch_layout.nb_channels > 0) {
        if (av_channel_layout_copy(&inLayout, &frame->ch_layout) < 0)
            return false;
    } else {
        av_channel_layout_default(&inLayout, inChannels > 0 ? inChannels : 2);
    }

    AVChannelLayout outLayout{};
    av_channel_layout_default(&outLayout, m_outChannels);

    SwrContext* swr = nullptr;
    const int ret = swr_alloc_set_opts2(&swr, &outLayout, AV_SAMPLE_FMT_FLT, m_outRate,
                                        &inLayout, inFormat, frame->sample_rate, 0, nullptr);
    av_channel_layout_uninit(&outLayout);

    if (ret < 0 || !swr || swr_init(swr) < 0) {
        if (swr)
            swr_free(&swr);
        av_channel_layout_uninit(&inLayout);
        return false;
    }

    m_swr = swr;
    m_swrInLayout = inLayout; // takes ownership of the copied layout
    m_swrInLayoutValid = true;
    m_swrInFormat = inFormat;
    m_swrInRate = frame->sample_rate;
    return true;
}

void AudioPlayer::freeResampler()
{
    if (m_swr) {
        swr_free(&m_swr);
        m_swr = nullptr;
    }
    if (m_swrInLayoutValid) {
        av_channel_layout_uninit(&m_swrInLayout);
        m_swrInLayout = AVChannelLayout{};
        m_swrInLayoutValid = false;
    }
    m_swrInFormat = AV_SAMPLE_FMT_NONE;
    m_swrInRate = 0;
}

void AudioPlayer::feedFrame(AVFrame* frame)
{
    if (!ensureResampler(frame))
        return;

    const int64_t delay = swr_get_delay(m_swr, frame->sample_rate);
    const int outSamples = static_cast<int>(av_rescale_rnd(
        delay + frame->nb_samples, m_outRate, frame->sample_rate, AV_ROUND_UP));
    if (outSamples <= 0)
        return;

    std::vector<float> buffer(static_cast<size_t>(outSamples) * m_outChannels);
    uint8_t* outData[4] = {reinterpret_cast<uint8_t*>(buffer.data()), nullptr, nullptr, nullptr};
    const uint8_t* const* inData = frame->extended_data;
    const int converted =
        swr_convert(m_swr, outData, outSamples, inData, frame->nb_samples);
    if (converted <= 0)
        return;

    // Back-pressure: keep at most ~2 seconds of PCM buffered in SDL.
    const int maxBytes = m_outRate * m_outChannels * static_cast<int>(sizeof(float)) * 2;
    while (m_running.load() && m_device != 0) {
        int available = 0;
        SDL_LockAudioDevice(m_device);
        if (m_stream)
            available = SDL_AudioStreamAvailable(m_stream);
        SDL_UnlockAudioDevice(m_device);

        if (available < maxBytes)
            break;

        std::unique_lock<std::mutex> lock(m_waitMutex);
        m_waitCv.wait_for(lock, std::chrono::milliseconds(5), [this] {
            return !m_running.load() || m_reopenRequested.load();
        });
    }

    if (!m_running.load() || m_device == 0 || m_reopenRequested.load())
        return;

    int64_t rawPts = frame->best_effort_timestamp;
    if (rawPts == AV_NOPTS_VALUE)
        rawPts = frame->pts;

    double pts = 0.0;
    if (rawPts != AV_NOPTS_VALUE && m_tb.den > 0) {
        pts = static_cast<double>(rawPts) * av_q2d(m_tb);
    } else {
        SDL_LockAudioDevice(m_device);
        pts = m_lastFedPts;
        SDL_UnlockAudioDevice(m_device);
    }
    if (pts < 0.0)
        pts = 0.0;

    const double duration =
        static_cast<double>(converted) / static_cast<double>(m_outRate);
    const int bytes = converted * m_outChannels * static_cast<int>(sizeof(float));

    SDL_LockAudioDevice(m_device);
    if (m_stream) {
        if (SDL_AudioStreamPut(m_stream, buffer.data(), bytes) == 0)
            m_lastFedPts = pts + duration;
    }
    SDL_UnlockAudioDevice(m_device);
}

void AudioPlayer::wake()
{
    std::lock_guard<std::mutex> lock(m_waitMutex);
    m_waitCv.notify_all();
}

void AudioPlayer::sdlAudioCallback(void* userdata, Uint8* stream, int length)
{
    auto* self = static_cast<AudioPlayer*>(userdata);
    std::memset(stream, 0, static_cast<size_t>(length));

    if (!self || !self->m_stream)
        return;

    const int got = SDL_AudioStreamGet(self->m_stream, stream, length);
    const int validBytes = got > 0 ? got : 0;
    if (validBytes < length) {
        std::memset(stream + validBytes, 0, static_cast<size_t>(length - validBytes));
    }

    const float gain = self->m_muted.load() ? 0.0f : self->m_volume.load();
    if (gain != 1.0f) {
        auto* samples = reinterpret_cast<float*>(stream);
        const int count = length / static_cast<int>(sizeof(float));
        for (int i = 0; i < count; ++i)
            samples[i] *= gain;
    }
}
