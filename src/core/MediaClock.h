#pragma once

#include <chrono>

// A lightweight media clock used as the master clock when a file has no audio
// track.  It advances with wall time scaled by the playback speed.
class MediaClock {
public:
    MediaClock() = default;

    void set(double pts, bool running = true)
    {
        m_pts = pts;
        m_running = running;
        m_ref = Clock::now();
    }

    void setRunning(bool running)
    {
        if (m_running == running)
            return;
        m_pts = value();
        m_running = running;
        m_ref = Clock::now();
    }

    void setSpeed(double speed)
    {
        m_pts = value();
        m_ref = Clock::now();
        m_speed = speed;
    }

    void setPaused(bool paused) { setRunning(!paused); }

    double value() const
    {
        if (!m_running)
            return m_pts;
        const auto now = Clock::now();
        const double elapsed =
            std::chrono::duration<double>(now - m_ref).count();
        return m_pts + elapsed * m_speed;
    }

    double speed() const { return m_speed; }
    bool isRunning() const { return m_running; }

private:
    using Clock = std::chrono::steady_clock;

    double m_pts = 0.0;
    double m_speed = 1.0;
    bool m_running = false;
    Clock::time_point m_ref = Clock::now();
};
