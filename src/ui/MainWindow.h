#pragma once

#include "core/PlayerEngine.h"
#include "core/PlaylistManager.h"
#include "core/UrlResolver.h"

#include <QByteArray>
#include <QHash>
#include <QMainWindow>
#include <QString>

#include <atomic>
#include <memory>

class AdOverlay;
class ControlBar;
class EmptyState;
class IconButton;
class PlaylistPanel;
class SettingsPanel;
class SubtitleOverlay;
class TitleBar;
class Toast;
class VideoRender;
class WallpaperWindow;
class QTimer;
class QMenu;
class QImage;
class QGraphicsOpacityEffect;
class QPropertyAnimation;
class QSystemTrayIcon;
class QAction;
class QShowEvent;
class QVBoxLayout;
class QThreadPool;
class UrlResolver;
class TorrentEngine;

class QVariantAnimation;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    void openPath(const QString& path);
    void openPath(const QString& path, bool directHls);
    // 种子 / 磁力链接：加入播放列表分组，边下边播。
    void playTorrent(const QString& source, int fileIndex = -1);
    void playTorrentFile(const QString& token, const QString& title);
    bool enterWallpaperMode();
    void exitWallpaperMode(bool showWindow = true);
    bool isWallpaperMode() const { return m_wallpaperMode; }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void changeEvent(QEvent* event) override;
    void moveEvent(QMoveEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void buildUi();
    void createShortcuts();
    void connectEngine();
    void restoreSettings();
    void saveSettings();

    void openFileDialog();
    void rememberNormalGeometry();
    void updatePlaylistHandle();
    void updateWindowRounding();
    void openFolderDialog();
    void pasteClipboardUrl();
    void openUrlDialog(bool addOnly = false);
    // 输入磁力链接的弹窗：确认后直接交给 BT 引擎边下边播。
    void openMagnetDialog();
    void handleUrl(const QString& text);
    void addUrl(const QString& text);

    // 站点链接：先探测分集，有多集时弹出分集列表。
    enum class SiteIntent { Play, Add, Expand };
    void requestSiteEpisodes(const QString& pageUrl, SiteIntent intent);
    void handleSiteEpisodes(const QString& pageUrl, const QString& playlistTitle,
                            const QList<UrlResolver::Episode>& episodes);
    void resolveAndPlaySite(const QString& pageUrl, const QString& title);
    void addSiteUrlToPlaylist(const QString& pageUrl, const QString& title);
    void addSiteEpisodeGroup(const QString& pageUrl, const QString& title,
                             const QList<UrlResolver::Episode>& episodes);
    void playSiteEpisode(const UrlResolver::Episode& episode);
    // 剧集顺序播放：返回当前正在播放的剧集页地址（不在分集组里则为空）。
    QString currentEpisodePage() const;
    // 在当前剧集所属分集组里切上一集 / 下一集。
    enum class EpisodeStep { NotInGroup, Moved, AtBoundary };
    EpisodeStep playAdjacentEpisode(bool forward);
    // 直接播放剧集：解析后开播，不往播放列表写入条目。
    void playDirectEpisode(const QString& pageUrl, const QString& title);
    // 解析完成后的直接开播（保留边下边播 / 时长 / 标题状态，但不占用列表项）。
    void playDirectResolved(const QString& path);
    void onClipboardChanged();
    void showUrlPreview(const QString& title, const QString& notice, const QImage& cover,
                        const QString& pageUrl);
    void showShortcutHelp();
    void addFilesAndPlay(const QStringList& files, const QString& preferred = QString());
    void playIndex(int index);
    void playResolved(int index, const QString& path);
    void playDirect(const QString& path, const QString& title);
    void playNext();
    void playPrevious();
    void stopPlayback();
    void stopPlaybackInternal(bool keepReplayMedia);
    bool replayCurrentMedia();
    void togglePlayPause();
    void seekRelative(qint64 deltaMs);
    // 下载当前视频：站点 / 直链交给 yt-dlp，本地文件直接另存一份。
    void downloadCurrentMedia();
    // 本地文件另存：复制放到后台线程，避免大文件拷贝时主窗口卡死。
    void startLocalFileCopy(const QString& source, const QString& target);
    void downloadEpisodes(const QList<UrlResolver::Episode>& episodes);
    void startNextEpisodeDownload();

    void cycleLoopMode();
    void updateLoopUi();
    void togglePlaylist();
    void setPlaylistVisible(bool visible);
    void setPlaylistCollapsed(bool collapsed, bool animate = true);
    // 拖动播放列表左边界调整宽度（拖动状态在 eventFilter 中维护）。
    void finishPlaylistResize();
    // 分隔条光标反馈：只用全局光标位置重算，不依赖 MouseMove
    // （很多子控件未开 mouseTracking，鼠标移过去时 Qt 不投递 MouseMove）。
    void updatePlaylistResizeCursor();
    void endPlaylistResize(bool saveWidth);
    int clampPlaylistWidth(int width) const;
    void toggleFullscreen();
    void setFullscreen(bool fullscreen);
    void toggleMaximized();

    void showSpeedMenu(const QPoint& globalPos);
    void showQualityMenu(const QPoint& globalPos);
    void applyQuality(int quality);
    void populateQualityMenu(QMenu* menu);
    QString qualityLabel(int quality) const;
    bool currentSiteSupportsQuality() const;
    void storeSiteTitle(const QString& url, const QString& title);
    void showAudioMenu(const QPoint& globalPos);
    void showSubtitleMenu(const QPoint& globalPos);
    void populateAudioMenu(QMenu* menu);
    void populateSubtitleMenu(QMenu* menu);
    void showPlaylistItemMenu(int index, const QPoint& globalPos);
    void showVideoContextMenu(const QPoint& globalPos);
    void showSettingsPanel();

    void takeScreenshot();
    void handlePlaybackFinished();
    void handleMediaOpened(const MediaInfo& info);
    // 边下边播的缓冲完成后再拖动：切到已下载的本地文件，从目标位置继续。
    void switchToStreamCache(qint64 positionMs);
    void handleVideoFrame(const QImage& image, double aspect);
    void toggleWallpaperMode();
    void createWallpaperTray();
    void updateSubtitleUi();
    void updatePlaylistUi();
    void updateOverlayTime();

    void showToast(const QString& text);
    void showControls();
    void hideControls();
    void restartHideTimer();

    QString progressKey(const QString& path) const;
    qint64 loadResumePosition(const QString& path) const;
    void saveProgress() const;

    void positionOverlays();

    PlayerEngine m_engine;
    PlaylistManager m_playlistModel;

    QWidget* m_body = nullptr;
    QVBoxLayout* m_rootLayout = nullptr;
    VideoRender* m_video = nullptr;
    SubtitleOverlay* m_subtitleOverlay = nullptr;
    EmptyState* m_emptyState = nullptr;
    TitleBar* m_titleBar = nullptr;
    PlaylistPanel* m_playlistPanel = nullptr;
    ControlBar* m_controlBar = nullptr;
    SettingsPanel* m_settingsPanel = nullptr;
    Toast* m_toast = nullptr;
    // 播放时浮在画面右下角的广告卡片，可手动关闭。
    AdOverlay* m_adOverlay = nullptr;
    UrlResolver* m_urlResolver = nullptr;
    // 种子 / 磁力链接：顺序下载 + 边下边播。
    TorrentEngine* m_torrent = nullptr;
    QString m_torrentSource;
    int m_pendingTorrentFileIndex = -1;
    // 当前种子给出的本地流地址（playDirect 里用来区分「种子自己的流」和别的直链）。
    QString m_torrentStreamUrl;
    QString m_lastClipboardUrl;
    QString m_pendingClipboardUrl;
    QString m_pendingMediaTitle;
    QString m_directSitePlayUrl;
    // 正在播放的是「不进播放列表」的媒体（如 HLS m3u8），播完不自动跳列表下一集。
    bool m_directPlayback = false;
    // 正在等待解析结果的「不进播放列表」剧集。
    bool m_directEpisodePlay = false;
    // 当前直接播放的剧集页面地址（清晰度切换时重新解析用）。
    QString m_directEpisodeUrl;
    QString m_directEpisodeTitle;
    // 当前正在播放的显示标题（切到本地缓存重开时用来还原）。
    QString m_currentMediaTitle;
    // 自然播放结束后保留「当前视频」，点播放按钮可直接重播；主动停止时清空。
    struct ReplayMedia {
        int playlistIndex = -1;
        QString path;
        QString title;
        QString episodeUrl;
        QString episodeTitle;
        bool isValid() const {
            return playlistIndex >= 0 || !path.isEmpty() || !episodeUrl.isEmpty();
        }
        void clear() { *this = ReplayMedia{}; }
    };
    ReplayMedia m_replayMedia;
    // 边下边播的容器没有总时长，解析阶段拿到的时长在 open 前交给引擎。
    qint64 m_pendingDurationMs = 0;
    // 当前播放的是不是“边下边播”的本地管道（缓冲完成后可换成本地文件拖动）。
    bool m_streamingPlayback = false;
    QString m_streamCachePath;
    // 缓冲完成信号属于哪个页面链接：避免上一个视频的完成通知污染新请求，
    // 也避免「下载已先完成、pageReady 后到」时把缓存路径误清空。
    QString m_streamCachePageUrl;
    // 缓冲期间用户拖动 / 快进的目标位置，等下载完成后切到本地文件再跳。
    qint64 m_pendingStreamSeekMs = -1;
    int m_pendingPlayIndex = -1;
    SiteIntent m_siteIntent = SiteIntent::Play;
    QString m_pendingSiteRequestUrl;
    // 站点视频标题缓存：key 为规范化后的页面链接（YouTube / B 站），持久化到 QSettings。
    QHash<QString, QString> m_urlTitles;
    QString m_pendingTitleToastUrl;
    QList<UrlResolver::Episode> m_batchDownloadEpisodes;
    QString m_batchDownloadDirectory;
    int m_batchDownloadIndex = 0;
    int m_batchDownloadSuccesses = 0;
    int m_batchDownloadFailures = 0;
    QString m_batchDownloadFirstError;
    bool m_batchDownloadActive = false;
    // 本地文件另存：后台复制任务与取消标记（主窗口关闭时用来尽快退出）。
    QThreadPool* m_localCopyPool = nullptr;
    std::shared_ptr<std::atomic_bool> m_localCopyCancel;
    bool m_localCopyActive = false;
    // 清晰度：0 = 自动（480p 以内），>0 = 指定高度，-1 = 最高画质。
    int m_videoQuality = 0;
    qint64 m_qualitySeekMs = -1;
    bool m_qualityAutoplay = true;
    bool m_switchingQuality = false;
    WallpaperWindow* m_wallpaperWindow = nullptr;
    QSystemTrayIcon* m_trayIcon = nullptr;
    QMenu* m_trayMenu = nullptr;
    QAction* m_trayAudioAction = nullptr;
    QAction* m_trayPlayAction = nullptr;
    QTimer* m_uiTimer = nullptr;
    QTimer* m_hideTimer = nullptr;
    QTimer* m_saveTimer = nullptr;

    // 窗口状态机：Normal / Maximized / FullScreen 单一来源，避免多个布尔标志互相覆盖。
    enum class WindowState { Normal, Maximized, FullScreen };
    WindowState m_windowState = WindowState::Normal;
    WindowState m_stateBeforeFullscreen = WindowState::Normal;
    bool isFullscreenState() const { return m_windowState == WindowState::FullScreen; }
    void applyWindowState(WindowState state);
    // 最大化判定：状态机 / Qt 标志 / 系统 IsZoomed 任一成立即可，
    // 避免全屏往返后 Qt 标志丢失导致「还原」被当成「最大化」。
    bool isZoomedState() const;
    bool isNativeMaximized() const;
    // 「还原」时的目标几何：优先 Qt 记录的普通几何，其次是自己的快照，
    // 都没有就给一个居中的默认尺寸。
    QRect restoreTargetGeometry() const;
    // 窗口状态切换过程中屏蔽普通几何快照，防止把全屏/最大化尺寸记成普通尺寸。
    bool m_windowTransition = false;

    bool m_playlistVisible = true;
    bool m_playlistVisibleBeforeFullscreen = true;
    bool m_showIntro = false;
    bool m_scrubbing = false;
    qint64 m_scrubPosition = 0;
    qint64 m_pendingResumeMs = 0;
    bool m_pendingResume = false;
    bool m_closing = false;
    bool m_wallpaperMode = false;
    bool m_mutedBeforeWallpaper = false;

    // 手动拖动窗口（startSystemMove 不可靠时的兜底路径）。
    bool m_dragCandidate = false;
    bool m_dragActive = false;
    QPoint m_dragStartGlobal;
    QPoint m_dragStartFrame;
    QObject* m_dragSource = nullptr;

    int m_playlistWidth = 320;
    // 用户拖出的宽度：折叠再展开、重启后都按它恢复。
    int m_playlistPreferredWidth = 320;
    bool m_playlistCollapsed = false;
    QVariantAnimation* m_playlistAnim = nullptr;
    QTimer* m_expandHideTimer = nullptr;
    IconButton* m_playlistHandle = nullptr;
    // 播放列表左边缘的拖动分隔条。
    QWidget* m_playlistGrip = nullptr;
    bool m_playlistResizing = false;
    bool m_playlistResizeCursorActive = false;
    int m_resizeStartGlobalX = 0;
    int m_resizeStartWidth = 0;
    bool m_handleHoverShown = false;
    QRect m_lastNormalGeometry;
    bool m_hasNormalGeometry = false;
};
