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
- [覆盖式控制栏与播放列表](#覆盖式控制栏与播放列表)
- [自绘打开文件对话框](#自绘打开文件对话框)
- [网络链接与粘贴播放](#网络链接与粘贴播放)
- [窗口拖动、缩放与最大化](#窗口拖动缩放与最大化)
- [快捷键](#快捷键)
- [动态壁纸模式](#动态壁纸模式)
- [启动动画与品牌 Logo](#启动动画与品牌-logo)
- [高 DPI 与语言设置](#高-dpi-与语言设置)
- [依赖获取](#依赖获取)
- [编译](#编译)
- [qmake 工程](#qmake-工程)
- [运行与部署](#运行与部署)
- [NSIS 安装包](#nsis-安装包)
- [打包注意事项](#打包注意事项)
- [尚未实现](#尚未实现)
- [开源组件与致谢](#开源组件与致谢)
- [打赏支持](#打赏支持)
- [许可证](#许可证)

## 功能概览

- 播放 / 暂停 / 停止、拖拽进度条 seek、音量、静音、全屏、窗口缩放
- 0.25× ~ 4× 倍速，音频经 SDL_AudioStream 重采样保持同步
- 打开单个文件、拖拽文件、扫描文件夹并追加到现有播放列表（可选递归、自动去重）、上一曲 / 下一曲
- 播放列表（“视频列表 · 数量”）：添加文件 / 添加目录 / 添加视频地址、排序、5 种播放类型（顺序 / 列表循环 / 单个循环 / 单个播放 / 随机）、移除单个视频、清空；左侧竖直折叠手柄，折叠状态记忆
- 站点清晰度切换：YouTube / B 站 / 爱奇艺 / 腾讯视频 / 优酷 视频可在控制栏与右键菜单选择自动 / 360p / 480p / 720p / 1080p / 最高画质，切换后保持当前播放进度
- 完全自绘的暗色“打开视频”对话框：位置栏、面包屑、文件列表、类型过滤、多选、文件夹模式
- 粘贴链接播放：监听剪贴板与统一 URL 输入，识别公开视频直链 / HLS，以及 YouTube、B 站、爱奇艺、腾讯视频、优酷的视频页；站点视频由随包的 yt-dlp 解析，有合流格式（含腾讯的 HLS）直接播放流地址，否则边下边播（缓冲约 1.5MB 即开播，下载同时写入本地缓存）；剧集 / 多 P 链接在播放列表项内展开，可点播单集、勾选多集下载或下载全部；分享页只展示标题与封面，不绕过登录 / 会员 / DRM
- BT 种子 / 磁力链接直接播放：打开或拖入 `.torrent`、粘贴 `magnet:` 链接即可，内置的顺序下载器从第一块开始按序取数据，缓冲约 4MB 就开始边下边播；种子会加入播放列表并展开显示内部文件，点击文件可切换播放；找 peer 支持 HTTP(S) tracker、UDP tracker（BEP 15）和 DHT（BEP 5），没有 tracker 的磁力链接也能取到 peer；多文件种子默认挑最大的视频文件，下载完成即停，不做长期做种
- 通过 QSettings 持久化播放进度，再次打开同一文件自动续播
- SRT / ASS 字幕，支持字号、颜色、描边、垂直位置调节与显示开关；颜色选择使用自绘取色弹窗（色板 / 色相条 / 常用色 / HEX），不依赖 Qt 内置颜色对话框
- MKV 多音轨识别与切换
- 当前帧截图保存为 PNG（`S`）
- 下载视频：控制栏的下载按钮、右键“下载本视频…”或 `Ctrl+D` 把当前视频另存到本地。站点视频 / 直链由随包 yt-dlp 下载并合并（mp4 优先选 avc1 + m4a），本地文件直接复制；保存对话框默认落在“视频”目录并用视频标题命名，下载过程在 Toast 中显示百分比，与播放互不影响
- 亮度、对比度、饱和度调节（OpenGL 片元着色器实时生效）
- 硬解优先（Windows D3D11VA / DXVA2，macOS VideoToolbox，Linux VAAPI），失败自动切软解
- 无边框窗口：标题栏 / 顶部空白 / 视频区均可拖动；四边与四角缩放；最大化记忆还原几何
- 低内存模式：设置 → 播放设置中的单一开关，默认关闭；开启后解码输出压到 1080p，并收窄帧队列、视频包队列与解码线程数，显著降低内存占用（4K 播放私有内存约减半）
- 无边框模式（原迷你模式）：`Ctrl+Shift+M` / `Ctrl+Shift+I`、标题栏按钮、右键菜单或设置面板进入，保持当前窗口尺寸不放大，只隐藏标题栏与播放列表让画面铺满窗口；右上角浮动退出按钮或 `Esc` 回到普通窗口，开机状态由 `ui/immersive` 记忆
- 图片浏览：打开 / 拖入 / 右键「浏览图片…」进入图片模式（png / jpg / bmp / gif / webp 等），单张自动串联同目录图片按文件名连续浏览；`←` / `→` 或 `Shift`+滚轮切换上一张 / 下一张，滚轮以光标为锚放大缩小，`+` / `-` 缩放，`0` 适应窗口、`1` 实际大小 1:1，双击切换，`R` 旋转 90°，放大后拖动平移，`空格` 幻灯片播放，`Esc` 退出；底部浮动工具栏提供翻页、缩放、适应、1:1、旋转、幻灯片与退出，鼠标移动浮现、静止自动隐藏；GIF 动画播放，静态图按 EXIF 方向自动校正，底部信息条显示文件名、分辨率、序号与缩放比例
- 覆盖式透明控制栏：视频铺满到窗口底部，工具栏浮于画面之上，播放中静止自动淡出、移动浮现；播放/暂停为无底色白色图标，悬停仅有轻微圆形高亮
- 品牌开场动画：默认关闭，可在设置中开启；开启后仍完整播放且可跳过
- Windows 动态壁纸（Progman / WorkerW），托盘与 `Ctrl+Alt+W` 可退出
- 内置快捷键列表（右键菜单 / 设置中查看），采用 QQ 影音键位习惯

## 界面截图

| 主界面 | 播放中 |
| --- | --- |
| ![主界面](screenshots/main.png) | ![播放中](screenshots/playing.png) |

| 播放列表展开 | 播放列表折叠 |
| --- | --- |
| ![播放列表展开](screenshots/playlist.png) | ![播放列表折叠](screenshots/playlist-collapsed.png) |

| 全屏 | 打开文件 |
| --- | --- |
| ![全屏](screenshots/fullscreen.png) | ![打开文件](screenshots/open-file.png) |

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
│   ├── UrlResolver          URL 识别、站点解析与分集探测、公开页面标题 / 封面抓取
│   └── FFmpegUtils          FFmpeg 初始化、时间格式化、错误文本
├── ui/
│   ├── MainWindow           无边框主窗、布局、快捷键、右键菜单、壁纸模式
│   ├── TitleBar             自绘标题栏、Logo、拖动 / 双击最大化
│   ├── ControlBar           固定底部控制栏、进度条、按钮组
│   ├── SeekSlider / VolumeSlider  自绘滑块
│   ├── PlaylistPanel        播放列表面板 + 自绘 delegate
│   ├── SettingsPanel        画面参数、硬解开关、字幕设置（含自绘取色器）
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
5. 用户可在设置面板的“播放设置”页签关闭硬解；切换时会以当前位置重新打开媒体，优先使用软解。

## 字幕实现

- `SubtitleService` 解析外挂 `.srt` / `.ass`，保存为带起止时间的字幕条目；ASS 会去掉样式标签，仅保留文本。
- UI 线程按当前播放位置查找活动字幕，交给 `SubtitleOverlay`（透明、鼠标穿透的 QWidget）用 QPainter 绘制。
- 设置面板包含“播放设置 / 画面调节 / 字幕设置”三个页签；字幕页提供“显示字幕”开关、字号、位置（顶部 / 居中 / 底部）、垂直偏移、颜色、描边粗细与“覆盖字幕自带描边”；位置以视频区域高度比例计算，因此窗口缩放和 letterbox 后仍然对齐。该面板不再显示版本信息。
- 颜色选择为完全自绘的取色弹窗：饱和度 / 明度色板、色相条、12 个常用色和 HEX 输入框，实时预览并可通过“确定 / 取消”提交，替代 Qt 内置的 `QColorDialog`。
- 内嵌字幕轨在打开媒体时后台扫描并加入字幕菜单。

## 覆盖式控制栏与播放列表

- **覆盖式布局**：视频渲染区域铺满到窗口底部，底部控制栏不再占用独立区域，而是透明浮层叠在画面之上；展开播放列表时控制栏宽度自动让出面板，避免被遮挡。
- **自动隐藏**：播放中鼠标静止约 2.5 秒后控制栏淡出，移动鼠标即浮现；全屏时同时隐藏鼠标指针，退出全屏恢复常驻逻辑。
- **层级**：播放列表 > 控制栏 > 字幕 > Toast；字幕绘制在控制栏之上，半透明工具栏不会遮住字幕。
- **播放/暂停按钮**：无实底，仅白色三角形/暂停图标，hover 时出现 6% 白色圆形高亮，图标尺寸加大到 24px。
- **视频列表面板**：
  - 标题显示“视频列表 · 数量”，数量随添加 / 清空实时更新。
  - 顶部按钮：添加（下拉“添加文件 / 添加目录 / 添加视频地址”，地址只加入列表不立即播放；添加目录会追加到现有列表并去重，不会清空原有条目）、排序（名称升序 / 降序，自然排序）、播放类型（顺序 / 列表循环 / 单个循环 / 单个播放 / 随机，菜单勾选当前模式并显示对应图标）、清空。
  - 支持剧集 / 多 P 分组：双击分组项展开或收起剧集，点击单集即可播放；勾选多集后可批量下载，也可一键下载整组。
  - 移除单个视频：鼠标悬停行时右侧出现删除按钮，点击即移除；也可选中行后按 `Delete`，或右键“从列表移除”。
  - 站点地址加入后先显示站点占位名（分集则直接使用分集标题），标题解析完成自动替换为原视频标题，并持久化到 `QSettings` 的 `playlist/titles`。
  - 左侧边缘垂直居中提供 30×96 折叠手柄；展开态箭头朝外且默认半透明、悬停高亮，折叠态箭头朝内，折叠后手柄默认隐藏、鼠标进入窗口才浮出。
  - 折叠状态持久化在 QSettings 的 `ui/playlistCollapsed`，折叠/展开带 200ms 宽度动画，展开后视频区域自动让出面板宽度。
  - 列表行使用统一不透明行底，正常 / 悬停 / 播放中三态互斥绘制，避免文字重影与滚动残影。

## 自绘打开文件对话框

`FileDialog` 完全替代 `QFileDialog`，无边框、暗色、圆角：

- 自绘标题栏，可拖动、可关闭。
- 左侧位置栏：桌面 / 下载 / 视频 / 主目录 / 各磁盘，线性图标 + 圆角选中块，行高 44px。
- 顶部面包屑胶囊：点击任意层级直接跳转；路径过深时显示“首段 … 末三段”，避免胶囊重叠；`↑` 按钮返回上级（Backspace）。
- 文件列表：自绘 delegate，行高固定 44px（按 DPI 换算为整数、`sizeHint` 与 `gridSize` 一致），主文字 14px、副信息 12px；文件夹与视频使用统一尺寸线性图标；悬停浅高亮、选中紫色描边块；滚动条细化。
- 支持类型过滤、多选、双击进入目录、回车确认、`Ctrl+A` 全选；空目录显示“此文件夹没有可用的视频文件”。
- 点击“选择文件夹”切换到目录模式，确认后扫描该目录内所有视频并追加到现有播放列表（可选递归子目录、自动去重），按文件名自然排序，原有条目保持不变。

## 网络链接与粘贴播放

- **剪贴板监听**：监听 `QClipboard::dataChanged`，识别 http/https 下以 mp4 / flv / ts / m3u8 / m3u 等扩展名结尾的公开直链，以及 YouTube、B 站、爱奇艺、腾讯视频、优酷的视频页链接；窗口可见时弹出可点击的 Toast“检测到视频链接，是否播放？”，点击即加入播放列表并播放，同一链接不会重复打扰。
- **YouTube 直接播放**：支持 `youtube.com/watch?v=…`、`youtu.be/…`、`/shorts/…`、`/live/…`、`/embed/…` 形式。国内网络需要代理才能访问 YouTube，程序会自动按「环境变量 → Windows 系统代理 → 常见本地端口（7890 / 7897 / 10809 / 1080 等）」探测一个真正能连通的代理，并让解析与播放走同一个出口（代理地址带出口 IP 签名，混用会 5xx），无需手动配置；没有可用代理时给出明确提示。调用随应用打包的 `tools/yt-dlp.exe`（2026.11.23）解析公开视频：有音视频合流格式时直接把流地址交给现有 FFmpeg 播放器；只有分离的音视频流（DASH）时，用随包 `ffmpeg.exe` 下载并合并为本地缓存（默认 7 天清理），再按本地文件播放；默认限制到 480p 并在 Toast 中显示下载百分比，避免 4K 视频整段下载过久。yt-dlp 解压与合并缓存会自动选择剩余空间充足的磁盘（系统盘写满时不再报 PYI 解压错误），也可用 `MATRIXPLAYER_CACHE_DIR` 环境变量指定。标题栏与播放列表显示原视频标题。不传 Cookie、不展开播放列表；遇到登录 / 会员 / 私享 / 机器人校验等提示时只给出“在原平台观看”，不做任何绕过。
- **国内长视频平台**：支持 `iqiyi.com` / `iq.com`、`v.qq.com`、`youku.com` 的视频页识别。实际情况取决于上游 yt-dlp 的解析能力（2026.11.23 版本）：
  - **腾讯视频**：单集页 `/x/page/<vid>.html`、带集号的 `/x/cover/<cid>/<vid>.html` 可以解析，播放器直接播放合流的 HLS，秒开且可拖动；只带 `cid` 的专辑页 `/x/cover/<cid>.html` 会读取公开剧集编号并在播放列表中展开，单集解析后播放。会员 / 付费剧集拿不到地址，只提示“该内容需在原平台观看”。
  - **爱奇艺**：官网播放页已改为纯 JS 渲染，HTML 里没有播放数据，yt-dlp 取不到地址（上游 issue #10580 长期未修），所以播放器自己走官方取流链路：用搜索引擎 UA 抓服务端渲染页还原 `tvId`，再自算 `authKey` / `vf` 调 dash 接口，响应里的 m3u8 清单交给 FFmpeg 播放（免费集可直接看，可拖动、有总时长）。专辑页 `a_xxx.html` 会列出全部剧集并显示剧集名；会员 / 付费集的 dash 不返回清单，只提示“该内容需在原平台观看”，不做任何绕过。
  - **优酷**：匿名请求会被判为“客户端无权播放”（error -6004），需要账号鉴权，同样只给出提示。
  - 如需用**自己账号**看会员内容：把浏览器导出的 `cookies.txt`（Netscape 格式）放到 `MatrixPlayer.exe` 同目录，播放器会自动带上 `--cookies` 调用 yt-dlp；不放置则保持匿名访问。Cookie 只在本机传给 yt-dlp，不做上传。
  - B 站多 P 视频可在播放列表分组中展开；番剧 / 影视（`/bangumi/play/ep…`、`ss…`）也能识别，免费集可直接播放，会员集需要 Cookie。需要登录、会员、付费或 DRM 的内容一律只提示，不做任何绕过。
- **清晰度切换**：播放站点视频时，控制栏“自动 / 360p / 480p / 720p / 1080p / 最高”按钮与视频右键菜单 →“清晰度”可选目标画质。选择更高画质会重新解析并按新画质重新缓冲（覆盖旧缓存），随后回到切换前的时间点继续播放；本地文件与普通直链显示“仅站点视频支持切换清晰度”。
- **边下边播**：站点视频下载期间即可播放，状态提示会显示已缓冲大小；容器总时长来自解析结果，进度条可显示长度。管道容器本身不能随机 seek，但进度条仍可拖动：下载完成前拖动（或按 ←/→ 快进）会记住目标位置，缓冲一完成就自动切换到已下载的本地文件并跳到该位置；下载完成后拖动则直接切换并续播，此后可自由拖动。
- **Ctrl+V / Ctrl+U**：`Ctrl+V` 直接播放剪贴板中的可播放链接；`Ctrl+U` 或右键菜单“打开网络链接…”打开统一 URL 输入框，自动判断直链 / HLS / 站点视频页 / 分享页；站点视频会先探测分集并加入可展开的播放列表项。输入省略协议时按 `https://` 补全。
- **下载**：控制栏下载按钮、视频右键菜单“下载本视频…”、播放列表右键同名菜单，或 `Ctrl+D`。站点视频与直链由 yt-dlp 下载并合并到用户选定的文件（默认放在系统“视频”目录、以视频标题命名，`.mp4` 时优先选 avc1 + m4a 保证兼容，`.mkv` 可容纳任意编码），本地文件直接复制；下载进度显示在 Toast 中，下载与当前播放互不影响，失败时保留可读原因。展开的剧集分组支持勾选多集下载或一键下载全部，批量任务逐集执行并汇总成功 / 失败数量。
- **直链与 HLS**：带视频扩展名的直链和 `.m3u8 / .m3u` 直接交给现有 FFmpeg 解复用与网络播放链路，播放、暂停、倍速、音量逻辑保持一致。打开 http(s) 地址时设置 `reconnect`、`reconnect_streamed`、`reconnect_delay_max`、`rw_timeout`，由 FFmpeg 协议栈负责缓冲与断线重连。
- **进度条禁用**：`Demuxer::isSeekable()` 在时长未知（如直播 HLS）或容器声明 `AVFMTCTX_UNSEEKABLE` 时返回 false；`PlayerEngine` 通过 `seekableChanged` 通知控制栏与快捷键禁用 seek，避免拖动后卡死。可 seek 的网络媒体与本地文件行为一致。边下边播是例外：管道容器虽然不可 seek，滑块仍保持可拖，拖动会记住目标位置，等缓冲完成后切到本地文件再跳（见上文「边下边播」）。
- **分享页**：非媒体扩展名的链接按网页处理。`QNetworkAccessManager` 发起一次普通 GET（不执行 JavaScript、不携带登录 Cookie），解析 `<title>`、`og:title`、`og:image` 等公开 meta，弹出带封面与标题的预览卡片，并提供“在浏览器打开”。若响应头本身是 `video/*`、`audio/*`、`mpegurl`，或正文就是 `#EXTM3U` 播放列表，则视为公开直链直接播放。
- **边界**：不解析网页里的播放地址，不携带登录态，不绕过付费墙、会员校验、DRM 或加密。遇到 401/403 或页面出现会员 / 付费 / 登录 / DRM 等标记时，明确提示“该内容需在原平台观看”，只保留“在浏览器打开”，不尝试任何解析或绕过。

## 窗口拖动、缩放与最大化

- **拖动**：无边框窗口下单一路径处理——标题栏、顶部空白、视频画面区域按下后记录全局坐标与窗口 frameGeometry，移动超过 4px 阈值即用全局坐标差值 `move()` 窗口；视频区事件由主窗口 eventFilter 统一接管，拖动结束会取消待处理点击，避免误触暂停。
- **缩放**：四边与四角热区 9px，角区光标为 `SizeFDiagCursor` / `SizeBDiagCursor`，与边缘缩放一致，通过 `QWindow::startSystemResize` 实现。
- **最大化 / 还原**：普通状态下持续记录最近一次 geometry；最大化后还原精确回到原位置与尺寸；最大化状态下拖动会先还原再按鼠标相对位置跟手；全屏与最大化状态互不污染；高 DPI / 多屏下按全局坐标与可用屏幕区域修正。
- **双击标题栏**切换最大化 / 还原。

## 快捷键

采用 QQ 影音键位习惯，视频窗口内忽略按键自动重复并屏蔽输入法拦截；可在右键菜单 / 设置中查看完整列表。

| 按键 | 功能 |
| --- | --- |
| 空格 | 播放 / 暂停 |
| ← / → | 快退 / 快进 5 秒 |
| Shift+← / Shift+→ | 快退 / 快进 30 秒 |
| ↑ / ↓ | 音量 +5% / -5% |
| M | 静音开关 |
| F / 双击画面 | 全屏切换 |
| Esc | 退出全屏 / 关闭浮层 |
| Ctrl+O | 打开文件 |
| Ctrl+F | 打开文件夹 |
| Ctrl+U | 打开网络链接 |
| Ctrl+M | 输入磁力链接播放 |
| Ctrl+V | 粘贴链接并播放 |
| Ctrl+L | 显示 / 隐藏播放列表 |
| Ctrl+0 | 恢复 1.0× 速度 |
| [ / ] | 减速 / 加速 |
| N / PageDown | 下一曲 |
| P / PageUp | 上一曲 |
| S | 截图保存 PNG |
| Delete | 停止播放 |
| 滚轮 | 调节音量 |
| Ctrl+滚轮 | 调节进度 |
| Ctrl+Alt+W | 退出动态壁纸（全局快捷键） |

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
- `IntroScreen` 是一个 5.4 秒的 QPainter 时间线：粒子汇聚、Logo 旋转缩放、逐字标题、副标题、光扫、进度线；点击、Esc、Space、Enter 可跳过。
- **默认不播放开场**：设置项 `ui/showIntro`（默认 `false`）决定启动时是否播放开场动画；在设置中开启后仍完整播放，可随时跳过。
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

## qmake 工程

根目录提供与 CMake 同步的 [MatrixPlayer.pro](MatrixPlayer.pro)，可直接用 Qt Creator 打开：

- 包含全部 `src` 源文件 / 头文件与 `resources/resources.qrc`；
- 通过环境变量 `FFMPEG_ROOT`、`SDL2_ROOT` 指定依赖目录（默认 `D:/Pocs/ffmpeg`、`D:/Pocs/_deps/SDL2`）；
- Windows 链接 FFmpeg 与 SDL2，并追加 `user32/gdi32/shell32/winmm/ole32`；macOS 追加 VideoToolbox / CoreMedia 等 framework；Linux 使用系统 `-lav*` 与 `-lSDL2`；
- 产物输出到 `bin/`，链接后自动复制 FFmpeg/SDL2 DLL 并执行 `windeployqt`；
- 已实测 `qmake MatrixPlayer.pro && nmake release` 构建通过。

命令行构建：

```powershell
qmake MatrixPlayer.pro
nmake release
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

## NSIS 安装包

安装包由 `installer/MatrixPlayer.nsi` 与自绘安装器 `installer/setupui` 组成，一键构建：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build_installer.ps1
```

流程：构建并部署 `dist\MatrixPlayer` → 构建 Qt 自绘安装器并 windeployqt → 用 NSIS 生成 `dist\MatrixPlayer-Setup-1.0.9.exe`。

- 安装界面完全自绘：暗色面板、圆角、自绘标题栏与按钮；单页布局，包含品牌 Logo、产品简介、自动轮播的功能展示、安装目录选择与居中的「立即安装」按钮。安装过程中显示固定在窗口底部的「取消安装」按钮；完成后进入成功页，显示成功图标与「恭喜你，安装完成」，默认勾选「立即启动」，点「完成」时按勾选状态启动播放器或直接关闭窗口。
- 默认安装目录 `$PROGRAMFILES64\MatrixPlayer`；普通用户权限不足时回退到 `$LOCALAPPDATA\MatrixPlayer`，显式 `/D=` 指定其他目录时保持用户选择。
- 创建桌面与开始菜单快捷方式，附带卸载程序。
- 支持静默安装：`MatrixPlayer-Setup-1.0.9.exe /S`（可加 `/D=目标目录`）。

## 打包注意事项

- **Qt 平台插件**：必须包含 `platforms\qwindows.dll`，否则会报“找不到 Qt platform plugin windows”。`windeployqt` 会自动处理，手工复制 DLL 时不要只拷 `Qt6Core.dll`。
- **FFmpeg DLL 版本**：exe 链接的是 `avcodec-63 / avformat-63 / avutil-61 / swscale-10 / swresample-7`，发布时必须使用同一构建的 DLL，不能混用其他大版本。
- **MSVC 运行库**：目标机器未安装 VC++ 2015-2022 Redistributable 时，需附带 `vc_redist.x64.exe`（windeployqt 已复制）或让安装器静默安装。
- **许可证**：本项目为 GPLv3；所使用的 FFmpeg 为 GPL 构建，分发时需一并提供许可证文本与对应源码获取方式。
- **cookies.txt（可选）**：不要把任何 Cookie 打进安装包。用户想用自己账号看会员内容时，自行把浏览器导出的 `cookies.txt`（Netscape 格式）放在 `MatrixPlayer.exe` 同目录即可生效，删除后恢复匿名访问。
- **安装器**：使用 `installer/MatrixPlayer.nsi` + `installer/setupui` 的自绘暗色安装器，打包 `dist\MatrixPlayer` 整个目录，创建桌面/开始菜单快捷方式与卸载程序；入口脚本为 `scripts/build_installer.ps1`。
- **代码签名**：对外分发前对 exe 与安装包签名，避免 SmartScreen 拦截。
- **不要打包**开发用的 `include/`、`lib/`、PDB（除非需要调试符号），只保留运行期 DLL 与插件目录。

## 尚未实现

以下功能尚未接入，README 不将其列为已支持：

- 录制当前播放为文件、GIF 导出；
- 需登录、会员、付费或 DRM 的内容解析与播放（仅提示在原平台观看），以及任何绕过行为。
- 站点视频的边下边播依赖 yt-dlp 先解析出流地址（约 3–5 秒），解析期间显示“正在缓冲”；网络速度低于码率时仍会卡顿，可降低清晰度。YouTube 接口变更后需要更新随包的 `tools/yt-dlp.exe`。

## 开源组件与致谢

本项目站在众多开源项目的肩膀上，在此向它们的作者与维护者致谢。

| 组件 | 用途 | 许可证 |
| --- | --- | --- |
| [yt-dlp](https://github.com/yt-dlp/yt-dlp) | 解析 B 站、YouTube、爱奇艺、腾讯视频、优酷等站点视频页，取得可播放的流地址 | Unlicense（公共领域） |
| [FFmpeg](https://ffmpeg.org/) | 解封装、解码、HLS 播放与音视频合流 | GPLv3（BtbN gpl-shared 构建） |
| [Qt 6](https://www.qt.io/) | 窗口、控件、网络与多线程基础设施 | LGPLv3（动态链接） |
| [SDL2](https://www.libsdl.org/) | 音频输出与重采样 | zlib |

### yt-dlp

- **作用**：项目随包提供 `tools/yt-dlp.exe`（2026.11.23），在解析站点视频时以子进程方式调用它。B 站、YouTube、爱奇艺、腾讯视频、优酷的视频页由 yt-dlp 提取标题、分集与可播放的流地址，再交给现有的 FFmpeg / Qt 播放链路，因此播放器本身不重复实现各站点的私有接口。
- **使用方式**：解析出音视频合流地址时直接把 URL 交给 FFmpeg；只有分离的 DASH 音视频流时，由随包 `ffmpeg.exe` 下载并合并到本地缓存后再播放。清晰度切换与下载功能复用同一次解析结果。默认匿名访问，只有用户自行把 `cookies.txt` 放到程序目录时才会以 `--cookies` 传入，Cookie 不会上传。
- **边界**：只解析公开内容，不展开播放列表，不绕过登录、会员、付费或 DRM；遇到这类内容时仅提示“在原平台观看”。
- **校验与更新**：随包可执行文件的摘要见 `tools/SHA2-256SUMS`；上游发版后替换 `tools/yt-dlp.exe` 即可跟进站点接口变化。
- **致谢**：感谢 yt-dlp 的作者与社区志愿者长期维护海量站点的解析规则。没有这个项目，本播放器无法以如此低的成本支持 B 站 / YouTube 等站点视频。

## 打赏支持

如果 MatrixPlayer 对你有帮助，欢迎使用支付宝扫码打赏，支持项目持续维护。

<img src="screenshots/alipay-qr.png" alt="支付宝打赏二维码" width="240">

## 许可证

本项目以 **GNU General Public License v3.0** 发布，完整协议见根目录 [LICENSE](LICENSE)。

```
MatrixPlayer is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
```

本项目使用的 FFmpeg（BtbN gpl-shared 构建）同样以 GPL 兼容方式分发；Qt 6 以 LGPLv3 提供，动态链接使用。随包分发的 `tools/yt-dlp.exe` 来自 [yt-dlp](https://github.com/yt-dlp/yt-dlp) 官方发布（Unlicense，公共领域），校验文件为同目录的 `SHA2-256SUMS`。
