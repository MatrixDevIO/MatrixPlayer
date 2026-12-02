# MatrixPlayer

[中文](README.md) | English

A cross-platform local video player built with **Qt 6 QWidget + FFmpeg + SDL2 + OpenGL**. The UI is a frameless dark design; controls and the playlist are drawn with QSS / QPainter. FFmpeg handles demuxing and decoding, a QOpenGLWidget presents video, and SDL2 outputs audio.

## Contents

- [Features](#features)
- [Screenshots](#screenshots)
- [Architecture](#architecture)
- [Threading model](#threading-model)
- [Audio-master A/V sync](#audio-master-av-sync)
- [Playback, pause, seek and resume](#playback-pause-seek-and-resume)
- [Hardware decoding and fallback](#hardware-decoding-and-fallback)
- [Subtitles](#subtitles)
- [Live wallpaper mode](#live-wallpaper-mode)
- [Intro animation and brand logo](#intro-animation-and-brand-logo)
- [High DPI and language](#high-dpi-and-language)
- [Dependencies](#dependencies)
- [Building](#building)
- [Running and deployment](#running-and-deployment)
- [Packaging notes](#packaging-notes)
- [License](#license)

## Features

- Play / pause / stop, seek by dragging the progress bar, volume, mute, fullscreen, window resize
- 0.25× – 4× speed; audio is resampled through `SDL_AudioStream` to stay in sync
- Open a single file, drag & drop, scan a folder into a playlist, previous / next, loop modes
- Playback position persisted with QSettings and resumed when the same file is reopened
- SRT / ASS subtitles with font size, color, vertical offset and toggle
- MKV multi-audio-track detection and switching
- Save the current frame as PNG
- Brightness, contrast and saturation adjustments (applied live in the OpenGL fragment shader)
- Hardware decoding preferred (Windows D3D11VA / DXVA2, macOS VideoToolbox, Linux VAAPI), automatic software fallback
- Frameless window: drag by title bar / video area, double-click title bar to maximize / restore, resize from edges
- Fixed bottom control bar that never covers the video; video is letterboxed; collapsible playlist
- Controls auto-hide after inactivity; in fullscreen the video fills the screen once hidden
- Brand intro animation (skippable), unified vector logo and application icon
- Windows live wallpaper (Progman / WorkerW)

> Network streaming, torrent streaming and recording / GIF export are planned for later versions; this document is updated together with the implementation.

## Screenshots

| Intro | Main window |
| --- | --- |
| ![Intro](screenshots/intro_final.png) | ![Main](screenshots/home_final.png) |

| Playing | Collapsed playlist |
| --- | --- |
| ![Playing](screenshots/playing_final.png) | ![Collapsed](screenshots/playlist_collapsed.png) |

## Architecture

```
src/
├── main.cpp                 entry point, OpenGL format, CLI arguments, intro hand-off
├── core/
│   ├── Demuxer              demuxing, read thread, seek, audio track switching
│   ├── Decoder              wraps one audio/video AVCodecContext and handles HW fallback
│   ├── VideoDecoder         video decode thread, outputs RGBA VideoFrame
│   ├── AudioPlayer          SDL2 audio device, decode thread, audio master clock
│   ├── PlayerEngine         playback state machine, master clock, frame scheduling, signals
│   ├── VideoRender          QOpenGLWidget rendering, letterbox, color adjustments
│   ├── PacketQueue          bounded thread-safe packet queue (with serial)
│   ├── MediaTypes           video frame queue, media info and shared types
│   ├── MediaClock           monotonic master clock when there is no audio
│   ├── SubtitleService      SRT / ASS parsing and timeline
│   ├── SubtitleOverlay      QPainter subtitle overlay
│   ├── PlaylistManager      playlist, folder scanning, loop modes
│   └── FFmpegUtils          FFmpeg init, time formatting, error text
├── ui/
│   ├── MainWindow           frameless window, layout, shortcuts, context menu, wallpaper mode
│   ├── TitleBar             custom title bar, logo, drag / double-click maximize
│   ├── ControlBar           fixed bottom bar, seek bar, button groups
│   ├── SeekSlider / VolumeSlider  custom sliders
│   ├── PlaylistPanel        playlist panel + custom delegate
│   ├── SettingsPanel        picture settings, hardware decoding toggle
│   ├── EmptyState           welcome page for an empty playlist
│   ├── IntroScreen          QPainter timeline intro animation
│   ├── BrandLogo            vector hexagon logo shared by icon / title bar / intro
│   ├── I18n                 language setting and intro copy
│   └── Toast                lightweight toast
└── platform/
    └── WallpaperMode        Windows WorkerW wallpaper attachment
```

Data flow:

```
file → Demuxer(read thread) → PacketQueue(video/audio)
                              ├→ VideoDecoder(thread) → VideoFrameQueue(6 frames) → PlayerEngine::onTick → VideoRender
                              └→ AudioPlayer(decode thread) → SDL_AudioStream → SDL audio callback → speakers
```

`PlayerEngine` lives on the UI thread and uses a 10 ms `QTimer` to pick the frame for the current master clock, so the UI thread never blocks on decoding or disk I/O.

## Threading model

| Thread | Owner | Responsibility |
| --- | --- | --- |
| UI thread | Qt event loop | widget painting, input, `PlayerEngine::onTick` frame selection and signal dispatch |
| Demux thread | `Demuxer` | `av_read_frame`, pushes selected audio/video streams into bounded queues, handles async seek |
| Video decode thread | `VideoDecoder` | decodes packets from the video queue, downloads hardware frames to CPU images, pushes into the 6-frame queue |
| Audio decode thread | `AudioPlayer` | decodes audio, resamples to float, feeds `SDL_AudioStream` |
| SDL audio callback thread | SDL2 | pulls PCM from `SDL_AudioStream` and writes it to the sound card |

Synchronization and shutdown:

- `PacketQueue` capacity is 512 and blocks producers when full; `VideoFrameQueue` capacity is 6 to keep latency and memory low.
- `abort()` wakes all waiters on shutdown so decode threads exit immediately.
- Both queues carry a monotonically increasing `serial`; seek or audio track switch increments it, and decoders call `avcodec_flush_buffers` when they observe a change so stale frames are never shown.
- `AudioPlayer` also keeps a `flushEpoch`; in-flight decode results after a seek are dropped so the audio clock never jumps back.

## Audio-master A/V sync

Core principle: **when audio is present, the audio playback position is the master clock; video only catches up.**

1. When the audio decode thread feeds PCM into `SDL_AudioStream`, it records the media time of that chunk as `m_lastFedPts`.
2. At any instant the master clock is:

   ```
   audioClock = lastFedPts - (SDL_AudioStreamAvailable / bytesPerSecond) * speed
   ```

   `SDL_AudioStreamAvailable` is the number of PCM bytes not yet consumed by the sound card; converting it to seconds and subtracting from the last fed media time yields the media time actually audible right now. At non-1× speeds the output sample rate changes, hence the extra `speed` factor.
3. `PlayerEngine::onTick()` reads that clock every 10 ms and takes the newest queued video frame with `pts <= audioClock + 5ms`; older frames are dropped (catch-up) and future frames are kept, which keeps audio and video in sync.
4. At different speeds video pts still advance in original media time; the output rate change is handled by SDL resampling, so audio remains the reference from 0.25× to 4×.
5. With no audio (or after audio ends) the player falls back to `MediaClock`: a monotonic clock that re-calibrates when video pts drifts by more than 250 ms.
6. On seek the audio stream is flushed, `lastFedPts` is reset to the seek target, and both queues increment their serial so stale data cannot drag the clock backwards.

## Playback, pause, seek and resume

- **Pause**: pauses the video master clock and the SDL device; the audio clock keeps its queued remainder and continues after resume.
- **Seek**: the UI calls `Demuxer::requestSeek()`; the read thread runs `avformat_seek_file`, then increments both queue serials and notifies the decoders to flush. `AudioPlayer::flush(target)` clears the SDL stream and restarts timing from the target.
- **Resume**: the MD5 of the absolute file path is used as the QSettings key; the millisecond position is saved on exit / track change. After opening a file, if the saved position lies between 3 s and “duration − 5 s”, the player seeks there automatically.
- **Looping**: the playback-finished signal advances to the next item; single-loop / list-loop / no-loop are managed by the playlist manager.

## Hardware decoding and fallback

1. Candidate list per platform: Windows `D3D11VA → DXVA2`, macOS `VideoToolbox`, Linux `VAAPI` (tries `/dev/dri/renderD128` first, then the default device).
2. `av_hwdevice_ctx_create` creates the hardware device; the `get_format` callback only accepts hardware pixel formats (D3D11 / VAAPI / VideoToolbox / Vulkan).
3. Hardware frames are downloaded with `av_hwframe_transfer_data` and then handed to OpenGL, so the rendering path is identical to software decoding.
4. After 3 consecutive decode failures, `Decoder::reopenSoftware()` rebuilds a software context from the same `AVCodecParameters` and flushes, without interrupting playback.
5. Hardware decoding can be disabled in the “Picture” panel; toggling it reopens the media at the current position using software decoding.

## Subtitles

- `SubtitleService` parses external `.srt` / `.ass` files into entries with start/end times; ASS style tags are stripped and only text is kept.
- The UI thread looks up the active subtitle for the current playback position and hands it to `SubtitleOverlay` (transparent, click-through QWidget) which paints it with QPainter.
- Font size, color, vertical position and visibility are adjustable from the subtitle menu; positions are computed as a ratio of the video area so they stay aligned after resizing and letterboxing.
- Embedded subtitle tracks are scanned in the background when media is opened and added to the subtitle menu.

## Live wallpaper mode

Windows only:

1. Send `0x052C` to `Progman` to make the desktop enter WorkerW mode.
2. `EnumWindows` finds the window that contains `SHELLDLL_DefView` and picks its sibling `WorkerW`; falls back to `Progman` when not found.
3. A dedicated `WallpaperWindow` (with its own `VideoRender`) is created, its style changed to `WS_CHILD`, `SetParent`-ed into WorkerW and moved to its client area so it plays as a desktop wallpaper layer.
4. The main window is hidden and audio is muted by default; the tray icon offers “wallpaper audio / show main window / exit live wallpaper / exit application”.
5. On exit `SetParent(nullptr)` and the original window style are restored, the main window is shown and playback continues uninterrupted.
6. The entry is hidden on non-Windows platforms.

## Intro animation and brand logo

- `BrandLogo` draws the hexagonal “matrix prism” and gradient play core with QPainter vectors; the same drawing code is used for the window icon, title bar, empty state and intro.
- `IntroScreen` is a 5.4-second QPainter timeline: particle convergence, logo rotation/scaling, letter-by-letter title, subtitle, light sweep and progress line; click, Esc, Space or Enter skips it. It plays automatically at startup and then reveals the main window.
- Intro text comes from `I18n`, defaulting to Simplified Chinese (矩阵播放器 / 沉浸·本地·纯粹播放 / 跳过); English can be selected from the context menu or with `--lang en`. The logo graphics do not change with language.

## High DPI and language

- Qt 6 enables Per-Monitor DPI awareness by default (PerMonitorV2 on Windows); moving the window across monitors makes Qt recompute logical sizes and scaling.
- Custom-painted widgets use logical pixels and relative ratios; the `QOpenGLWidget` viewport scales with `devicePixelRatio`; the title bar logo uses 2× pixmaps to stay sharp on high-DPI screens.
- Minimum window size is 880×560 with no aspect ratio lock; video is always letterboxed to its display aspect ratio, and the control bar / playlist are re-laid out in `positionOverlays()`.
- The language setting is persisted in QSettings under `ui/language`, default `zh_CN`.

## Dependencies

Verified local installation (all on drive D):

| Dependency | Version | Actual path |
| --- | --- | --- |
| Qt | 6.8.3 msvc2022_64 (qtbase) | `D:\Qt\6.8.3\msvc2022_64` |
| FFmpeg | 8.x shared, BtbN gpl-shared | `D:\Pocs\ffmpeg` (`include` / `lib` / `bin`) |
| SDL2 | 2.30.9 VC | `D:\Pocs\_deps\SDL2` |
| CMake | 3.31 (bundled with VS) | `D:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe` |
| MSVC | 19.51 (VS 18 Enterprise) | `D:\Program Files\Microsoft Visual Studio\18\Enterprise` |
| Ninja | from Miniconda | `D:\Pocs\_deps\miniconda3\Scripts\ninja.exe` |

Fetching them again:

- **Qt 6**: Qt Online Installer (<https://www.qt.io/download-qt-installer>) with MSVC 2022 64-bit checked; or download the `qtbase` submodule archive from <https://download.qt.io/archive/qt/6.8/6.8.3/>.
- **FFmpeg**: download `ffmpeg-master-latest-win64-gpl-shared.zip` from <https://github.com/BtbN/FFmpeg-Builds/releases>, extract and keep `include`, `lib`, `bin` in one directory. The GPL build is compatible with this project's GPLv3 license.
- **SDL2**: download `SDL2-devel-2.30.9-VC.zip` from <https://github.com/libsdl-org/SDL/releases>; it contains `include`, `lib\x64` and `cmake`.
- **Linux**: `sudo apt install qt6-base-dev qt6-base-dev-tools libavformat-dev libavcodec-dev libavutil-dev libswscale-dev libswresample-dev libsdl2-dev`
- **macOS**: `brew install qt ffmpeg sdl2 cmake ninja`, then point `CMAKE_PREFIX_PATH` at Homebrew's Qt when configuring CMake.

## Building

Windows (MSVC + Ninja), verified:

```powershell
# 1. Enter the MSVC environment (cmd batch files may be blocked by security policy, so use the PowerShell script)
& 'D:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\Tools\Launch-VsDevShell.ps1' `
    -Arch amd64 -HostArch amd64 -SkipAutomaticLocation

# 2. Configure (adjust paths to your installation)
& 'D:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' `
    -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release `
    -DCMAKE_PREFIX_PATH=D:/Qt/6.8.3/msvc2022_64 `
    -DFFMPEG_ROOT=D:/Pocs/ffmpeg `
    -DSDL2_DIR=D:/Pocs/_deps/SDL2/cmake

# 3. Build (FFmpeg/SDL2 DLLs are copied and windeployqt runs after linking)
& 'D:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' `
    --build build
```

Output: `build\MatrixPlayer.exe`, next to `Qt6*.dll`, `platforms\qwindows.dll` and the FFmpeg / SDL2 DLLs, ready to run by double-clicking.

Linux / macOS:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
# macOS: macdeployqt build/MatrixPlayer.app
```

## Running and deployment

Run directly:

```powershell
.\build\MatrixPlayer.exe
# specify a file, English intro, live wallpaper
.\build\MatrixPlayer.exe "D:\video\demo.mkv"
.\build\MatrixPlayer.exe --lang en
.\build\MatrixPlayer.exe --wallpaper "D:\video\demo.mp4"
```

Generate a standalone release directory (reused by the installer):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\deploy.ps1
# or
cmake --build build --target deploy
```

The script:

1. Clears and creates `dist\MatrixPlayer`;
2. Copies `MatrixPlayer.exe`;
3. Copies FFmpeg (avcodec/avformat/avutil/swscale/swresample/avfilter/avdevice) and `SDL2.dll`;
4. Runs `windeployqt --release --compiler-runtime` to copy Qt DLLs, `platforms\qwindows.dll`, image plugins, style plugins and the MSVC runtime;
5. Copies `README.md` and `LICENSE`.

Afterwards `dist\MatrixPlayer\MatrixPlayer.exe` starts with a **PATH that contains neither Qt nor the FFmpeg development directory**; this has been verified.

## Packaging notes

- **Qt platform plugin**: `platforms\qwindows.dll` is mandatory, otherwise you get “could not find or load the Qt platform plugin windows”. `windeployqt` handles it automatically; when copying DLLs manually, do not copy only `Qt6Core.dll`.
- **FFmpeg DLL versions**: the exe links against `avcodec-63 / avformat-63 / avutil-61 / swscale-10 / swresample-7`; ship DLLs from the same build and never mix other major versions.
- **MSVC runtime**: on machines without the VC++ 2015-2022 Redistributable, ship `vc_redist.x64.exe` (already copied by windeployqt) or install it silently from the installer.
- **License**: this project is GPLv3; the bundled FFmpeg is a GPL build, so distribute the license text and a way to obtain the corresponding sources.
- **Installer**: use custom dark pages in Inno Setup / NSIS, package the whole `dist\MatrixPlayer` directory and create desktop / start menu shortcuts plus an uninstaller.
- **Code signing**: sign the exe and installer before distributing to avoid SmartScreen warnings.
- **Do not ship** development `include/`, `lib/` or PDBs (unless debug symbols are needed); keep only runtime DLLs and plugin directories.

## License

This project is released under the **GNU General Public License v3.0**; the full text is in [LICENSE](LICENSE).

```
MatrixPlayer is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
```

The FFmpeg build used here (BtbN gpl-shared) is distributed in a GPL-compatible way as well; Qt 6 is provided under LGPLv3 and is used via dynamic linking.
