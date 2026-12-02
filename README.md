# MatrixPlayer / 矩阵播放器

[中文](README.md) | [English](README.en.md)

基于 **Qt 6 QWidget + FFmpeg + SDL2 + OpenGL** 的跨平台本地视频播放器。界面为无边框暗色设计，控件与播放列表均由 QSS / QPainter 自绘；FFmpeg 负责解封装与解码，QOpenGLWidget 负责视频上屏，SDL2 负责音频输出。

## 目录

- [功能概览](#功能概览)
- [界面截图](#界面截图)
- [技术架构](#技术架构)
- [线程模型](#线程模型)
- [以音频为基准的音视频同步](#以音频为基准的音视频同步)
- [播放、暂停、seek 与续播](#播放暂停seek-与续播)
- [硬件解码与自动回退](#硬件解码与自动回退)
- [字幕实现](#字幕实现)
- [动态壁纸模式](#动态壁纸模式)
- [启动动画与品牌 Logo](#启动动画与品牌-logo)
- [高 DPI 与语言设置](#高-dpi-与语言设置)
- [依赖获取](#依赖获取)
- [编译](#编译)
- [运行与部署](#运行与部署)
- [打包注意事项](#打包注意事项)
- [许可证](#许可证)

## 功能概览

- 播放 / 暂停 / 停止、拖拽进度条 seek、音量、静音、全屏、窗口缩放
- 0.25× ~ 4× 倍速，音频经 SDL_AudioStream 重采样保持同步
- 打开单个文件、拖拽文件、扫描文件夹生成播放列表、上一曲 / 下一曲、循环模式
- 通过 QSettings 持久化播放进度，再次打开同一文件自动续播
- SRT / ASS 字幕，支持字号、颜色、垂直位置调节与开关
- MKV 多音轨识别与切换
- 当前帧截图保存为 PNG
- 亮度、对比度、饱和度调节（OpenGL 片元着色器实时生效）
- 硬解优先（Windows D3D11VA / DXVA2，macOS VideoToolbox，Linux VAAPI），失败自动切软解
- 无边框窗口：标题栏 / 视频区域拖动，双击标题栏最大化 / 还原，边缘拉伸
- 固定底部控制栏：不覆盖视频，视频区域按原始宽高比 letterbox；播放列表可折叠
- 鼠标无操作自动隐藏控制器；全屏时隐藏后视频铺满
- 品牌开场动画（可跳过）、统一矢量 Logo、应用图标
- Windows 动态壁纸（Progman / WorkerW）

> 网络流、BT 种子边下边播、录制 / GIF 导出等功能在后续版本中接入；本文档会随实现同步更新。

## 界面截图

| 开场 | 主界面 |
| --- | --- |
| ![开场](screenshots/intro_final.png) | ![主界面](screenshots/home_final.png) |

| 播放中 | 播放列表折叠 |
| --- | --- |
| ![播放中](screenshots/playing_final.png) | ![折叠](screenshots/playlist_collapsed.png) |

## 技术架构

```
src/
├── main.cpp                 程序入口、OpenGL 格式、命令行、开场动画衔接
├── core/
│   ├── Demuxer              解封装、读线程、seek、音轨切换
│   ├── Decoder              单个音/视频 AVCodecContext 的封装与硬解回退
│   ├── VideoDecoder         视频解码线程，输出 RGBA VideoFrame
│   ├── AudioPlayer          SDL2 音频设备、解码线程、音频主时钟
│   ├── PlayerEngine         播放状态机、主时钟、帧调度、对外信号
│   ├── VideoRender          QOpenGLWidget 渲染、letterbox、色彩调节
│   ├── PacketQueue          有界线程安全包队列（带 serial）
│   ├── MediaTypes           视频帧队列、媒体信息等公共类型
│   ├── MediaClock           无音频时的单调主时钟
│   ├── SubtitleService      SRT / ASS 解析与时间轴
│   ├── SubtitleOverlay      QPainter 字幕叠加层
│   ├── PlaylistManager      播放列表、文件夹扫描、循环模式
│   └── FFmpegUtils          FFmpeg 初始化、时间格式化、错误文本
├── ui/
│   ├── MainWindow           无边框主窗、布局、快捷键、右键菜单、壁纸模式
│   ├── TitleBar             自绘标题栏、Logo、拖动 / 双击最大化
│   ├── ControlBar           固定底部控制栏、进度条、按钮组
│   ├── SeekSlider / VolumeSlider  自绘滑块
│   ├── PlaylistPanel        播放列表面板 + 自绘 delegate
│   ├── SettingsPanel        画面参数、硬解开关
│   ├── EmptyState           空列表欢迎页
│   ├── IntroScreen          QPainter 时间线开场动画
│   ├── BrandLogo            矢量六边形 Logo，图标 / 标题栏 / 开场共用
│   ├── I18n                 语言设置与开场文案
│   └── Toast                轻提示
└── platform/
    └── WallpaperMode        Windows WorkerW 壁纸层挂载
```

数据流：

```
文件 → Demuxer(读线程) → PacketQueue(video/audio)
                         ├→ VideoDecoder(线程) → VideoFrameQueue(6 帧) → PlayerEngine::onTick → VideoRender
                         └→ AudioPlayer(解码线程) → SDL_AudioStream → SDL 音频回调 → 扬声器
```

`PlayerEngine` 位于 UI 线程，通过 10 ms 的 `QTimer` 取帧并按主时钟决定“现在该显示哪一帧”，因此 UI 线程不会阻塞在解码或磁盘 I/O 上。

## 线程模型

| 线程 | 归属 | 职责 |
| --- | --- | --- |
| UI 线程 | Qt 事件循环 | 窗口/控件绘制、输入、`PlayerEngine::onTick` 选帧与信号派发 |
| Demux 线程 | `Demuxer` | `av_read_frame`，把选中音视频流推入有界队列；处理异步 seek |
| 视频解码线程 | `VideoDecoder` | 从视频包队列取包解码，硬件帧下载为 CPU 图像，推入 6 帧视频队列 |
| 音频解码线程 | `AudioPlayer` | 解码音频、重采样为 float、喂给 `SDL_AudioStream` |
| SDL 音频回调线程 | SDL2 | 从 `SDL_AudioStream` 拉取 PCM 写入声卡 |

同步与退出：

- `PacketQueue` 容量 512，满时阻塞生产者；`VideoFrameQueue` 容量 6，保持低延迟并限制内存。
- 队列停止时 `abort()` 唤醒所有等待者，解码线程可立即退出。
- 音视频队列都携带单调递增的 `serial`；seek 或切换音轨时递增，解码线程发现 serial 变化后 `avcodec_flush_buffers`，旧帧不会被误播。
- `AudioPlayer` 另有 `flushEpoch`，seek 后在途的旧解码结果会被丢弃，避免音频时钟回退。

## 以音频为基准的音视频同步

核心原则：**有音频时，音频播放位置就是主时钟；视频只负责追赶音频。**

1. 音频解码线程把 PCM 送入 `SDL_AudioStream` 时记录该段音频对应的媒体时间 `m_lastFedPts`。
2. 任意时刻的主时钟为：

   ```
   audioClock = lastFedPts - (SDL_AudioStreamAvailable / bytesPerSecond) * speed
   ```

   `SDL_AudioStreamAvailable` 是尚未被声卡取走的 PCM 字节数，换算成秒后从“最后喂入的媒体时间”中扣除，就得到“此刻真正从扬声器出来的媒体时间”。倍速播放时输出采样率随之改变，因此再乘以 `speed`。
3. `PlayerEngine::onTick()` 每 10 ms 读取该时钟，从视频帧队列中取出 `pts <= audioClock + 5ms` 的最新帧；更早的帧直接被丢弃（追帧），尚未到时间的帧保留，从而实现音画同步。
4. 倍速时视频帧的 pts 仍按原始媒体时间推进，音频输出速率变化由 SDL 重采样完成，因此 0.25×~4× 下仍以音频为基准。
5. 没有音频或音频已播完时，回退到 `MediaClock`：以单调时钟为基准，并在视频帧 pts 偏差超过 250 ms 时重新校准。
6. seek 时清空音频流、重置 `lastFedPts` 为 seek 目标时间，并让音视频队列同时递增 serial，避免旧数据把时钟拖回旧位置。

## 播放、暂停、seek 与续播

- **暂停**：暂停视频主时钟与 SDL 设备；音频时钟保留队列余量，恢复后继续。
- **seek**：UI 调用 `Demuxer::requestSeek()`，读线程执行 `avformat_seek_file`，随后递增两个队列的 serial 并通知解码器 flush。`AudioPlayer::flush(target)` 清空 SDL 流并从目标时间重新计时。
- **续播**：以文件绝对路径的 MD5 作为 QSettings key，退出/切歌时保存毫秒位置；打开文件后若进度在 3 秒到“时长 - 5 秒”之间，则自动 seek 到该位置。
- **循环**：播放结束信号触发下一曲；单曲循环 / 列表循环 / 不循环由播放列表管理器维护。

## 硬件解码与自动回退

1. 根据平台构造候选：Windows `D3D11VA → DXVA2`，macOS `VideoToolbox`，Linux `VAAPI`（先尝试 `/dev/dri/renderD128`，再尝试默认设备）。
2. `av_hwdevice_ctx_create` 创建硬件设备；`get_format` 回调只在硬件像素格式（D3D11 / VAAPI / VideoToolbox / Vulkan）中选择。
3. 解码得到硬件帧后，通过 `av_hwframe_transfer_data` 下载到系统内存，再交给 OpenGL 渲染；这样渲染路径与软解完全一致。
4. 若解码连续失败 3 次，`Decoder::reopenSoftware()` 使用同一份 `AVCodecParameters` 重建软解上下文并 flush，播放不中断。
5. 用户可在“画面调节”面板关闭硬解；切换时会以当前位置重新打开媒体，优先使用软解。

## 字幕实现

- `SubtitleService` 解析外挂 `.srt` / `.ass`，保存为带起止时间的字幕条目；ASS 会去掉样式标签，仅保留文本。
- UI 线程按当前播放位置查找活动字幕，交给 `SubtitleOverlay`（透明、鼠标穿透的 QWidget）用 QPainter 绘制。
- 字号、颜色、垂直位置、开关均可在字幕菜单中调整；位置以视频区域高度比例计算，因此窗口缩放和 letterbox 后仍然对齐。
- 内嵌字幕轨在打开媒体时后台扫描并加入字幕菜单。

## 动态壁纸模式

仅 Windows：

1. 向 `Progman` 发送 `0x052C`，让桌面进入 WorkerW 模式。
2. `EnumWindows` 查找包含 `SHELLDLL_DefView` 的窗口，取其后面的兄弟 `WorkerW`；找不到时回退到 `Progman`。
3. 创建独立 `WallpaperWindow`（内含自己的 `VideoRender`），把窗口样式改为 `WS_CHILD`，`SetParent` 到 WorkerW，并移动到其客户区，实现桌面壁纸层播放。
4. 主窗口隐藏，音频默认静音；系统托盘提供“壁纸音频 / 显示主界面 / 退出动态壁纸 / 退出程序”。
5. 退出时 `SetParent(nullptr)`、恢复窗口样式并显示主窗口，播放不中断。
6. 非 Windows 平台隐藏该入口。

## 启动动画与品牌 Logo

- `BrandLogo` 以 QPainter 矢量绘制六边形“矩阵棱镜”与渐变播放核心，同一份绘制代码用于窗口图标、标题栏、空状态与开场动画。
- `IntroScreen` 是一个 5.4 秒的 QPainter 时间线：粒子汇聚、Logo 旋转缩放、逐字标题、副标题、光扫、进度线；点击、Esc、Space、Enter 可跳过。启动时自动播放，结束后显示主窗口。
- 开场文字由 `I18n` 提供，默认简体中文（矩阵播放器 / 沉浸·本地·纯粹播放 / 跳过），可在右键菜单切换 English，或用 `--lang en` 启动；Logo 图形不随语言变化。

## 高 DPI 与语言设置

- Qt 6 默认启用 Per-Monitor DPI 感知（Windows 上为 PerMonitorV2），窗口跨显示器移动时由 Qt 重新计算逻辑尺寸与缩放。
- 自绘控件全部使用逻辑像素与相对比例；`QOpenGLWidget` 的 viewport 按 `devicePixelRatio` 缩放；标题栏 Logo 使用 2× 像素图，避免高分屏模糊。
- 窗口最小尺寸 880×560，不锁定宽高比；视频始终按原始显示宽高比 letterbox，控制栏、播放列表在 `positionOverlays()` 中随尺寸重排。
- 语言设置持久化在 QSettings 的 `ui/language`，默认 `zh_CN`。

## 依赖获取

本机实测安装位置（全部在 D 盘）：

| 依赖 | 版本 | 实际路径 |
| --- | --- | --- |
| Qt | 6.8.3 msvc2022_64（qtbase） | `D:\Qt\6.8.3\msvc2022_64` |
| FFmpeg | 8.x shared，BtbN gpl-shared | `D:\Pocs\ffmpeg`（`include` / `lib` / `bin`） |
| SDL2 | 2.30.9 VC | `D:\Pocs\_deps\SDL2` |
| CMake | 3.31（随 VS 安装） | `D:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe` |
| MSVC | 19.51（VS 18 Enterprise） | `D:\Program Files\Microsoft Visual Studio\18\Enterprise` |
| Ninja | 随 Miniconda | `D:\Pocs\_deps\miniconda3\Scripts\ninja.exe` |

重新获取：

- **Qt 6**：Qt Online Installer（<https://www.qt.io/download-qt-installer>）勾选 MSVC 2022 64-bit；或从 <https://download.qt.io/archive/qt/6.8/6.8.3/> 下载 `qtbase` 子模块包。
- **FFmpeg**：<https://github.com/BtbN/FFmpeg-Builds/releases> 下载 `ffmpeg-master-latest-win64-gpl-shared.zip`，解压后把 `include`、`lib`、`bin` 放到同一目录。GPL 构建与本项目 GPLv3 许可证兼容。
- **SDL2**：<https://github.com/libsdl-org/SDL/releases> 下载 `SDL2-devel-2.30.9-VC.zip`，解压得到 `include`、`lib\x64`、`cmake`。
- **Linux**：`sudo apt install qt6-base-dev qt6-base-dev-tools libavformat-dev libavcodec-dev libavutil-dev libswscale-dev libswresample-dev libsdl2-dev`
- **macOS**：`brew install qt ffmpeg sdl2 cmake ninja`，CMake 配置时把 `CMAKE_PREFIX_PATH` 指向 Homebrew 的 Qt。

## 编译

Windows（MSVC + Ninja），实测可用：

```powershell
# 1. 进入 MSVC 环境（cmd 批处理可能被安全策略拦截，这里用 PowerShell 脚本）
& 'D:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\Tools\Launch-VsDevShell.ps1' `
    -Arch amd64 -HostArch amd64 -SkipAutomaticLocation

# 2. 配置（路径按本机实际安装位置）
& 'D:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' `
    -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release `
    -DCMAKE_PREFIX_PATH=D:/Qt/6.8.3/msvc2022_64 `
    -DFFMPEG_ROOT=D:/Pocs/ffmpeg `
    -DSDL2_DIR=D:/Pocs/_deps/SDL2/cmake

# 3. 编译（链接完成后自动复制 FFmpeg/SDL2 DLL 并运行 windeployqt）
& 'D:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' `
    --build build
```

产物：`build\MatrixPlayer.exe`。同目录会自动带上 `Qt6*.dll`、`platforms\qwindows.dll`、FFmpeg / SDL2 DLL，可直接双击运行。

Linux / macOS：

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
# macOS 可再执行 macdeployqt build/MatrixPlayer.app
```

## 运行与部署

直接运行：

```powershell
.\build\MatrixPlayer.exe
# 指定文件、英文开场、动态壁纸
.\build\MatrixPlayer.exe "D:\video\demo.mkv"
.\build\MatrixPlayer.exe --lang en
.\build\MatrixPlayer.exe --wallpaper "D:\video\demo.mp4"
```

生成独立发布目录（安装器复用）：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\deploy.ps1
# 或
cmake --build build --target deploy
```

脚本会：

1. 清空并创建 `dist\MatrixPlayer`；
2. 复制 `MatrixPlayer.exe`；
3. 复制 FFmpeg（avcodec/avformat/avutil/swscale/swresample/avfilter/avdevice）与 `SDL2.dll`；
4. 运行 `windeployqt --release --compiler-runtime`，复制 Qt DLL、`platforms\qwindows.dll`、图像插件、样式插件与 MSVC 运行库；
5. 复制 `README.md` 与 `LICENSE`。

生成后可在**不含 Qt/FFmpeg 开发目录的 PATH** 下直接启动 `dist\MatrixPlayer\MatrixPlayer.exe`，已实测通过。

## 打包注意事项

- **Qt 平台插件**：必须包含 `platforms\qwindows.dll`，否则会报“找不到 Qt platform plugin windows”。`windeployqt` 会自动处理，手工复制 DLL 时不要只拷 `Qt6Core.dll`。
- **FFmpeg DLL 版本**：exe 链接的是 `avcodec-63 / avformat-63 / avutil-61 / swscale-10 / swresample-7`，发布时必须使用同一构建的 DLL，不能混用其他大版本。
- **MSVC 运行库**：目标机器未安装 VC++ 2015-2022 Redistributable 时，需附带 `vc_redist.x64.exe`（windeployqt 已复制）或让安装器静默安装。
- **许可证**：本项目为 GPLv3；所使用的 FFmpeg 为 GPL 构建，分发时需一并提供许可证文本与对应源码获取方式。
- **安装器**：建议用 Inno Setup / NSIS 的自定义暗色页面，直接打包 `dist\MatrixPlayer` 整个目录，并创建桌面/开始菜单快捷方式与卸载程序。
- **代码签名**：对外分发前对 exe 与安装包签名，避免 SmartScreen 拦截。
- **不要打包**开发用的 `include/`、`lib/`、PDB（除非需要调试符号），只保留运行期 DLL 与插件目录。

## 许可证

本项目以 **GNU General Public License v3.0** 发布，完整协议见根目录 [LICENSE](LICENSE)。

```
MatrixPlayer is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
```

本项目使用的 FFmpeg（BtbN gpl-shared 构建）同样以 GPL 兼容方式分发；Qt 6 以 LGPLv3 提供，动态链接使用。
