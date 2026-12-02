#pragma once

#include "core/PlayerEngine.h"
#include "core/PlaylistManager.h"

#include <QByteArray>
#include <QMainWindow>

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
class QGraphicsOpacityEffect;
class QPropertyAnimation;
class QSystemTrayIcon;
class QAction;
class QShowEvent;
class QVBoxLayout;

class QVariantAnimation;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    void openPath(const QString& path);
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
    void showShortcutHelp();
    void addFilesAndPlay(const QStringList& files, const QString& preferred = QString());
    void playIndex(int index);
    void playNext();
    void playPrevious();
    void stopPlayback();
    void togglePlayPause();
    void seekRelative(qint64 deltaMs);

    void cycleLoopMode();
    void updateLoopUi();
    void togglePlaylist();
    void setPlaylistVisible(bool visible);
    void setPlaylistCollapsed(bool collapsed, bool animate = true);
    void toggleFullscreen();
    void setFullscreen(bool fullscreen);
    void toggleMaximized();

    void showSpeedMenu(const QPoint& globalPos);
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
    WallpaperWindow* m_wallpaperWindow = nullptr;
    QSystemTrayIcon* m_trayIcon = nullptr;
    QMenu* m_trayMenu = nullptr;
    QAction* m_trayAudioAction = nullptr;
    QTimer* m_uiTimer = nullptr;
    QTimer* m_hideTimer = nullptr;
    QTimer* m_saveTimer = nullptr;

    // 窗口状态机：Normal / Maximized / FullScreen 单一来源，避免多个布尔标志互相覆盖。
    enum class WindowState { Normal, Maximized, FullScreen };
    WindowState m_windowState = WindowState::Normal;
    WindowState m_stateBeforeFullscreen = WindowState::Normal;
    bool isFullscreenState() const { return m_windowState == WindowState::FullScreen; }
    void applyWindowState(WindowState state);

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
    bool m_playlistCollapsed = false;
    QVariantAnimation* m_playlistAnim = nullptr;
    QTimer* m_expandHideTimer = nullptr;
    IconButton* m_playlistHandle = nullptr;
    bool m_handleHoverShown = false;
    QRect m_lastNormalGeometry;
    bool m_hasNormalGeometry = false;
};
