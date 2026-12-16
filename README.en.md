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
- [Overlay control bar and playlist](#overlay-control-bar-and-playlist)
- [Custom open-file dialog](#custom-open-file-dialog)
- [Network links and paste-to-play](#network-links-and-paste-to-play)
- [Window dragging, resizing and maximize](#window-dragging-resizing-and-maximize)
- [Keyboard shortcuts](#keyboard-shortcuts)
- [Live wallpaper mode](#live-wallpaper-mode)
- [Intro animation and brand logo](#intro-animation-and-brand-logo)
- [High DPI and language](#high-dpi-and-language)
- [Dependencies](#dependencies)
- [Building](#building)
- [qmake project](#qmake-project)
- [Running and deployment](#running-and-deployment)
- [NSIS installer](#nsis-installer)
- [Packaging notes](#packaging-notes)
- [Not implemented yet](#not-implemented-yet)
- [Open-source components and acknowledgements](#open-source-components-and-acknowledgements)
- [Donate](#donate)
- [License](#license)

## Features

- Play / pause / stop, seek by dragging the progress bar, volume, mute, fullscreen, window resize
- 0.25× – 4× speed; audio is resampled through `SDL_AudioStream` to stay in sync
- Open a single file, drag & drop, scan a folder and append it to the existing playlist (optional recursion, automatic de-duplication), previous / next
- Playlist panel (“视频列表 · count”): add file / add folder / add video URL, sorting, five play modes (sequential / list loop / single loop / single play / random), remove a single video, clear; a vertical collapse handle on the left edge with persisted state
- Quality switching for site videos (YouTube / Bilibili / iQIYI / Tencent Video / Youku): 自动 / 360p / 480p / 720p / 1080p / best from the control bar or the context menu, resuming at the previous position
- Fully custom dark “Open Video” dialog: places sidebar, breadcrumb, file list, type filter, multi-select, folder mode
- Paste-to-play: clipboard monitoring and a unified URL input recognize public direct links / HLS and video pages from YouTube, Bilibili, iQIYI, Tencent Video and Youku; site links are resolved by the bundled yt-dlp (progressive streams play directly, otherwise audio/video are downloaded and merged first) and played in the built-in player; series / multi-part videos expand inline in the playlist, where episodes can be played, selected for batch download, or downloaded as a whole; share pages only show their title and cover, with no login / membership / DRM bypass
- BitTorrent / magnet playback: open or drop a `.torrent` file, or paste a `magnet:` link. A built-in sequential downloader fetches pieces in order and starts streaming after roughly 4 MB is buffered. Torrents appear in the playlist as expandable file groups, and clicking a file switches playback. Peers are discovered via HTTP(S) trackers, UDP trackers (BEP 15) and DHT (BEP 5), so trackerless magnets work too; for multi-file torrents the largest video file is selected by default, and downloading stops once complete (no long-term seeding)
- Playback position persisted with QSettings and resumed when the same file is reopened
- SRT / ASS subtitles with font size, color, outline, vertical offset and visibility toggle; colors are chosen with a custom-painted picker (color plane / hue bar / swatches / HEX) instead of Qt's built-in color dialog
- MKV multi-audio-track detection and switching
- Save the current frame as PNG (`S`)
- Download the current video: the control-bar download button, the context-menu “下载本视频…” entry or `Ctrl+D` saves it locally. Site videos and direct links are fetched and merged by the bundled yt-dlp (`avc1` + `m4a` when the target is `.mp4`), local files are copied; the dialog defaults to the Movies folder with the video title as filename, progress shows in the toast, and the download runs independently of playback. Expanded series support checked-episode and whole-series batch downloads.
- Brightness, contrast and saturation adjustments (applied live in the OpenGL fragment shader)
- Hardware decoding preferred (Windows D3D11VA / DXVA2, macOS VideoToolbox, Linux VAAPI), automatic software fallback
- Frameless window: drag by title bar / top empty area / video area; resize from all edges and corners; maximize remembers and restores the exact geometry
- Low-memory mode: a single switch under Settings → Playback, off by default; when enabled, decode output is capped at 1080p and the frame queue, video packet queue and decoder thread count are reduced, roughly halving private memory for 4K playback
- Borderless mode (formerly mini mode): `Ctrl+Shift+M` / `Ctrl+Shift+I`, the title-bar button, the context menu or the settings panel hides the title bar and playlist so the picture fills the window without changing the current window size; exit via the floating top-right button or `Esc`, with state persisted in `ui/immersive`
- Image browsing: open / drop an image or use “浏览图片…” in the context menu to enter image mode (png / jpg / bmp / gif / webp and other Qt formats); a single image automatically chains the rest of its folder in filename order. `←` / `→` or `Shift`+wheel switches previous / next, the wheel zooms anchored at the cursor, `+` / `-` zooms, `0` fits the window (never upscales past 100%), `1` shows actual 1:1 size, double-click toggles fit / 1:1, `R` rotates 90°, drag to pan when zoomed, `Space` toggles the slideshow, `Esc` exits; a floating bottom toolbar offers previous / next, zoom, fit, 1:1, rotate, slideshow and exit, appearing on mouse movement and hiding after inactivity. GIFs animate, static images honour EXIF orientation, and the bottom info pill shows filename, pixel size, index / total and zoom percentage
- Overlay control bar: video fills the whole area behind a transparent floating toolbar that fades out while playing and reappears on mouse movement; the play/pause button has no background, only a white icon with a faint circular hover highlight
- Brand intro animation: disabled by default, can be enabled in settings and is still skippable when enabled
- Windows live wallpaper (Progman / WorkerW), exit via tray or `Ctrl+Alt+W`
- Built-in shortcut list (context menu / settings) following QQ Player key bindings

## Screenshots

| Main window | Playing |
| --- | --- |
| ![Main](screenshots/main.png) | ![Playing](screenshots/playing.png) |

| Playlist expanded | Playlist collapsed |
| --- | --- |
| ![Playlist expanded](screenshots/playlist.png) | ![Playlist collapsed](screenshots/playlist-collapsed.png) |

| Full screen | Open file dialog |
| --- | --- |
| ![Full screen](screenshots/fullscreen.png) | ![Open file](screenshots/open-file.png) |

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
│   ├── UrlResolver          URL classification, site resolving and episode probing, public page title / cover fetching
│   └── FFmpegUtils          FFmpeg init, time formatting, error text
├── ui/
│   ├── MainWindow           frameless window, layout, shortcuts, context menu, wallpaper mode
│   ├── TitleBar             custom title bar, logo, drag / double-click maximize
│   ├── ControlBar           fixed bottom bar, seek bar, button groups
│   ├── SeekSlider / VolumeSlider  custom sliders
│   ├── PlaylistPanel        playlist panel + custom delegate
│   ├── SettingsPanel        picture settings, hardware decoding toggle, subtitle settings (custom color picker)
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
- The subtitle settings panel offers a “显示字幕” toggle, font size, position (top / middle / bottom), vertical offset, color, outline width and “覆盖字幕自带描边”; positions are computed as a ratio of the video area so they stay aligned after resizing and letterboxing. The panel no longer shows version information.
- Color selection uses a fully custom-painted popup: a saturation / value plane, a hue bar, 12 preset swatches and a HEX input, with live preview and OK / Cancel, replacing Qt's built-in `QColorDialog`.
- Embedded subtitle tracks are scanned in the background when media is opened and added to the subtitle menu.

## Overlay control bar and playlist

- **Overlay layout**: the video render area fills the window to the bottom edge; the control bar is a transparent floating layer above the picture. When the playlist is expanded the bar narrows so it never sits underneath the panel.
- **Auto-hide**: while playing, the bar fades out after ~2.5 s of inactivity and reappears on mouse movement; in fullscreen the cursor is hidden too, and the fixed layout returns after exiting fullscreen.
- **Stacking**: playlist > control bar > subtitles > toast. Subtitles are raised above the bar so a translucent toolbar never hides them.
- **Play/pause button**: no background, a white play/pause glyph at 24 px; hovering shows only a subtle 6% white circular highlight.
- **Playlist panel**:
  - Title shows “视频列表 · count”, updated live on add / clear.
  - Header buttons: add (menu with add file / add folder / add video URL; URLs are added without starting playback; adding a folder appends to the existing list with de-duplication and never clears it), sort (name ascending / descending, natural order), play mode (sequential / list loop / single loop / single play / random, current mode checked in the menu), clear.
  - Series and multi-part entries expand inline on double-click. Click an episode to play it, check episodes for a batch download, or download the whole group.
  - Remove a single video: a delete button appears on the right of the hovered row; you can also select a row and press `Delete`, or use “从列表移除” in the context menu.
  - A newly added site URL first shows a placeholder (or the episode title), then switches to the real video title once resolved; titles are persisted under `playlist/titles` in QSettings.
  - A 30×96 collapse handle is vertically centred on the left edge; when expanded the arrow points outward, is semi-transparent by default and brightens on hover; when collapsed the arrow points inward and the handle stays hidden until the mouse enters the window.
  - Collapsed state is persisted in QSettings (`ui/playlistCollapsed`); collapsing/expanding animates the width over 200 ms and the video area reclaims the space.
  - Rows paint an opaque background and exclusive normal / hover / playing states, so there is no text ghosting or scroll residue.

## Custom open-file dialog

`FileDialog` replaces `QFileDialog` entirely — frameless, dark and rounded:

- Custom title bar with drag and close.
- Places sidebar: Desktop / Downloads / Videos / Home / drives, line icons and a rounded selection block, 44 px row height.
- Breadcrumb pills: click any level to jump; deep paths collapse to “first … last three” so pills never overlap; the `↑` button goes up (Backspace).
- File list: custom delegate with a fixed 44 px row height (integer DPI conversion, `sizeHint` matching `gridSize`), 14 px title and 12 px secondary text; uniform line icons for folders and videos; light hover highlight, purple outlined selection; thin scrollbar.
- Type filter, multi-select, double-click to enter a folder, Enter to confirm, `Ctrl+A` to select all; empty folders show “此文件夹没有可用的视频文件”.
- “选择文件夹” switches to folder mode; confirming scans all videos in that folder and appends them to the existing playlist (optionally recursive, de-duplicated), sorted naturally by file name while keeping existing entries.

## Network links and paste-to-play

- **Clipboard monitoring**: `QClipboard::dataChanged` is observed. Public http/https URLs ending in a video extension (mp4 / flv / ts / m3u8 / m3u, etc.) and video pages from YouTube, Bilibili, iQIYI, Tencent Video and Youku trigger an in-window clickable toast: “检测到视频链接，是否播放？” (or the YouTube variant). Clicking it adds the URL to the playlist and starts playback; the same link is not prompted twice in a row.
- **YouTube playback**: `youtube.com/watch?v=…`, `youtu.be/…`, `/shorts/…`, `/live/…` and `/embed/…` are supported. YouTube is unreachable from mainland China without a proxy, so the app probes for one (environment variables → Windows system proxy → common local ports such as 7890 / 7897 / 10809 / 1080) and uses the same exit for both extraction and playback, because CDN URLs are signed against the exit IP (mixing them returns 5xx). No manual configuration is needed; when no proxy is found the app says so explicitly. The bundled `tools/yt-dlp.exe` (2026.11.23) resolves public videos: a progressive (video+audio) stream is handed straight to the existing FFmpeg player; when only separate DASH streams exist, the bundled `ffmpeg.exe` downloads and merges them into a local cache (cleaned up after 7 days) before playback. Downloads are capped at 480p by default with a progress percentage in the toast, so 4K videos no longer require a multi-gigabyte download. The yt-dlp extraction and merge cache automatically pick a disk with enough free space (so a full system drive no longer causes PYI extraction errors); set `MATRIXPLAYER_CACHE_DIR` to override it. The title bar and playlist show the original video title. No cookies are sent and playlists are not expanded. Login / membership / private / bot-check failures only offer “watch on the original platform” — no bypassing.
- **Chinese video platforms**: `iqiyi.com` / `iq.com`, `v.qq.com` and `youku.com` video pages are recognized. What can actually be played depends on the bundled yt-dlp (2026.11.23):
  - **Tencent Video**: single-episode pages (`/x/page/<vid>.html`, `/x/cover/<cid>/<vid>.html`) resolve to a muxed HLS stream that the player opens directly (instant start, seekable). Album pages that only carry a `cid` (`/x/cover/<cid>.html`) read the public episode IDs and expand them in the playlist; selecting an episode resolves and plays it. Member-only / paid episodes cannot be resolved and only show “watch on the original platform”.
  - **iQIYI**: the official play page is now rendered purely by JavaScript and no longer contains playback data, so yt-dlp cannot extract anything (upstream issue #10580). The player therefore implements the official vrs flow itself: it fetches the server-rendered page with a search-engine user agent to recover `tvId`, recomputes `authKey` / `vf`, calls the dash endpoint and hands the returned m3u8 playlist to FFmpeg (free episodes play directly, seekable, with a real duration). Album pages (`a_xxx.html`) list every episode with its title. Member / paid episodes get no playlist from dash, so the player only says “watch on the original platform” — nothing is bypassed.
  - **Youku**: anonymous requests are answered with “client not authorized” (error -6004) and require account authentication; the player only shows a notice.
  - To watch member content with **your own account**, export a `cookies.txt` (Netscape format) from your browser and put it next to `MatrixPlayer.exe`; the player then passes `--cookies` to yt-dlp. Without that file everything stays anonymous. Cookies never leave the machine.
  - Bilibili multi-part videos expand into playlist groups; bangumi / film pages (`/bangumi/play/ep…`, `ss…`) are recognised too — free episodes play directly and member-only ones need cookies. Login-only, paid or DRM-protected content only offers “watch on the original platform” — nothing is bypassed.
- **Quality switching**: while playing a YouTube video, the “自动 / 360p / 480p / 720p / 1080p / 最高” button in the control bar and the “清晰度” submenu in the video context menu select the target quality. Choosing a higher quality re-resolves and re-downloads the video (replacing the old cache), then resumes at the previous position. Local files and plain direct links show “仅站点视频支持切换清晰度”.
- **Ctrl+V / Ctrl+U**: `Ctrl+V` plays a playable link from the clipboard directly. `Ctrl+U` (or “打开网络链接…” in the context menu) opens the unified URL input, which classifies the text as a direct link, HLS, site video page or share page; site links are probed for episodes and multi-part entries appear as expandable playlist groups. A missing scheme is completed as `https://`.
- **Progressive download**: site videos whose streams need download + merge (Bilibili, etc.) start playing once ~1.5 MB has been buffered while the rest is written to a local cache file. The total duration comes from the extractor, so the progress bar has a real range. Dragging the slider (or using the ←/→ shortcuts) during buffering is remembered, and as soon as the download finishes the player reopens the completed local file at that position; afterwards seeking works like a normal local file.
- **Direct links and HLS**: URLs with video extensions and `.m3u8 / .m3u` are handed to the existing FFmpeg demuxing and network playback path, so play/pause, speed and volume behave exactly like local files. For http(s) the demuxer sets `reconnect`, `reconnect_streamed`, `reconnect_delay_max` and `rw_timeout`, leaving buffering and reconnect handling to FFmpeg’s protocol stack.
- **Seek disabling**: `Demuxer::isSeekable()` returns false when the duration is unknown (e.g. live HLS) or the container reports `AVFMTCTX_UNSEEKABLE`; `PlayerEngine` emits `seekableChanged`, and the control bar plus seek shortcuts are disabled so a drag cannot stall the picture. Seekable network media behaves like local files. Progressive-download playback is the exception: the pipe container is not seekable, but the slider stays draggable — the requested position is remembered and applied by reopening the completed local cache file once buffering finishes, so an early drag is never lost.
- **Share pages**: links without a media extension are treated as web pages. `QNetworkAccessManager` performs one plain GET (no JavaScript execution, no login cookies), parses public meta such as `<title>`, `og:title` and `og:image`, and shows a preview card with cover, title and an “在浏览器打开” button. If the response itself is `video/*`, `audio/*`, `mpegurl`, or the body is an `#EXTM3U` playlist, it is treated as a public direct link and played.
- **Boundaries**: playback URLs inside web pages are never parsed; login state is never attached; paywalls, membership checks, DRM and encryption are never bypassed. On 401/403, or when the page carries membership / payment / login / DRM markers, the app states “该内容需在原平台观看” and only offers “在浏览器打开”.

## Window dragging, resizing and maximize

- **Dragging**: one path for frameless windows — pressing on the title bar, the top empty area or the video picture records the global cursor position and frame geometry; moving beyond 4 px moves the window via global-coordinate deltas. Video-area events are routed through the main window event filter, and a pending click is cancelled after a drag so playback is not paused accidentally.
- **Resizing**: 9 px hot zones on all edges and corners, with `SizeFDiagCursor` / `SizeBDiagCursor` on corners, handled by `QWindow::startSystemResize`.
- **Maximize / restore**: the latest normal geometry is recorded continuously; restoring returns to the exact previous position and size; dragging while maximized restores first and then follows the cursor proportionally; fullscreen and maximized states never contaminate each other; high-DPI and multi-monitor setups use global coordinates and available screen bounds.
- **Double-clicking the title bar** toggles maximize / restore.

## Keyboard shortcuts

QQ Player key bindings; key auto-repeat is ignored inside the video window and IME interception is avoided. The full list is available from the context menu / settings.

| Key | Action |
| --- | --- |
| Space | Play / pause |
| ← / → | Seek back / forward 5 s |
| Shift+← / Shift+→ | Seek back / forward 30 s |
| ↑ / ↓ | Volume +5% / −5% |
| M | Toggle mute |
| F / double-click picture | Toggle fullscreen |
| Esc | Exit fullscreen / close overlays |
| Ctrl+O | Open file |
| Ctrl+F | Open folder |
| Ctrl+U | Open a network link |
| Ctrl+M | Play a magnet link |
| Ctrl+V | Paste a link and play |
| Ctrl+L | Show / hide playlist |
| Ctrl+0 | Reset speed to 1.0× |
| [ / ] | Slower / faster |
| N / PageDown | Next item |
| P / PageUp | Previous item |
| S | Save a PNG screenshot |
| Delete | Stop playback |
| Wheel | Volume |
| Ctrl+Wheel | Seek |
| Ctrl+Alt+W | Exit live wallpaper (global hotkey) |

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
- `IntroScreen` is a 5.4-second QPainter timeline: particle convergence, logo rotation/scaling, letter-by-letter title, subtitle, light sweep and progress line; click, Esc, Space or Enter skips it.
- **Disabled by default**: the `ui/showIntro` setting (default `false`) decides whether the intro plays at startup; when enabled it plays in full and can still be skipped.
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

## qmake project

`MatrixPlayer.pro` mirrors the CMake build and opens directly in Qt Creator:

- includes every `src` source/header plus `resources/resources.qrc`;
- dependency paths come from `FFMPEG_ROOT` and `SDL2_ROOT` (defaults `D:/Pocs/ffmpeg` and `D:/Pocs/_deps/SDL2`);
- Windows links FFmpeg and SDL2 plus `user32/gdi32/shell32/winmm/ole32`; macOS adds VideoToolbox / CoreMedia frameworks; Linux uses system `-lav*` and `-lSDL2`;
- output goes to `bin/`; after linking the FFmpeg/SDL2 DLLs are copied and `windeployqt` runs;
- verified with `qmake MatrixPlayer.pro && nmake release`.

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

## NSIS installer

The installer consists of `installer/MatrixPlayer.nsi` and the custom Qt installer UI in `installer/setupui`. Build both with:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build_installer.ps1
```

The script builds and deploys `dist\MatrixPlayer`, builds the custom installer UI with windeployqt, then produces `dist\MatrixPlayer-Setup-1.0.9.exe` with NSIS.

- The whole UI is custom-painted: dark panel, rounded corners, custom title bar and buttons. It is a single page with the brand logo, a short product intro, an auto-rotating feature showcase, the install-directory selector and a centered "Install now" button. A "Cancel install" button appears pinned to the bottom of the window while installing; on success the page shows a success icon with "Installation complete" and a "Launch now" checkbox (checked by default), and "Done" launches the player or just closes the window depending on the checkbox.
- Default target is `$PROGRAMFILES64\MatrixPlayer`; without admin rights it falls back to `$LOCALAPPDATA\MatrixPlayer`, while an explicit `/D=` target is respected.
- Creates desktop and start-menu shortcuts and ships an uninstaller.
- Silent install is supported: `MatrixPlayer-Setup-1.0.9.exe /S` (optionally `/D=target`).

## Packaging notes

- **Qt platform plugin**: `platforms\qwindows.dll` is mandatory, otherwise you get “could not find or load the Qt platform plugin windows”. `windeployqt` handles it automatically; when copying DLLs manually, do not copy only `Qt6Core.dll`.
- **FFmpeg DLL versions**: the exe links against `avcodec-63 / avformat-63 / avutil-61 / swscale-10 / swresample-7`; ship DLLs from the same build and never mix other major versions.
- **MSVC runtime**: on machines without the VC++ 2015-2022 Redistributable, ship `vc_redist.x64.exe` (already copied by windeployqt) or install it silently from the installer.
- **License**: this project is GPLv3; the bundled FFmpeg is a GPL build, so distribute the license text and a way to obtain the corresponding sources.
- **Installer**: use `installer/MatrixPlayer.nsi` with the custom `installer/setupui` UI, package the whole `dist\MatrixPlayer` folder and create desktop / start-menu shortcuts plus an uninstaller; entry point is `scripts/build_installer.ps1`.
- **Code signing**: sign the exe and installer before distributing to avoid SmartScreen warnings.
- **Do not ship** development `include/`, `lib/` or PDBs (unless debug symbols are needed); keep only runtime DLLs and plugin directories.

## Not implemented yet

The following are not available and are not claimed as supported:

- Recording playback to a file or exporting GIFs;
- Parsing or playing content that requires login, membership, payment or DRM (the app only points users to the original platform), and any form of bypass.
- On-the-fly playback of high-bitrate YouTube DASH formats with separate audio/video streams (they are fully downloaded and merged to a local cache first, so playback waits for that step). `tools/yt-dlp.exe` needs updating when YouTube changes its internal APIs.

## Open-source components and acknowledgements

This project stands on the shoulders of several open-source projects. Many thanks to their authors and maintainers.

| Component | Purpose | License |
| --- | --- | --- |
| [yt-dlp](https://github.com/yt-dlp/yt-dlp) | Resolves video pages on Bilibili, YouTube, iQIYI, Tencent Video and Youku into playable stream URLs | Unlicense (public domain) |
| [FFmpeg](https://ffmpeg.org/) | Demuxing, decoding, HLS playback and A/V muxing | GPLv3 (BtbN gpl-shared build) |
| [Qt 6](https://www.qt.io/) | Windows, widgets, networking and threading infrastructure | LGPLv3 (dynamic linking) |
| [SDL2](https://www.libsdl.org/) | Audio output and resampling | zlib |

### yt-dlp

- **Role**: the app bundles `tools/yt-dlp.exe` (2026.11.23) and invokes it as a child process when resolving site videos. For Bilibili, YouTube, iQIYI, Tencent Video and Youku pages, yt-dlp extracts the title, episodes and playable stream URLs, which are then handed to the existing FFmpeg / Qt playback pipeline, so the player does not reimplement each platform's private API.
- **How it is used**: a muxed video+audio URL is passed straight to FFmpeg; when only separate DASH streams exist, the bundled `ffmpeg.exe` downloads and merges them into a local cache first. Quality switching and downloads reuse the same extraction result. Access is anonymous by default; only when the user places a `cookies.txt` next to the executable is it passed via `--cookies`, and cookies never leave the machine.
- **Boundaries**: only public content is resolved; playlists are not expanded and login, membership, payment or DRM are never bypassed. Such content only shows “watch on the original platform”.
- **Verification and updates**: checksums of the bundled executable are in `tools/SHA2-256SUMS`; replacing `tools/yt-dlp.exe` with a newer upstream release keeps up with site API changes.
- **Acknowledgement**: thanks to the yt-dlp authors and community volunteers who maintain extractors for a huge number of sites. Without this project, supporting Bilibili / YouTube and similar platforms at this cost would not be possible.

## Donate

If MatrixPlayer has been useful to you, you are welcome to support ongoing maintenance with an Alipay tip.

<img src="screenshots/alipay-qr.png" alt="Alipay donation QR code" width="240">

## License

This project is released under the **GNU General Public License v3.0**; the full text is in [LICENSE](LICENSE). The bundled `tools/yt-dlp.exe` comes from the official [yt-dlp](https://github.com/yt-dlp/yt-dlp) release (Unlicense / public domain); its checksum is provided in `tools/SHA2-256SUMS`.

```
MatrixPlayer is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
```

The FFmpeg build used here (BtbN gpl-shared) is distributed in a GPL-compatible way as well; Qt 6 is provided under LGPLv3 and is used via dynamic linking.
