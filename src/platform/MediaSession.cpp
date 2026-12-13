#include "platform/MediaSession.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QWidget>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <QPainter>
#include <QPainterPath>

#include <ShObjIdl.h>
#include <roapi.h>

#include <algorithm>
#include <cstring>
#include <cwchar>
#endif

#ifdef MATRIXPLAYER_SMTC
#include <SystemMediaTransportControlsInterop.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>

#include <chrono>
#endif

namespace {

#ifdef Q_OS_WIN

constexpr int PreviousButtonId = 0x4D01;
constexpr int PlayPauseButtonId = 0x4D02;
constexpr int NextButtonId = 0x4D03;

enum class Glyph { Play, Pause, Previous, Next };

void paintGlyph(QPainter& painter, Glyph glyph, const QRectF& area)
{
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 255, 255));
    const qreal w = area.width();
    const qreal h = area.height();

    if (glyph == Glyph::Play) {
        QPainterPath path;
        path.moveTo(area.left() + w * 0.28, area.top() + h * 0.16);
        path.lineTo(area.left() + w * 0.84, area.top() + h * 0.5);
        path.lineTo(area.left() + w * 0.28, area.top() + h * 0.84);
        path.closeSubpath();
        painter.drawPath(path);
        return;
    }
    if (glyph == Glyph::Pause) {
        const qreal barWidth = w * 0.20;
        painter.drawRoundedRect(QRectF(area.left() + w * 0.26, area.top() + h * 0.18,
                                       barWidth, h * 0.64),
                                barWidth * 0.35, barWidth * 0.35);
        painter.drawRoundedRect(QRectF(area.left() + w * 0.54, area.top() + h * 0.18,
                                       barWidth, h * 0.64),
                                barWidth * 0.35, barWidth * 0.35);
        return;
    }

    // Previous / Next：竖条 + 三角形
    const bool forward = glyph == Glyph::Next;
    const qreal barX = forward ? area.left() + w * 0.76 : area.left() + w * 0.16;
    painter.drawRoundedRect(QRectF(barX, area.top() + h * 0.2, w * 0.10, h * 0.6), 1.5, 1.5);

    QPainterPath triangle;
    if (forward) {
        triangle.moveTo(area.left() + w * 0.68, area.top() + h * 0.5);
        triangle.lineTo(area.left() + w * 0.22, area.top() + h * 0.2);
        triangle.lineTo(area.left() + w * 0.22, area.top() + h * 0.8);
    } else {
        triangle.moveTo(area.left() + w * 0.32, area.top() + h * 0.5);
        triangle.lineTo(area.left() + w * 0.78, area.top() + h * 0.2);
        triangle.lineTo(area.left() + w * 0.78, area.top() + h * 0.8);
    }
    triangle.closeSubpath();
    painter.drawPath(triangle);
}

HICON createGlyphIcon(Glyph glyph)
{
    constexpr int Size = 32;
    QImage image(Size, Size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing, true);
        paintGlyph(painter, glyph, QRectF(2, 2, Size - 4, Size - 4));
    }

    BITMAPV5HEADER header = {};
    header.bV5Size = sizeof(header);
    header.bV5Width = Size;
    header.bV5Height = -Size; // 负数表示自上而下，与 QImage 行序一致
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask = 0x00FF0000;
    header.bV5GreenMask = 0x0000FF00;
    header.bV5BlueMask = 0x000000FF;
    header.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HBITMAP colorBitmap = CreateDIBSection(nullptr, reinterpret_cast<BITMAPINFO*>(&header),
                                           DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!colorBitmap || !bits)
        return nullptr;
    std::memcpy(bits, image.constBits(), size_t(Size) * Size * 4);

    HBITMAP maskBitmap = CreateBitmap(Size, Size, 1, 1, nullptr);
    ICONINFO info = {};
    info.fIcon = TRUE;
    info.hbmMask = maskBitmap;
    info.hbmColor = colorBitmap;
    HICON icon = CreateIconIndirect(&info);

    DeleteObject(colorBitmap);
    if (maskBitmap)
        DeleteObject(maskBitmap);
    return icon;
}

#endif // Q_OS_WIN

} // namespace

struct MediaSession::Private {
    QWidget* window = nullptr;
    QPointer<QWidget> guardedWindow;
    bool active = false;
    bool playing = false;
    QString title;
    QString artist;
    QString album;
    qint64 positionMs = 0;
    qint64 durationMs = 0;
    QElapsedTimer timelineClock;

#ifdef Q_OS_WIN
    ITaskbarList3* taskbar = nullptr;
    HICON icons[3] = { nullptr, nullptr, nullptr };
    bool buttonsAdded = false;
#endif
#ifdef MATRIXPLAYER_SMTC
    winrt::Windows::Media::SystemMediaTransportControls smtc{ nullptr };
    winrt::event_token buttonToken{};
    bool smtcReady = false;
#endif
};

MediaSession::MediaSession(QObject* parent)
    : QObject(parent)
    , d(new Private)
{
    d->timelineClock.start();
}

MediaSession::~MediaSession()
{
#ifdef MATRIXPLAYER_SMTC
    if (d->smtcReady) {
        try {
            d->smtc.ButtonPressed(d->buttonToken);
            d->smtc.IsEnabled(false);
            d->smtc = nullptr;
        } catch (...) {
        }
    }
#endif
#ifdef Q_OS_WIN
    if (d->taskbar) {
        // 窗口句柄此时可能已经销毁，这里只释放接口，不再回写任务栏按钮。
        d->taskbar->Release();
        d->taskbar = nullptr;
    }
    for (HICON& icon : d->icons) {
        if (icon) {
            DestroyIcon(icon);
            icon = nullptr;
        }
    }
#endif
    delete d;
}

void MediaSession::attach(QWidget* window)
{
    if (!window || d->window == window)
        return;
    d->window = window;
    d->guardedWindow = window;

#ifdef Q_OS_WIN
    if (!d->taskbar) {
        ITaskbarList3* taskbar = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&taskbar)))) {
            if (FAILED(taskbar->HrInit())) {
                taskbar->Release();
            } else {
                d->taskbar = taskbar;
            }
        }
    }
    d->icons[0] = createGlyphIcon(Glyph::Previous);
    d->icons[1] = createGlyphIcon(Glyph::Play);
    d->icons[2] = createGlyphIcon(Glyph::Next);
#endif

#ifdef MATRIXPLAYER_SMTC
    if (!d->smtcReady) {
        try {
            // Qt 主线程通常已经初始化过 OLE（STA），这里的失败可以忽略。
            try {
                winrt::init_apartment(winrt::apartment_type::single_threaded);
            } catch (...) {
            }

            winrt::com_ptr<ISystemMediaTransportControlsInterop> interop;
            const wchar_t* className = L"Windows.Media.SystemMediaTransportControls";
            HSTRING classId = nullptr;
            if (SUCCEEDED(WindowsCreateString(className, static_cast<UINT32>(wcslen(className)),
                                              &classId))) {
                const HRESULT factoryResult = RoGetActivationFactory(
                    classId, IID_ISystemMediaTransportControlsInterop, interop.put_void());
                WindowsDeleteString(classId);
                if (SUCCEEDED(factoryResult) && interop) {
                    winrt::Windows::Media::SystemMediaTransportControls controls{ nullptr };
                    if (SUCCEEDED(interop->GetForWindow(
                            reinterpret_cast<HWND>(window->winId()),
                            winrt::guid_of<winrt::Windows::Media::SystemMediaTransportControls>(),
                            winrt::put_abi(controls))) &&
                        controls) {
                        d->smtc = controls;
                        d->smtc.IsEnabled(false);
                        d->smtc.IsPlayEnabled(true);
                        d->smtc.IsPauseEnabled(true);
                        d->smtc.IsNextEnabled(true);
                        d->smtc.IsPreviousEnabled(true);
                        d->buttonToken = d->smtc.ButtonPressed(
                            [this](const winrt::Windows::Media::SystemMediaTransportControls&,
                                   const winrt::Windows::Media::
                                       SystemMediaTransportControlsButtonPressedEventArgs& args) {
                                const auto button = args.Button();
                                QMetaObject::invokeMethod(
                                    this,
                                    [this, button] {
                                        using Button = winrt::Windows::Media::
                                            SystemMediaTransportControlsButton;
                                        switch (button) {
                                        case Button::Play:
                                        case Button::Pause:
                                            emit playPauseRequested();
                                            break;
                                        case Button::Next:
                                            emit nextRequested();
                                            break;
                                        case Button::Previous:
                                            emit previousRequested();
                                            break;
                                        default:
                                            break;
                                        }
                                    },
                                    Qt::QueuedConnection);
                            });
                        d->smtcReady = true;
                    }
                }
            }
        } catch (...) {
            d->smtcReady = false;
        }
    }
#endif
}

bool MediaSession::ownsMediaKeys() const
{
#ifdef MATRIXPLAYER_SMTC
    return d->smtcReady;
#else
    return false;
#endif
}

void MediaSession::setActive(bool active)
{
    if (d->active == active)
        return;
    d->active = active;

#ifdef Q_OS_WIN
    if (d->taskbar && d->guardedWindow) {
        HWND hwnd = reinterpret_cast<HWND>(d->guardedWindow->winId());
        THUMBBUTTON buttons[3] = {};
        const wchar_t* tips[3] = { L"上一首", d->playing ? L"暂停" : L"播放", L"下一首" };
        const int ids[3] = { PreviousButtonId, PlayPauseButtonId, NextButtonId };
        for (int i = 0; i < 3; ++i) {
            buttons[i].dwMask = THB_ICON | THB_TOOLTIP | THB_FLAGS;
            buttons[i].iId = ids[i];
            buttons[i].hIcon = d->active ? d->icons[i] : nullptr;
            wcsncpy_s(buttons[i].szTip, tips[i], _TRUNCATE);
            buttons[i].dwFlags = d->active ? THBF_ENABLED : (THBF_HIDDEN | THBF_DISABLED);
        }
        if (!d->buttonsAdded) {
            if (SUCCEEDED(d->taskbar->ThumbBarAddButtons(hwnd, 3, buttons)))
                d->buttonsAdded = true;
        } else {
            d->taskbar->ThumbBarUpdateButtons(hwnd, 3, buttons);
        }
    }
#endif

#ifdef MATRIXPLAYER_SMTC
    if (d->smtcReady) {
        try {
            d->smtc.IsEnabled(d->active);
            if (d->active) {
                d->smtc.PlaybackStatus(d->playing
                                           ? winrt::Windows::Media::MediaPlaybackStatus::Playing
                                           : winrt::Windows::Media::MediaPlaybackStatus::Paused);
                auto updater = d->smtc.DisplayUpdater();
                updater.Type(winrt::Windows::Media::MediaPlaybackType::Music);
                updater.Update();
            } else {
                d->smtc.PlaybackStatus(winrt::Windows::Media::MediaPlaybackStatus::Closed);
            }
        } catch (...) {
        }
    }
#endif
}

void MediaSession::setPlaying(bool playing)
{
    if (d->playing == playing)
        return;
    d->playing = playing;

#ifdef Q_OS_WIN
    if (d->taskbar && d->buttonsAdded && d->active && d->guardedWindow) {
        HWND hwnd = reinterpret_cast<HWND>(d->guardedWindow->winId());
        THUMBBUTTON buttons[3] = {};
        const wchar_t* tips[3] = { L"上一首", playing ? L"暂停" : L"播放", L"下一首" };
        const int ids[3] = { PreviousButtonId, PlayPauseButtonId, NextButtonId };
        for (int i = 0; i < 3; ++i) {
            buttons[i].dwMask = THB_ICON | THB_TOOLTIP;
            buttons[i].iId = ids[i];
            buttons[i].hIcon = d->icons[i];
            wcsncpy_s(buttons[i].szTip, tips[i], _TRUNCATE);
            buttons[i].dwFlags = THBF_ENABLED;
        }
        d->taskbar->ThumbBarUpdateButtons(hwnd, 3, buttons);
    }
#endif

#ifdef MATRIXPLAYER_SMTC
    if (d->smtcReady && d->active) {
        try {
            d->smtc.PlaybackStatus(playing
                                       ? winrt::Windows::Media::MediaPlaybackStatus::Playing
                                       : winrt::Windows::Media::MediaPlaybackStatus::Paused);
        } catch (...) {
        }
    }
#endif
}

void MediaSession::setTrack(const QString& title, const QString& artist, const QString& album)
{
    if (d->title == title && d->artist == artist && d->album == album)
        return;
    d->title = title;
    d->artist = artist;
    d->album = album;

#ifdef MATRIXPLAYER_SMTC
    if (d->smtcReady) {
        try {
            auto updater = d->smtc.DisplayUpdater();
            updater.Type(winrt::Windows::Media::MediaPlaybackType::Music);
            auto music = updater.MusicProperties();
            music.Title(winrt::hstring(title.toStdWString()));
            music.Artist(winrt::hstring(artist.toStdWString()));
            music.AlbumTitle(winrt::hstring(album.toStdWString()));
            updater.Update();
        } catch (...) {
        }
    }
#endif
}

void MediaSession::setTimeline(qint64 positionMs, qint64 durationMs)
{
    d->positionMs = positionMs;
    d->durationMs = durationMs;

#ifdef MATRIXPLAYER_SMTC
    if (!d->smtcReady || !d->active || durationMs <= 0)
        return;
    // 系统媒体面板不需要 10Hz 的进度刷新，1 秒一次足够，避免频繁跨进程调用。
    if (d->timelineClock.isValid() && d->timelineClock.elapsed() < 900)
        return;
    d->timelineClock.restart();

    try {
        using TimeSpan = winrt::Windows::Foundation::TimeSpan;
        winrt::Windows::Media::SystemMediaTransportControlsTimelineProperties timeline;
        timeline.StartTime(TimeSpan(std::chrono::milliseconds(0)));
        timeline.MinSeekTime(TimeSpan(std::chrono::milliseconds(0)));
        timeline.EndTime(TimeSpan(std::chrono::milliseconds(durationMs)));
        timeline.MaxSeekTime(TimeSpan(std::chrono::milliseconds(durationMs)));
        timeline.Position(TimeSpan(std::chrono::milliseconds(
            std::clamp<qint64>(positionMs, 0, durationMs))));
        d->smtc.UpdateTimelineProperties(timeline);
    } catch (...) {
    }
#else
    Q_UNUSED(positionMs);
    Q_UNUSED(durationMs);
#endif
}
