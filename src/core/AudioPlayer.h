#pragma once

#include "core/Decoder.h"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

#include <SDL.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libswresample/swresample.h>
}

class PacketQueue;

// SDL2 based audio output + decoding thread.
//
// Audio is the master clock: the clock is derived from the media timestamp of
// the last sample pushed into SDL minus the amount of audio still queued in the
// SDL audio stream (converted back to media time using the current speed).
class AudioPlayer {
public:
    AudioPlayer();
    ~AudioPlayer();

    bool open(AVCodecParameters* parameters, AVRational timeBase, PacketQueue* queue,
              double startTime, std::string* error);
    void start();
    void stop();
    void close();

    void setPaused(bool paused);
    bool isPaused() const { return m_paused.load(); }

    void setVolume(float volume); // 0.0 .. 1.0
    float volume() const { return m_volume.load(); }
    void setMuted(bool muted);
    bool isMuted() const { return m_muted.load(); }

    void setSpeed(double speed);
    double speed() const { return m_speed.load(); }

    // Clears buffered audio and resets the clock after a seek.
    void flush(double mediaTime);

    // Switches to another audio stream (multi-track files).
    void switchStream(AVCodecParameters* parameters, AVRational timeBase, PacketQueue* queue,
                      double mediaTime);

    double clock() const;   // -1 when no audio is available
    bool hasClock() const { return m_device != 0 && m_stream != nullptr; }

    bool isEos() const { return m_eos.load(); }
    bool isDrained() const;

    bool isOpen() const { return m_decoder.isOpen(); }

private:
    bool ensureDevice(std::string* error);
    void closeDevice();
    void decodeLoop();
    void drainFrames(int epoch);
    void feedFrame(AVFrame* frame, int epoch);
    bool ensureResampler(AVFrame* frame);
    void freeResampler();
    void rebuildStreamLocked();
    void reopenDecoder();
    int outputSampleRateForSpeed(double speed) const;
    void wake();

    static void sdlAudioCallback(void* userdata, Uint8* stream, int length);

    PacketQueue* m_queue = nullptr;
    Decoder m_decoder;
    AVRational m_tb{0, 1};

    SDL_AudioDeviceID m_device = 0;
    SDL_AudioStream* m_stream = nullptr;
    int m_outRate = 48000;
    int m_outChannels = 2;
    bool m_sdlInitialized = false;

    std::thread m_thread;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_paused{true};
    std::atomic<bool> m_eos{false};

    std::atomic<float> m_volume{1.0f};
    std::atomic<bool> m_muted{false};
    std::atomic<double> m_speed{1.0};
    std::atomic<int> m_flushEpoch{0};

    // Clock state, protected by the SDL audio device lock.
    double m_lastFedPts = 0.0;

    // seek 后要丢弃的音频截止点（媒体秒）。demuxer 会退到关键帧开始吐数据，
    // 关键帧到目标之间的音频必须丢掉，否则时钟会被拽回关键帧处。
    std::atomic<double> m_skipBefore{-1.0};
    std::atomic<int> m_logFramesLeft{0};

    int m_serial = 0;

    SwrContext* m_swr = nullptr;
    AVChannelLayout m_swrInLayout{};
    AVSampleFormat m_swrInFormat = AV_SAMPLE_FMT_NONE;
    int m_swrInRate = 0;
    bool m_swrInLayoutValid = false;

    std::mutex m_decoderMutex;
    std::mutex m_switchMutex;
    AVCodecParameters* m_pendingParameters = nullptr;
    AVRational m_pendingTimeBase{0, 1};
    double m_pendingTime = 0.0;
    std::atomic<bool> m_reopenRequested{false};

    mutable std::mutex m_waitMutex;
    std::condition_variable m_waitCv;

    std::string m_lastError;
};
