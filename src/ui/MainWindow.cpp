#include "ui/MainWindow.h"

#include "core/FFmpegUtils.h"
#include "core/SubtitleOverlay.h"
#include "core/SubtitleService.h"
#include "core/VideoRender.h"
#include "platform/WallpaperMode.h"
#include "ui/BrandLogo.h"
#include "ui/ControlBar.h"
#include "ui/EmptyState.h"
#include "ui/FileDialog.h"
#include "ui/I18n.h"
#include "ui/IconButton.h"
#include "ui/PlaylistPanel.h"
#include "ui/SettingsPanel.h"
#include "ui/Theme.h"
#include "ui/TitleBar.h"
#include "ui/Toast.h"
#include "ui/WallpaperWindow.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QWheelEvent>
#include <QCursor>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QGraphicsOpacityEffect>
#include <QPropertyAnimation>
#ifdef Q_OS_WIN
#include <dwmapi.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <QFont>
#include <QGuiApplication>
#include <QImage>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QPalette>
#include <QScreen>
#include <QSettings>
#include <QSlider>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QUrl>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <QVector>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <functional>

#ifdef Q_OS_WIN
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace {

constexpr int PlaylistWidth = 320;
constexpr int ControlBarHeight = 92;
#ifdef Q_OS_WIN
constexpr int WallpaperHotkeyId = 0xB001;
#endif

QString videoDialogFilter()
{
    return QStringLiteral("视频文件 (%1);;所有文件 (*)")
        .arg(PlaylistManager::videoFilters().join(QLatin1Char(' ')));
}

void styleDialog(QFileDialog& dialog)
{
    dialog.setOption(QFileDialog::DontUseNativeDialog, true);
}

void logDragEvent(const QString& message)
{
    QFile file(QDir::tempPath() + QStringLiteral("/matrixplayer_drag.log"));
    if (!file.open(QIODevice::Append | QIODevice::Text))
        return;
    QTextStream stream(&file);
    stream << QDateTime::currentDateTime().toString(QStringLiteral("hh:mm:ss.zzz")) << ' '
           << message << '\n';
}

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("MatrixPlayer"));
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, false);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setAttribute(Qt::WA_InputMethodEnabled, false);
    setAutoFillBackground(true);
    QPalette opaquePalette = palette();
    opaquePalette.setColor(QPalette::Window, QColor(8, 9, 13));
    setPalette(opaquePalette);
    setMinimumSize(880, 560);
    resize(1280, 780);
    setAcceptDrops(true);
    setMouseTracking(true);

    buildUi();
    connectEngine();
    restoreSettings();

    m_uiTimer = new QTimer(this);
    m_uiTimer->setInterval(40);
    connect(m_uiTimer, &QTimer::timeout, this, &MainWindow::updateOverlayTime);
    m_uiTimer->start();

    m_hideTimer = new QTimer(this);
    m_hideTimer->setSingleShot(true);
    m_hideTimer->setInterval(2800);
    connect(m_hideTimer, &QTimer::timeout, this, &MainWindow::hideControls);

    m_saveTimer = new QTimer(this);
    m_saveTimer->setInterval(5000);
    connect(m_saveTimer, &QTimer::timeout, this, &MainWindow::saveProgress);
    m_saveTimer->start();

    qApp->installEventFilter(this);
    createShortcuts();
    showControls();
    updatePlaylistUi();
}

MainWindow::~MainWindow()
{
#ifdef Q_OS_WIN
    UnregisterHotKey(reinterpret_cast<HWND>(winId()), WallpaperHotkeyId);
#endif
    qApp->removeEventFilter(this);
}

void MainWindow::showEvent(QShowEvent* event)
{
    QMainWindow::showEvent(event);
#ifdef Q_OS_WIN
    static bool hotkeyRegistered = false;
    if (!hotkeyRegistered) {
        hotkeyRegistered =
            RegisterHotKey(reinterpret_cast<HWND>(winId()), WallpaperHotkeyId,
                           MOD_CONTROL | MOD_ALT, 'W') != FALSE;
    }
#endif
    updateWindowRounding();
}

bool MainWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result)
{
#ifdef Q_OS_WIN
    MSG* msg = static_cast<MSG*>(message);
    if (msg && msg->message == WM_HOTKEY && msg->wParam == WallpaperHotkeyId) {
        QTimer::singleShot(0, this, &MainWindow::toggleWallpaperMode);
        if (result)
            *result = 0;
        return true;
    }
#else
    Q_UNUSED(eventType);
    Q_UNUSED(message);
    Q_UNUSED(result);
#endif
    return QMainWindow::nativeEvent(eventType, message, result);
}

void MainWindow::buildUi()
{
    auto* root = new QWidget(this);
    root->setObjectName(QStringLiteral("windowRoot"));
    root->setStyleSheet(QStringLiteral("#windowRoot { background: #0B0D12; }"));

    m_rootLayout = new QVBoxLayout(root);
    m_rootLayout->setContentsMargins(0, 0, 0, 0);
    m_rootLayout->setSpacing(0);

    m_titleBar = new TitleBar(root);
    m_rootLayout->addWidget(m_titleBar);

    m_body = new QWidget(root);
    m_body->setObjectName(QStringLiteral("body"));
    m_body->setStyleSheet(QStringLiteral("#body { background: #08090D; }"));
    m_body->installEventFilter(this);
    m_rootLayout->addWidget(m_body, 1);

    setCentralWidget(root);

    m_video = new VideoRender(m_body);
    m_emptyState = new EmptyState(m_body);
    m_subtitleOverlay = new SubtitleOverlay(m_engine.subtitles(), m_body);
    m_playlistPanel = new PlaylistPanel(m_body);
    m_controlBar = new ControlBar(m_body);
    m_settingsPanel = new SettingsPanel(this);
    m_toast = new Toast(m_body);

    // 播放列表折叠手柄：独立浮动层，absolute 定位浮在视频之上，不参与布局。
    m_playlistHandle = new IconButton(IconButton::Icon::ChevronRight, m_body);
    m_playlistHandle->setIconSize(18);
    m_playlistHandle->setFixedSize(30, 96);
    m_playlistHandle->setFlatBackground(true);
    m_playlistHandle->setToolTip(QStringLiteral("折叠 / 展开播放列表"));
    auto* handleShadow = new QGraphicsDropShadowEffect(m_playlistHandle);
    handleShadow->setBlurRadius(8.0);
    handleShadow->setOffset(0.0, 1.0);
    handleShadow->setColor(QColor(0, 0, 0, 180));
    m_playlistHandle->setGraphicsEffect(handleShadow);
    m_playlistHandle->installEventFilter(this);
    connect(m_playlistHandle, &QAbstractButton::clicked, this, [this] {
        setPlaylistCollapsed(!m_playlistCollapsed, true);
    });

    m_playlistPanel->setVisible(true);
    m_controlBar->setVolume(m_engine.volume(), m_engine.isMuted());
    m_controlBar->setSpeed(m_engine.speed());
    m_controlBar->setLoopMode(static_cast<int>(m_playlistModel.loopMode()));
    m_playlistPanel->setPlayMode(static_cast<int>(m_playlistModel.loopMode()));
    m_controlBar->setHasAudio(false);
    m_controlBar->setSubtitleState(false, false);
    m_controlBar->setWallpaperSupported(WallpaperMode::isSupported());

    m_video->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_video, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& pos) { showVideoContextMenu(m_video->mapToGlobal(pos)); });

    connect(m_titleBar, &TitleBar::minimizeClicked, this, &QWidget::showMinimized);
    connect(m_titleBar, &TitleBar::maximizeToggle, this, &MainWindow::toggleMaximized);
    connect(m_titleBar, &TitleBar::closeClicked, this, &QWidget::close);
    connect(m_emptyState, &EmptyState::openClicked, this, &MainWindow::openFileDialog);
    connect(m_video, &VideoRender::doubleClicked, this,
            [this] { setFullscreen(!isFullscreenState()); });

    connect(m_controlBar, &ControlBar::playPauseClicked, this, &MainWindow::togglePlayPause);
    connect(m_controlBar, &ControlBar::previousClicked, this, &MainWindow::playPrevious);
    connect(m_controlBar, &ControlBar::nextClicked, this, &MainWindow::playNext);
    connect(m_controlBar, &ControlBar::stopClicked, this, &MainWindow::stopPlayback);
    connect(m_controlBar, &ControlBar::seekRequested, this, [this](qint64 position) {
        m_scrubbing = false;
        m_engine.seek(position);
        showControls();
    });
    connect(m_controlBar, &ControlBar::scrubbing, this, [this](qint64 position) {
        m_scrubbing = true;
        m_scrubPosition = position;
        m_subtitleOverlay->setTime(position / 1000.0);
        restartHideTimer();
    });
    connect(m_controlBar, &ControlBar::volumeChanged, &m_engine, &PlayerEngine::setVolume);
    connect(m_controlBar, &ControlBar::muteToggled, this,
            [this] { m_engine.setMuted(!m_engine.isMuted()); });
    connect(m_controlBar, &ControlBar::speedMenuRequested, this,
            [this] { showSpeedMenu(QCursor::pos()); });
    connect(m_controlBar, &ControlBar::subtitleMenuRequested, this,
            [this] { showSubtitleMenu(QCursor::pos()); });
    connect(m_controlBar, &ControlBar::audioMenuRequested, this,
            [this] { showAudioMenu(QCursor::pos()); });
    connect(m_controlBar, &ControlBar::screenshotClicked, this, &MainWindow::takeScreenshot);
    connect(m_controlBar, &ControlBar::settingsRequested, this, &MainWindow::showSettingsPanel);
    connect(m_controlBar, &ControlBar::playlistToggled, this, &MainWindow::togglePlaylist);
    connect(m_controlBar, &ControlBar::loopToggled, this, &MainWindow::cycleLoopMode);
    connect(m_controlBar, &ControlBar::fullscreenToggled, this,
            [this] { setFullscreen(!isFullscreenState()); });
    connect(m_controlBar, &ControlBar::wallpaperToggled, this,
            &MainWindow::toggleWallpaperMode);

    connect(m_playlistPanel, &PlaylistPanel::fileActivated, this, &MainWindow::playIndex);
    connect(m_playlistPanel, &PlaylistPanel::addFilesRequested, this,
            &MainWindow::openFileDialog);
    connect(m_playlistPanel, &PlaylistPanel::addFolderRequested, this,
            &MainWindow::openFolderDialog);
    connect(m_playlistPanel, &PlaylistPanel::sortRequested, this, [this](bool ascending) {
        m_playlistModel.sortFiles(ascending);
        updatePlaylistUi();
        showToast(ascending ? QStringLiteral("已按名称升序排序")
                            : QStringLiteral("已按名称降序排序"));
    });
    connect(m_playlistPanel, &PlaylistPanel::playModeChanged, this, [this](int mode) {
        m_playlistModel.setLoopMode(static_cast<PlaylistManager::LoopMode>(mode));
        QSettings().setValue(QStringLiteral("playlist/loop"), mode);
        updateLoopUi();
        m_controlBar->setLoopMode(mode);
    });
    connect(m_playlistPanel, &PlaylistPanel::closeRequested, this,
            [this] { setPlaylistVisible(false); });
    connect(m_playlistPanel, &PlaylistPanel::collapseToggled, this,
            [this](bool collapsed) { setPlaylistCollapsed(collapsed, true); });
    connect(m_playlistPanel, &PlaylistPanel::clearRequested, this, [this] {
        if (m_engine.hasMedia())
            stopPlayback();
        m_playlistModel.clear();
        m_playlistModel.setCurrentIndex(-1);
        updatePlaylistUi();
        showToast(QStringLiteral("播放列表已清空"));
    });
    connect(m_playlistPanel, &PlaylistPanel::removeRequested, this, [this](int index) {
        if (index < 0)
            return;
        const bool removingCurrent = index == m_playlistModel.currentIndex();
        if (removingCurrent)
            stopPlayback();
        m_playlistModel.removeAt(index);
        updatePlaylistUi();
    });
    connect(m_playlistPanel, &PlaylistPanel::contextMenuRequested, this,
            &MainWindow::showPlaylistItemMenu);

    connect(m_settingsPanel, &SettingsPanel::pictureChanged, &m_engine,
            &PlayerEngine::setPictureParams);
    connect(m_settingsPanel, &SettingsPanel::introChanged, this, [this](bool enabled) {
        m_showIntro = enabled;
        QSettings().setValue(QStringLiteral("ui/showIntro"), enabled);
        showToast(enabled ? QStringLiteral("已开启启动开场动画")
                          : QStringLiteral("已关闭启动开场动画"));
    });
    connect(m_settingsPanel, &SettingsPanel::hardwareChanged, this, [this](bool enabled) {
        m_engine.setHardwareDecoding(enabled);
        QSettings().setValue(QStringLiteral("video/hardware"), enabled);
        showToast(enabled ? QStringLiteral("已启用硬件解码")
                          : QStringLiteral("已切换为软件解码"));
    });
    connect(m_settingsPanel, &SettingsPanel::subtitleAppearanceChanged, this,
            [this](double scale, const QColor& color, bool overrideColor, int position,
                   double offset) {
                m_subtitleOverlay->setFontScale(scale);
                m_subtitleOverlay->setTextColor(color);
                m_subtitleOverlay->setColorOverride(overrideColor);
                m_subtitleOverlay->setPositionMode(position);
                m_subtitleOverlay->setVerticalOffset(offset);
            });

    connect(&m_playlistModel, &PlaylistManager::playlistChanged, this,
            &MainWindow::updatePlaylistUi);
}

void MainWindow::connectEngine()
{
    connect(&m_engine, &PlayerEngine::mediaOpened, this, &MainWindow::handleMediaOpened);
    connect(&m_engine, &PlayerEngine::stateChanged, this, [this](PlayerEngine::State state) {
        const bool playing = state == PlayerEngine::State::Playing;
        m_controlBar->setPlaying(playing);
        if (playing) {
            restartHideTimer();
        } else {
            showControls();
            m_hideTimer->stop();
        }
    });
    connect(&m_engine, &PlayerEngine::positionChanged, this, [this](qint64 position) {
        if (m_scrubbing) {
            m_controlBar->setScrubTime(position);
            return;
        }
        m_controlBar->setTime(position, m_engine.durationMs());
    });
    connect(&m_engine, &PlayerEngine::durationChanged, this, [this](qint64 duration) {
        m_controlBar->setTime(m_engine.positionMs(), duration);
    });
    connect(&m_engine, &PlayerEngine::videoFrameReady, this,
            &MainWindow::handleVideoFrame);
    connect(&m_engine, &PlayerEngine::volumeChanged, this, [this](int volume) {
        m_controlBar->setVolume(volume, m_engine.isMuted());
    });
    connect(&m_engine, &PlayerEngine::mutedChanged, this, [this](bool) {
        m_controlBar->setVolume(m_engine.volume(), m_engine.isMuted());
    });
    connect(&m_engine, &PlayerEngine::speedChanged, this, [this](double speed) {
        m_controlBar->setSpeed(speed);
    });
    connect(&m_engine, &PlayerEngine::audioTrackChanged, this, [this](int) {
        m_controlBar->setHasAudio(!m_engine.mediaInfo().audioTracks.isEmpty());
    });
    connect(&m_engine, &PlayerEngine::subtitleTracksChanged, this,
            &MainWindow::updateSubtitleUi);
    connect(&m_engine, &PlayerEngine::subtitleTrackChanged, this,
            [this](int) { updateSubtitleUi(); });
    connect(&m_engine, &PlayerEngine::pictureParamsChanged, m_video,
            &VideoRender::setPictureParams);
    connect(&m_engine, &PlayerEngine::playbackFinished, this,
            &MainWindow::handlePlaybackFinished);
    connect(&m_engine, &PlayerEngine::warningOccurred, this, [this](const QString& message) {
        showToast(message);
    });
    connect(&m_engine, &PlayerEngine::errorOccurred, this, [this](const QString& message) {
        showToast(message);
        if (!m_engine.hasMedia()) {
            m_emptyState->show();
            m_emptyState->raise();
            m_controlBar->setPlaying(false);
        }
    });
    connect(m_engine.subtitles(), &SubtitleService::tracksChanged, this,
            &MainWindow::updateSubtitleUi);
    connect(m_engine.subtitles(), &SubtitleService::activeTrackChanged, this,
            [this](int) { updateSubtitleUi(); });
    connect(m_engine.subtitles(), &SubtitleService::subtitleError, this,
            [this](const QString& message) { showToast(message); });
}

void MainWindow::createShortcuts()
{
    auto addShortcut = [this](const QKeySequence& key, const std::function<void()>& callback) {
        auto* action = new QAction(this);
        action->setShortcut(key);
        action->setShortcutContext(Qt::WindowShortcut);
        action->setAutoRepeat(false);
        connect(action, &QAction::triggered, this, [callback] { callback(); });
        addAction(action);
    };

    addShortcut(QKeySequence(Qt::Key_Space), [this] { togglePlayPause(); });
    addShortcut(QKeySequence(Qt::Key_Left), [this] { seekRelative(-5000); });
    addShortcut(QKeySequence(Qt::Key_Right), [this] { seekRelative(5000); });
    addShortcut(QKeySequence(QStringLiteral("Shift+Left")), [this] { seekRelative(-30000); });
    addShortcut(QKeySequence(QStringLiteral("Shift+Right")), [this] { seekRelative(30000); });
    addShortcut(QKeySequence(Qt::Key_Up), [this] {
        m_engine.setVolume(std::min(100, m_engine.volume() + 5));
    });
    addShortcut(QKeySequence(Qt::Key_Down), [this] {
        m_engine.setVolume(std::max(0, m_engine.volume() - 5));
    });
    addShortcut(QKeySequence(Qt::Key_M), [this] { m_engine.setMuted(!m_engine.isMuted()); });
    addShortcut(QKeySequence(Qt::Key_S), [this] { takeScreenshot(); });
    addShortcut(QKeySequence(Qt::Key_F), [this] { setFullscreen(!isFullscreenState()); });
    addShortcut(QKeySequence(Qt::Key_Escape), [this] {
        if (isFullscreenState())
            setFullscreen(false);
    });
    addShortcut(QKeySequence::Open, [this] { openFileDialog(); });
    addShortcut(QKeySequence(QStringLiteral("Ctrl+L")), [this] { togglePlaylist(); });
    addShortcut(QKeySequence(QStringLiteral("Ctrl+F")), [this] { openFolderDialog(); });
    addShortcut(QKeySequence(QStringLiteral("Ctrl+V")), [this] { pasteClipboardUrl(); });
    addShortcut(QKeySequence(Qt::Key_PageDown), [this] { playNext(); });
    addShortcut(QKeySequence(Qt::Key_PageUp), [this] { playPrevious(); });
    addShortcut(QKeySequence(Qt::Key_N), [this] { playNext(); });
    addShortcut(QKeySequence(Qt::Key_P), [this] { playPrevious(); });
    addShortcut(QKeySequence(Qt::Key_BracketLeft), [this] {
        m_engine.setSpeed((std::max)(0.25, m_engine.speed() - 0.25));
    });
    addShortcut(QKeySequence(Qt::Key_BracketRight), [this] {
        m_engine.setSpeed((std::min)(4.0, m_engine.speed() + 0.25));
    });
    addShortcut(QKeySequence(QStringLiteral("Ctrl+0")), [this] { m_engine.setSpeed(1.0); });
    addShortcut(QKeySequence(Qt::Key_Delete), [this] { stopPlayback(); });
    if (WallpaperMode::isSupported()) {
        addShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+W")),
                    [this] { toggleWallpaperMode(); });
    }
}

void MainWindow::restoreSettings()
{
    QSettings settings;
    m_engine.setVolume(settings.value(QStringLiteral("audio/volume"), 100).toInt());
    m_engine.setMuted(settings.value(QStringLiteral("audio/muted"), false).toBool());
    m_engine.setSpeed(settings.value(QStringLiteral("audio/speed"), 1.0).toDouble());
    m_engine.setHardwareDecoding(
        settings.value(QStringLiteral("video/hardware"), true).toBool());
    m_showIntro = settings.value(QStringLiteral("ui/showIntro"), false).toBool();
    m_engine.setPictureParams(settings.value(QStringLiteral("video/brightness"), 0).toInt(),
                              settings.value(QStringLiteral("video/contrast"), 0).toInt(),
                              settings.value(QStringLiteral("video/saturation"), 0).toInt());

    int loopMode = settings.value(QStringLiteral("playlist/loop"), 1).toInt();
    if (loopMode < 0 || loopMode > 4)
        loopMode = 1;
    m_playlistModel.setLoopMode(static_cast<PlaylistManager::LoopMode>(loopMode));
    updateLoopUi();

    m_subtitleOverlay->setFontScale(
        settings.value(QStringLiteral("subtitle/fontScale"), 1.0).toDouble());
    m_subtitleOverlay->setTextColor(
        QColor(settings.value(QStringLiteral("subtitle/color"), QStringLiteral("#FFFFFF"))
                   .toString()));
    m_subtitleOverlay->setColorOverride(
        settings.value(QStringLiteral("subtitle/override"), false).toBool());
    m_subtitleOverlay->setPositionMode(
        settings.value(QStringLiteral("subtitle/position"), 2).toInt());
    m_subtitleOverlay->setVerticalOffset(
        settings.value(QStringLiteral("subtitle/offset"), 0.0).toDouble());

    m_playlistVisible =
        settings.value(QStringLiteral("ui/playlistVisible"), true).toBool();
    m_playlistCollapsed =
        settings.value(QStringLiteral("ui/playlistCollapsed"), false).toBool();
    m_playlistWidth = m_playlistCollapsed ? 0 : PlaylistWidth;
    setPlaylistCollapsed(m_playlistCollapsed, false);
    m_controlBar->setPlaylistVisible(m_playlistVisible);
    m_playlistPanel->setVisible(m_playlistVisible);

    const QByteArray geometry = settings.value(QStringLiteral("ui/geometry")).toByteArray();
    if (!geometry.isEmpty())
        restoreGeometry(geometry);
    else if (QScreen* screen = QGuiApplication::primaryScreen()) {
        const QRect area = screen->availableGeometry();
        move(area.center() - QPoint(width() / 2, height() / 2));
    }
    if (settings.value(QStringLiteral("ui/maximized"), false).toBool()) {
        setWindowState(windowState() | Qt::WindowMaximized);
        m_windowState = WindowState::Maximized;
    }

    QStringList files = settings.value(QStringLiteral("playlist/files")).toStringList();
    m_playlistModel.setFiles(files);
    m_playlistModel.setCurrentIndex(
        settings.value(QStringLiteral("playlist/current"), -1).toInt());

    m_titleBar->setMaximized(m_windowState == WindowState::Maximized || isMaximized());
    showControls();
}

void MainWindow::saveSettings()
{
    QSettings settings;
    settings.setValue(QStringLiteral("audio/volume"), m_engine.volume());
    settings.setValue(QStringLiteral("audio/muted"), m_engine.isMuted());
    settings.setValue(QStringLiteral("audio/speed"), m_engine.speed());
    settings.setValue(QStringLiteral("video/hardware"), m_engine.hardwareDecoding());
    settings.setValue(QStringLiteral("video/brightness"), m_engine.brightness());
    settings.setValue(QStringLiteral("video/contrast"), m_engine.contrast());
    settings.setValue(QStringLiteral("video/saturation"), m_engine.saturation());
    settings.setValue(QStringLiteral("playlist/loop"),
                      static_cast<int>(m_playlistModel.loopMode()));
    settings.setValue(QStringLiteral("playlist/files"), m_playlistModel.files());
    settings.setValue(QStringLiteral("playlist/current"), m_playlistModel.currentIndex());
    settings.setValue(QStringLiteral("ui/playlistVisible"), m_playlistVisible);
    settings.setValue(QStringLiteral("ui/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("ui/maximized"),
                      m_windowState == WindowState::Maximized || isMaximized());
    settings.setValue(QStringLiteral("subtitle/fontScale"), m_subtitleOverlay->fontScale());
    settings.setValue(QStringLiteral("subtitle/color"),
                      m_subtitleOverlay->textColor().name());
    settings.setValue(QStringLiteral("subtitle/override"),
                      m_subtitleOverlay->colorOverride());
    settings.setValue(QStringLiteral("subtitle/position"),
                      m_subtitleOverlay->positionMode());
    settings.setValue(QStringLiteral("subtitle/offset"),
                      m_subtitleOverlay->verticalOffset());
    settings.setValue(QStringLiteral("ui/showIntro"), m_showIntro);
    settings.sync();
}

void MainWindow::openPath(const QString& path)
{
    if (PlaylistManager::isNetworkUrl(path)) {
        const int index = m_playlistModel.addFile(path.trimmed());
        if (index < 0) {
            showToast(QStringLiteral("无法打开网络地址"));
            return;
        }
        updatePlaylistUi();
        playIndex(index);
        return;
    }

    const QFileInfo info(path);
    if (info.isDir()) {
        const int before = m_playlistModel.count();
        const int added = m_playlistModel.scanDirectory(info.absoluteFilePath());
        updatePlaylistUi();
        if (added <= 0) {
            showToast(QStringLiteral("文件夹中没有找到视频文件"));
            return;
        }
        if (!m_engine.hasMedia() && before < m_playlistModel.count())
            playIndex(before);
        else
            showToast(QStringLiteral("已添加 %1 个视频").arg(added));
        return;
    }

    if (!info.isFile()) {
        showToast(QStringLiteral("文件不存在：%1").arg(path));
        return;
    }
    if (!PlaylistManager::isVideoFile(info.absoluteFilePath())) {
        showToast(QStringLiteral("不支持的文件类型：%1").arg(info.suffix()));
        return;
    }

    const int index = m_playlistModel.addFile(info.absoluteFilePath());
    if (index < 0) {
        showToast(QStringLiteral("无法添加到播放列表"));
        return;
    }
    updatePlaylistUi();
    playIndex(index);
}

void MainWindow::openFileDialog()
{
    const QStringList files = FileDialog::pickFiles(this);
    if (files.isEmpty())
        return;
    addFilesAndPlay(files, files.first());
}

void MainWindow::openFolderDialog()
{
    const QString dir = FileDialog::pickDirectory(this);
    if (dir.isEmpty())
        return;
    const QStringList dirs{ dir };

    const int before = m_playlistModel.count();
    int added = 0;
    for (const QString& dir : dirs)
        added += m_playlistModel.scanDirectory(dir);
    updatePlaylistUi();
    if (added <= 0) {
        showToast(QStringLiteral("文件夹中没有找到视频文件"));
        return;
    }
    if (!m_engine.hasMedia() && before < m_playlistModel.count())
        playIndex(before);
    else
        showToast(QStringLiteral("已添加 %1 个视频").arg(added));
}

void MainWindow::pasteClipboardUrl()
{
    const QString text = QApplication::clipboard()->text().trimmed();
    if (text.isEmpty()) {
        showToast(QStringLiteral("剪贴板为空"));
        return;
    }
    if (PlaylistManager::isNetworkUrl(text) || QFileInfo::exists(text)) {
        openPath(text);
    } else {
        showToast(QStringLiteral("剪贴板中没有可播放的网络地址"));
    }
}

void MainWindow::showShortcutHelp()
{
    m_hideTimer->stop();

    QDialog dialog(this);
    dialog.setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dialog.setAttribute(Qt::WA_TranslucentBackground, false);
    dialog.setAttribute(Qt::WA_OpaquePaintEvent, true);
    dialog.setFixedSize(560, 552);
    dialog.setStyleSheet(QStringLiteral(
        "QDialog { background: #161922; border: 1px solid #2C3242; }"
        "QLabel { color: #C9D0E0; }"
        "QPushButton { background: #6C5CE7; border: none; border-radius: 8px;"
        " color: white; padding: 8px 22px; font-weight: 600; }"
        "QPushButton:hover { background: #7D6FF0; }"));

    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(28, 22, 28, 22);
    layout->setSpacing(12);

    auto* title = new QLabel(QStringLiteral("快捷键"), &dialog);
    QFont titleFont(QStringLiteral("Microsoft YaHei UI"));
    titleFont.setPixelSize(20);
    titleFont.setWeight(QFont::DemiBold);
    title->setFont(titleFont);
    title->setStyleSheet(QStringLiteral("color: #F2F4FA;"));
    layout->addWidget(title);

    auto* hint = new QLabel(QStringLiteral("键位参考 QQ 影音习惯，视频窗口内生效"), &dialog);
    hint->setStyleSheet(QStringLiteral("color: #7E869B; font-size: 12px;"));
    layout->addWidget(hint);

    auto* table = new QLabel(&dialog);
    table->setTextFormat(Qt::RichText);
    table->setText(QStringLiteral(
        "<style>td { padding: 4px 10px; color: #C9D0E0; font-size: 13px; }"
        "td.key { color: #8B7CFF; font-weight: 600; }</style>"
        "<table>"
        "<tr><td class='key'>空格</td><td>播放 / 暂停</td></tr>"
        "<tr><td class='key'>← / →</td><td>快退 / 快进 5 秒</td></tr>"
        "<tr><td class='key'>Shift + ← / →</td><td>快退 / 快进 30 秒</td></tr>"
        "<tr><td class='key'>↑ / ↓</td><td>音量 +5 / -5</td></tr>"
        "<tr><td class='key'>M</td><td>静音开关</td></tr>"
        "<tr><td class='key'>F / 双击视频</td><td>进入 / 退出全屏</td></tr>"
        "<tr><td class='key'>Esc</td><td>退出全屏</td></tr>"
        "<tr><td class='key'>Ctrl + O</td><td>打开文件</td></tr>"
        "<tr><td class='key'>Ctrl + V</td><td>粘贴网络地址播放</td></tr>"
        "<tr><td class='key'>滚轮</td><td>调节音量</td></tr>"
        "<tr><td class='key'>Ctrl + 滚轮</td><td>调节进度</td></tr>"
        "<tr><td class='key'>S</td><td>截取当前帧</td></tr>"
        "<tr><td class='key'>N / PageDown</td><td>下一曲</td></tr>"
        "<tr><td class='key'>P / PageUp</td><td>上一曲</td></tr>"
        "<tr><td class='key'>[ / ]</td><td>减速 / 加速</td></tr>"
        "<tr><td class='key'>Ctrl + 0</td><td>恢复 1.0x</td></tr>"
        "<tr><td class='key'>Ctrl + L</td><td>显示 / 隐藏播放列表</td></tr>"
        "<tr><td class='key'>Ctrl + Shift + W</td><td>动态壁纸模式</td></tr>"
        "<tr><td class='key'>Ctrl + Alt + W</td><td>全局退出 / 进入壁纸</td></tr>"
        "<tr><td class='key'>Delete</td><td>停止播放</td></tr>"
        "</table>"));
    layout->addWidget(table, 1);

    auto* closeButton = new QPushButton(QStringLiteral("关闭"), &dialog);
    closeButton->setCursor(Qt::PointingHandCursor);
    connect(closeButton, &QPushButton::clicked, &dialog, &QDialog::accept);
    layout->addWidget(closeButton, 0, Qt::AlignRight);

    dialog.move(geometry().center() - QPoint(dialog.width() / 2, dialog.height() / 2));
    dialog.exec();
    restartHideTimer();
}

void MainWindow::addFilesAndPlay(const QStringList& files, const QString& preferred)
{
    const int before = m_playlistModel.count();
    m_playlistModel.addFiles(files);

    int target = -1;
    if (!preferred.isEmpty())
        target = m_playlistModel.files().indexOf(QFileInfo(preferred).absoluteFilePath());
    if (target < 0 && m_playlistModel.count() > before)
        target = before;
    if (target < 0)
        target = m_playlistModel.currentIndex();
    if (target < 0 && m_playlistModel.count() > 0)
        target = 0;

    updatePlaylistUi();
    if (target >= 0)
        playIndex(target);
    else
        showToast(QStringLiteral("未找到可播放的视频文件"));
}

void MainWindow::playIndex(int index)
{
    if (index < 0 || index >= m_playlistModel.count())
        return;

    if (m_engine.hasMedia())
        saveProgress();

    const QString path = m_playlistModel.fileAt(index);
    const bool network = PlaylistManager::isNetworkUrl(path);
    m_playlistModel.setCurrentIndex(index);
    m_pendingResumeMs = network ? 0 : loadResumePosition(path);
    m_pendingResume = !network && m_pendingResumeMs > 0;

    QFileInfo localInfo(path);
    const QString title = network
                              ? (QFileInfo(QUrl(path).path()).fileName().isEmpty()
                                     ? QUrl(path).host()
                                     : QFileInfo(QUrl(path).path()).fileName())
                              : localInfo.fileName();

    m_emptyState->hide();
    m_video->clearFrame();
    m_subtitleOverlay->setTime(0.0);
    m_titleBar->setTitle(title);
    setWindowTitle(QStringLiteral("%1 — MatrixPlayer").arg(title));

    if (!m_engine.open(path, 0)) {
        m_emptyState->show();
        m_emptyState->raise();
        return;
    }
    m_playlistPanel->setPlayingIndex(index);
    updatePlaylistUi();
    showControls();
    restartHideTimer();
}

void MainWindow::playNext()
{
    if (m_playlistModel.count() == 0) {
        showToast(QStringLiteral("播放列表为空"));
        return;
    }
    playIndex(m_playlistModel.nextIndex(false));
}

void MainWindow::playPrevious()
{
    if (m_playlistModel.count() == 0) {
        showToast(QStringLiteral("播放列表为空"));
        return;
    }
    playIndex(m_playlistModel.previousIndex());
}

void MainWindow::stopPlayback()
{
    if (!m_engine.hasMedia())
        return;
    saveProgress();
    m_pendingResume = false;
    m_engine.stop();
    m_video->clearFrame();
    m_subtitleOverlay->setTime(0.0);
    m_titleBar->setTitle(QStringLiteral("MatrixPlayer"));
    setWindowTitle(QStringLiteral("MatrixPlayer"));
    m_controlBar->setTime(0, 0);
    m_controlBar->setPlaying(false);
    m_controlBar->setHasAudio(false);
    m_playlistModel.setCurrentIndex(-1);
    updatePlaylistUi();
    m_emptyState->show();
    m_emptyState->raise();
    showControls();
}

void MainWindow::togglePlayPause()
{
    if (!m_engine.hasMedia()) {
        openFileDialog();
        return;
    }
    m_engine.togglePlayPause();
}

void MainWindow::seekRelative(qint64 deltaMs)
{
    if (!m_engine.hasMedia())
        return;
    const qint64 target = std::max<qint64>(0, m_engine.positionMs() + deltaMs);
    m_engine.seek(target);
    showControls();
}

void MainWindow::handleMediaOpened(const MediaInfo& info)
{
    m_emptyState->hide();
    m_titleBar->setTitle(info.title);
    setWindowTitle(QStringLiteral("%1 — MatrixPlayer").arg(info.title));
    m_controlBar->setTime(m_engine.positionMs(), info.durationMs);
    m_controlBar->setPlaying(true);
    m_controlBar->setHasAudio(info.hasAudio);
    m_controlBar->setSpeed(m_engine.speed());
    updateSubtitleUi();
    updatePlaylistUi();

    if (m_pendingResume) {
        const qint64 resume = m_pendingResumeMs;
        m_pendingResume = false;
        if (resume > 3000 && (info.durationMs <= 0 || resume < info.durationMs - 5000)) {
            m_engine.seek(resume);
            showToast(QStringLiteral("已从 %1 继续播放").arg(FFmpegUtils::formatTime(resume)));
        }
    }
}

void MainWindow::handleVideoFrame(const QImage& image, double aspect)
{
    if (image.isNull()) {
        m_video->clearFrame();
        if (m_wallpaperWindow && m_wallpaperWindow->render())
            m_wallpaperWindow->render()->clearFrame();
        return;
    }

    m_video->setFrame(image, aspect);
    m_subtitleOverlay->setVideoAspect(aspect);

    if (m_wallpaperWindow && m_wallpaperWindow->render())
        m_wallpaperWindow->render()->setFrame(image, aspect);
}

void MainWindow::toggleWallpaperMode()
{
    if (m_wallpaperMode)
        exitWallpaperMode(true);
    else
        enterWallpaperMode();
}

bool MainWindow::enterWallpaperMode()
{
    if (m_wallpaperMode)
        return true;
    if (!WallpaperMode::isSupported()) {
        showToast(QStringLiteral("动态壁纸仅支持 Windows"));
        return false;
    }
    if (!m_engine.hasMedia() || !m_engine.mediaInfo().hasVideo) {
        showToast(QStringLiteral("请先打开一个视频"));
        return false;
    }
    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        showToast(QStringLiteral("系统托盘不可用，无法退出壁纸模式"));
        return false;
    }

    m_mutedBeforeWallpaper = m_engine.isMuted();
    m_engine.setMuted(true);

    m_wallpaperWindow = new WallpaperWindow;
    m_wallpaperWindow->render()->setPictureParams(m_engine.brightness(),
                                                  m_engine.contrast(),
                                                  m_engine.saturation());
    if (!m_engine.currentFrame().isNull())
        m_wallpaperWindow->render()->setFrame(m_engine.currentFrame(),
                                              m_engine.currentAspect());
    m_wallpaperWindow->show();

    QString error;
    if (!WallpaperMode::enter(m_wallpaperWindow, &error)) {
        m_wallpaperWindow->close();
        m_wallpaperWindow->deleteLater();
        m_wallpaperWindow = nullptr;
        m_engine.setMuted(m_mutedBeforeWallpaper);
        showToast(error.isEmpty() ? QStringLiteral("无法进入动态壁纸模式") : error);
        return false;
    }

    m_wallpaperMode = true;
    m_controlBar->setWallpaperMode(true);
    createWallpaperTray();
    hide();

    if (m_trayIcon) {
        m_trayIcon->showMessage(QStringLiteral("动态壁纸"),
                                QStringLiteral("正在桌面播放。右键托盘图标可退出或切换音频。"),
                                QSystemTrayIcon::Information, 2600);
    }
    return true;
}

void MainWindow::exitWallpaperMode(bool showWindow)
{
    if (!m_wallpaperMode)
        return;

    if (m_wallpaperWindow) {
        WallpaperMode::leave(m_wallpaperWindow);
        m_wallpaperWindow->hide();
        m_wallpaperWindow->deleteLater();
        m_wallpaperWindow = nullptr;
    }

    if (m_trayIcon) {
        m_trayIcon->hide();
        delete m_trayIcon;
        m_trayIcon = nullptr;
    }
    if (m_trayMenu) {
        delete m_trayMenu;
        m_trayMenu = nullptr;
        m_trayAudioAction = nullptr;
    }

    m_engine.setMuted(m_mutedBeforeWallpaper);
    m_wallpaperMode = false;
    m_controlBar->setWallpaperMode(false);

    if (showWindow) {
        show();
        raise();
        activateWindow();
        showControls();
        showToast(QStringLiteral("已退出动态壁纸"));
    }
}

void MainWindow::createWallpaperTray()
{
    if (m_trayIcon)
        return;

    m_trayIcon = new QSystemTrayIcon(BrandLogo::icon(), this);
    m_trayIcon->setToolTip(QStringLiteral("MatrixPlayer · 动态壁纸"));

    m_trayMenu = new QMenu;
    m_trayAudioAction = m_trayMenu->addAction(QStringLiteral("壁纸音频"));
    m_trayAudioAction->setCheckable(true);
    m_trayAudioAction->setChecked(!m_engine.isMuted());
    connect(m_trayAudioAction, &QAction::toggled, this, [this](bool enabled) {
        if (enabled) {
            if (m_engine.volume() <= 0)
                m_engine.setVolume(70);
            m_engine.setMuted(false);
            if (m_engine.state() == PlayerEngine::State::Paused)
                m_engine.play();
        } else {
            m_engine.setMuted(true);
        }
    });

    auto* showAction = m_trayMenu->addAction(QStringLiteral("显示主界面"));
    connect(showAction, &QAction::triggered, this, [this] { exitWallpaperMode(true); });
    auto* exitAction = m_trayMenu->addAction(QStringLiteral("退出动态壁纸"));
    connect(exitAction, &QAction::triggered, this, [this] { exitWallpaperMode(true); });
    m_trayMenu->addSeparator();
    auto* quitAction = m_trayMenu->addAction(QStringLiteral("退出 MatrixPlayer"));
    connect(quitAction, &QAction::triggered, this, [this] {
        exitWallpaperMode(false);
        close();
        qApp->quit();
    });

    m_trayIcon->setContextMenu(m_trayMenu);
    connect(m_trayIcon, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
                if (reason == QSystemTrayIcon::DoubleClick)
                    exitWallpaperMode(true);
            });
    m_trayIcon->show();
}

void MainWindow::updateSubtitleUi()
{
    auto* subtitles = m_engine.subtitles();
    const int count = subtitles->trackCount();
    const int active = subtitles->activeTrack();
    m_controlBar->setSubtitleState(count > 0, active >= 0);
    m_subtitleOverlay->update();
}

void MainWindow::updatePlaylistUi()
{
    const int current = m_playlistModel.currentIndex();
    const int playing = m_engine.hasMedia() ? current : -1;
    m_playlistPanel->setFiles(m_playlistModel.files(), current, playing);
}

void MainWindow::updateOverlayTime()
{
    if (!m_engine.hasMedia())
        return;
    const double seconds =
        m_scrubbing ? m_scrubPosition / 1000.0 : m_engine.positionMs() / 1000.0;
    m_subtitleOverlay->setTime(seconds);
    m_subtitleOverlay->setVideoAspect(m_engine.currentAspect());
}

void MainWindow::cycleLoopMode()
{
    int mode = static_cast<int>(m_playlistModel.loopMode());
    mode = (mode + 1) % 5;
    m_playlistModel.setLoopMode(static_cast<PlaylistManager::LoopMode>(mode));
    QSettings().setValue(QStringLiteral("playlist/loop"), mode);
    updateLoopUi();
    m_playlistPanel->setPlayMode(mode);
    const QString text = mode == 0   ? QStringLiteral("顺序播放")
                         : mode == 1 ? QStringLiteral("列表播放")
                         : mode == 2 ? QStringLiteral("单个循环")
                         : mode == 3 ? QStringLiteral("单个播放")
                                     : QStringLiteral("随机播放");
    showToast(text);
}

void MainWindow::updateLoopUi()
{
    m_controlBar->setLoopMode(static_cast<int>(m_playlistModel.loopMode()));
    if (m_playlistPanel)
        m_playlistPanel->setPlayMode(static_cast<int>(m_playlistModel.loopMode()));
}

void MainWindow::togglePlaylist()
{
    if (m_playlistCollapsed && !m_playlistVisible) {
        setPlaylistCollapsed(false, false);
        setPlaylistVisible(true);
        return;
    }
    if (m_playlistVisible && m_playlistCollapsed) {
        setPlaylistCollapsed(false, true);
        return;
    }
    setPlaylistVisible(!m_playlistVisible);
}

void MainWindow::setPlaylistVisible(bool visible)
{
    if (isFullscreenState() && visible)
        return;
    m_playlistVisible = visible;
    m_playlistPanel->setVisible(visible);
    m_controlBar->setPlaylistVisible(visible);
    positionOverlays();
    if (visible)
        m_playlistPanel->raise();
    updatePlaylistHandle();
}

void MainWindow::setPlaylistCollapsed(bool collapsed, bool animate)
{
    m_playlistCollapsed = collapsed;
    m_playlistPanel->setCollapsed(collapsed);
    m_playlistPanel->setVisible(m_playlistVisible && !collapsed);
    m_handleHoverShown = false;
    QSettings().setValue(QStringLiteral("ui/playlistCollapsed"), collapsed);

    // 折叠后播放列表不占宽度，视频与控制栏铺满。
    const int target = collapsed ? 0 : PlaylistWidth;
    if (m_playlistAnim) {
        m_playlistAnim->stop();
        m_playlistAnim->deleteLater();
        m_playlistAnim = nullptr;
    }

    if (animate && isVisible()) {
        m_playlistAnim = new QVariantAnimation(this);
        m_playlistAnim->setStartValue(m_playlistWidth);
        m_playlistAnim->setEndValue(target);
        m_playlistAnim->setDuration(200);
        m_playlistAnim->setEasingCurve(QEasingCurve::OutCubic);
        connect(m_playlistAnim, &QVariantAnimation::valueChanged, this,
                [this](const QVariant& value) {
                    m_playlistWidth = value.toInt();
                    m_playlistPanel->setVisible(m_playlistVisible
                                                && !m_playlistCollapsed);
                    positionOverlays();
                });
        m_playlistAnim->start();
    } else {
        m_playlistWidth = target;
        positionOverlays();
    }

    if (!m_expandHideTimer) {
        m_expandHideTimer = new QTimer(this);
        m_expandHideTimer->setSingleShot(true);
        m_expandHideTimer->setInterval(700);
        connect(m_expandHideTimer, &QTimer::timeout, this, [this] {
            m_handleHoverShown = false;
            updatePlaylistHandle();
        });
    }
    m_expandHideTimer->stop();
    updatePlaylistHandle();
}

void MainWindow::updatePlaylistHandle()
{
    if (!m_playlistHandle)
        return;
    m_playlistHandle->setIconType(m_playlistCollapsed ? IconButton::Icon::ChevronLeft
                                                      : IconButton::Icon::ChevronRight);
    m_playlistHandle->setToolTip(m_playlistCollapsed
                                     ? QStringLiteral("展开播放列表")
                                     : QStringLiteral("折叠播放列表"));
    const bool show = m_playlistVisible && !isFullscreenState()
        && (!m_playlistCollapsed || m_handleHoverShown);
    m_playlistHandle->setVisible(show);
    if (show)
        m_playlistHandle->raise();
}

void MainWindow::toggleMaximized()
{
    if (isFullscreenState()) {
        // 全屏中双击标题栏：退出全屏，回到进入全屏前的状态。
        setFullscreen(false);
        return;
    }

    if (m_windowState == WindowState::Maximized || isMaximized()) {
        showNormal();
        applyWindowState(WindowState::Normal);
        if (m_hasNormalGeometry) {
            QRect target = m_lastNormalGeometry;
            if (QScreen* s = QGuiApplication::screenAt(target.center())
                                 ? QGuiApplication::screenAt(target.center())
                                 : screen()) {
                const QRect available = s->availableGeometry();
                target.moveLeft(qBound(available.left() - target.width() + 120,
                                       target.left(), available.right() - 120));
                target.moveTop(qBound(available.top(), target.top(), available.bottom() - 80));
            }
            setGeometry(target);
        }
    } else {
        rememberNormalGeometry();
        const QRect normalBefore = m_lastNormalGeometry;
        const bool hadNormal = m_hasNormalGeometry;
        showMaximized();
        // showMaximized 过程中的 resize 事件可能把最大化尺寸误记为普通几何，这里恢复快照。
        if (hadNormal) {
            m_lastNormalGeometry = normalBefore;
            m_hasNormalGeometry = true;
        }
        applyWindowState(WindowState::Maximized);
    }
    if (m_titleBar)
        m_titleBar->setMaximized(m_windowState == WindowState::Maximized);
}

void MainWindow::rememberNormalGeometry()
{
    if (!isVisible() || isFullscreenState() || isMaximized()
        || windowState().testFlag(Qt::WindowMaximized)
        || windowState().testFlag(Qt::WindowFullScreen))
        return;
#ifdef Q_OS_WIN
    if (IsZoomed(reinterpret_cast<HWND>(winId())))
        return;
#endif
    // 排除与可用屏幕等大的“伪普通”几何（最大化过渡期间可能出现）。
    if (QScreen* s = screen()) {
        const QRect available = s->availableGeometry();
        if (geometry().width() >= available.width() - 2
            && geometry().height() >= available.height() - 2)
            return;
    }
    m_lastNormalGeometry = geometry();
    m_hasNormalGeometry = true;
}

void MainWindow::moveEvent(QMoveEvent* event)
{
    QMainWindow::moveEvent(event);
    rememberNormalGeometry();
}

void MainWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    rememberNormalGeometry();
}

void MainWindow::toggleFullscreen()
{
    setFullscreen(!isFullscreenState());
}

void MainWindow::setFullscreen(bool fullscreen)
{
    if (fullscreen == isFullscreenState())
        return;

    if (fullscreen) {
        // 记录进入全屏前的真实状态，供退出时准确恢复。
        m_stateBeforeFullscreen =
            (m_windowState == WindowState::Maximized || isMaximized())
                ? WindowState::Maximized
                : WindowState::Normal;
        if (m_stateBeforeFullscreen == WindowState::Normal)
            rememberNormalGeometry();
        applyWindowState(WindowState::FullScreen);

        m_playlistVisibleBeforeFullscreen = m_playlistVisible;
        if (m_playlistVisible)
            setPlaylistVisible(false);

        // 全屏时标题栏改为视频区内的悬浮层，不再占用布局高度。
        m_rootLayout->removeWidget(m_titleBar);
        m_titleBar->setParent(m_body);
        m_titleBar->hide();

        showFullScreen();
        m_controlBar->setFullscreen(true);

        // 进入全屏立即隐藏工具栏与鼠标，画面铺满整屏。
        m_hideTimer->stop();
        m_controlBar->hide();
        setCursor(Qt::BlankCursor);
    } else {
        // 退出全屏：进入前是最大化则回最大化，否则回 Normal 并恢复原 geometry。
        if (m_stateBeforeFullscreen == WindowState::Maximized) {
            showMaximized();
            applyWindowState(WindowState::Maximized);
        } else {
            showNormal();
            applyWindowState(WindowState::Normal);
            if (m_hasNormalGeometry)
                setGeometry(m_lastNormalGeometry);
        }

        m_rootLayout->insertWidget(0, m_titleBar);
        m_titleBar->show();
        m_controlBar->setFullscreen(false);
        m_controlBar->show();
        unsetCursor();
        setPlaylistVisible(m_playlistVisibleBeforeFullscreen);
        restartHideTimer();
    }
    positionOverlays();
}

void MainWindow::showSpeedMenu(const QPoint& globalPos)
{
    m_hideTimer->stop();
    QMenu menu(this);
    auto* group = new QActionGroup(&menu);
    group->setExclusive(true);

    const QVector<double> speeds = {0.25, 0.5, 0.75, 1.0, 1.25, 1.5,
                                    1.75, 2.0, 2.5, 3.0, 4.0};
    for (double speed : speeds) {
        auto* action = menu.addAction(QStringLiteral("%1x").arg(speed));
        action->setCheckable(true);
        action->setChecked(std::fabs(speed - m_engine.speed()) < 0.001);
        group->addAction(action);
        connect(action, &QAction::triggered, this, [this, speed] {
            m_engine.setSpeed(speed);
            showToast(QStringLiteral("播放速度 %1x").arg(speed));
        });
    }
    menu.exec(globalPos);
    restartHideTimer();
}

void MainWindow::showAudioMenu(const QPoint& globalPos)
{
    m_hideTimer->stop();
    QMenu menu(this);
    populateAudioMenu(&menu);
    menu.exec(globalPos);
    restartHideTimer();
}

void MainWindow::showSubtitleMenu(const QPoint& globalPos)
{
    m_hideTimer->stop();
    QMenu menu(this);
    populateSubtitleMenu(&menu);
    menu.exec(globalPos);
    restartHideTimer();
}

void MainWindow::populateAudioMenu(QMenu* menu)
{
    const QVector<AudioTrackInfo> tracks = m_engine.mediaInfo().audioTracks;
    if (tracks.isEmpty()) {
        auto* empty = menu->addAction(QStringLiteral("无可用音轨"));
        empty->setEnabled(false);
        return;
    }
    auto* group = new QActionGroup(menu);
    group->setExclusive(true);
    for (const AudioTrackInfo& track : tracks) {
        QString label = track.name;
        if (!track.codec.isEmpty())
            label += QStringLiteral(" · %1").arg(track.codec);
        auto* action = menu->addAction(label);
        action->setCheckable(true);
        action->setChecked(track.streamIndex == m_engine.currentAudioTrack());
        group->addAction(action);
        const int streamIndex = track.streamIndex;
        connect(action, &QAction::triggered, this, [this, streamIndex] {
            m_engine.setAudioTrack(streamIndex);
            showToast(QStringLiteral("已切换音轨"));
        });
    }
}

void MainWindow::populateSubtitleMenu(QMenu* menu)
{
    SubtitleService* subtitles = m_engine.subtitles();
    const int count = subtitles->trackCount();
    const int active = subtitles->activeTrack();

    auto* group = new QActionGroup(menu);
    group->setExclusive(true);

    auto* off = menu->addAction(QStringLiteral("关闭字幕"));
    off->setCheckable(true);
    off->setChecked(active < 0);
    group->addAction(off);
    connect(off, &QAction::triggered, this, [this] { m_engine.setSubtitleTrack(-1); });

    if (count == 0) {
        auto* empty = menu->addAction(QStringLiteral("未找到字幕"));
        empty->setEnabled(false);
    } else {
        for (int i = 0; i < count; ++i) {
            QString label = subtitles->trackName(i);
            if (subtitles->trackIsLoading(i))
                label += QStringLiteral("（加载中…）");
            auto* action = menu->addAction(label);
            action->setCheckable(true);
            action->setChecked(i == active);
            group->addAction(action);
            connect(action, &QAction::triggered, this, [this, i] {
                m_engine.setSubtitleTrack(i);
            });
        }
    }

    menu->addSeparator();
    auto* load = menu->addAction(QStringLiteral("加载字幕文件…"));
    connect(load, &QAction::triggered, this, [this] {
        QFileDialog dialog(this, QStringLiteral("选择字幕"), QString(),
                           QStringLiteral("字幕文件 (*.srt *.ass *.ssa);;所有文件 (*)"));
        styleDialog(dialog);
        dialog.setFileMode(QFileDialog::ExistingFile);
        if (dialog.exec() != QDialog::Accepted)
            return;
        const QStringList files = dialog.selectedFiles();
        if (files.isEmpty())
            return;
        const int added = m_engine.subtitles()->loadExternalFile(files.first());
        if (added > 0) {
            m_engine.subtitles()->setActiveTrack(m_engine.subtitles()->trackCount() - 1);
            showToast(QStringLiteral("字幕已加载"));
        }
    });
}

void MainWindow::showPlaylistItemMenu(int index, const QPoint& globalPos)
{
    m_hideTimer->stop();
    QMenu menu(this);
    if (index >= 0) {
        auto* play = menu.addAction(QStringLiteral("播放"));
        connect(play, &QAction::triggered, this, [this, index] { playIndex(index); });

        auto* remove = menu.addAction(QStringLiteral("从列表移除"));
        connect(remove, &QAction::triggered, this, [this, index] {
            if (index == m_playlistModel.currentIndex())
                stopPlayback();
            m_playlistModel.removeAt(index);
            updatePlaylistUi();
        });

        auto* reveal = menu.addAction(QStringLiteral("打开所在文件夹"));
        connect(reveal, &QAction::triggered, this, [this, index] {
            const QString file = m_playlistModel.fileAt(index);
            if (!file.isEmpty())
                QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(file).absolutePath()));
        });
        menu.addSeparator();
    }
    auto* addFolder = menu.addAction(QStringLiteral("添加文件夹…"));
    connect(addFolder, &QAction::triggered, this, &MainWindow::openFolderDialog);
    auto* clear = menu.addAction(QStringLiteral("清空播放列表"));
    connect(clear, &QAction::triggered, this, [this] {
        if (m_engine.hasMedia())
            stopPlayback();
        m_playlistModel.clear();
        updatePlaylistUi();
    });
    menu.exec(globalPos);
    restartHideTimer();
}

void MainWindow::showVideoContextMenu(const QPoint& globalPos)
{
    m_hideTimer->stop();
    QMenu menu(this);
    const bool hasMedia = m_engine.hasMedia();

    if (hasMedia) {
        auto* playPause = menu.addAction(
            m_engine.state() == PlayerEngine::State::Playing ? QStringLiteral("暂停")
                                                             : QStringLiteral("播放"));
        connect(playPause, &QAction::triggered, this, &MainWindow::togglePlayPause);
        auto* stop = menu.addAction(QStringLiteral("停止"));
        connect(stop, &QAction::triggered, this, &MainWindow::stopPlayback);
        menu.addSeparator();
        auto* previous = menu.addAction(QStringLiteral("上一曲"));
        connect(previous, &QAction::triggered, this, &MainWindow::playPrevious);
        auto* next = menu.addAction(QStringLiteral("下一曲"));
        connect(next, &QAction::triggered, this, &MainWindow::playNext);
        menu.addSeparator();

        auto* audioMenu = menu.addMenu(QStringLiteral("音轨"));
        populateAudioMenu(audioMenu);
        auto* subtitleMenu = menu.addMenu(QStringLiteral("字幕"));
        populateSubtitleMenu(subtitleMenu);

        auto* screenshot = menu.addAction(QStringLiteral("截取当前画面"));
        connect(screenshot, &QAction::triggered, this, &MainWindow::takeScreenshot);
        auto* settings = menu.addAction(QStringLiteral("画面调节…"));
        connect(settings, &QAction::triggered, this, &MainWindow::showSettingsPanel);
        if (WallpaperMode::isSupported()) {
            auto* wallpaper = menu.addAction(m_wallpaperMode
                                                 ? QStringLiteral("退出动态壁纸")
                                                 : QStringLiteral("设为动态壁纸"));
            connect(wallpaper, &QAction::triggered, this, &MainWindow::toggleWallpaperMode);
        }
        menu.addSeparator();
    }

    auto* open = menu.addAction(QStringLiteral("打开文件…"));
    connect(open, &QAction::triggered, this, &MainWindow::openFileDialog);
    auto* openFolder = menu.addAction(QStringLiteral("打开文件夹…"));
    connect(openFolder, &QAction::triggered, this, &MainWindow::openFolderDialog);
    auto* playlist = menu.addAction(QStringLiteral("播放列表"));
    connect(playlist, &QAction::triggered, this, &MainWindow::togglePlaylist);
    auto* fullscreen = menu.addAction(isFullscreenState() ? QStringLiteral("退出全屏")
                                                    : QStringLiteral("全屏"));
    connect(fullscreen, &QAction::triggered, this, &MainWindow::toggleFullscreen);

    menu.addSeparator();
    auto* shortcutsAction = menu.addAction(QStringLiteral("快捷键一览"));
    connect(shortcutsAction, &QAction::triggered, this, &MainWindow::showShortcutHelp);

    auto* languageMenu = menu.addMenu(QStringLiteral("语言 / Language"));
    auto* languageGroup = new QActionGroup(languageMenu);
    languageGroup->setExclusive(true);
    const auto addLanguage = [&](I18n::Language language) {
        auto* action = languageMenu->addAction(I18n::languageName(language));
        action->setCheckable(true);
        action->setChecked(I18n::language() == language);
        languageGroup->addAction(action);
        connect(action, &QAction::triggered, this, [this, language] {
            I18n::setLanguage(language);
            showToast(QStringLiteral("开场语言已切换，下次启动生效"));
        });
    };
    addLanguage(I18n::Language::SimplifiedChinese);
    addLanguage(I18n::Language::English);

    menu.exec(globalPos);
    restartHideTimer();
}

void MainWindow::showSettingsPanel()
{
    m_hideTimer->stop();
    m_settingsPanel->showGeneral(QCursor::pos(), m_engine.hardwareDecoding(),
                                 m_showIntro);
}

void MainWindow::takeScreenshot()
{
    const QImage frame = m_engine.currentFrame();
    if (frame.isNull()) {
        showToast(QStringLiteral("当前没有可截取的画面"));
        return;
    }

    QString directory = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (directory.isEmpty())
        directory = QDir::homePath();
    directory += QStringLiteral("/MatrixPlayer");
    if (!QDir().mkpath(directory)) {
        showToast(QStringLiteral("无法创建截图目录"));
        return;
    }

    const QString fileName =
        QStringLiteral("MatrixPlayer_%1.png")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
    const QString path = QDir(directory).filePath(fileName);
    if (frame.save(path, "PNG")) {
        showToast(QStringLiteral("截图已保存：%1").arg(path));
    } else {
        showToast(QStringLiteral("截图保存失败"));
    }
}

void MainWindow::handlePlaybackFinished()
{
    if (!m_engine.hasMedia())
        return;

    QSettings().remove(progressKey(m_engine.mediaPath()));

    const int current = m_playlistModel.currentIndex();
    const int next = m_playlistModel.nextIndex(true);

    if (m_playlistModel.loopMode() == PlaylistManager::LoopMode::SingleLoop) {
        m_engine.seek(0);
        m_engine.play();
        return;
    }
    if (next >= 0) {
        if (next == current) {
            m_engine.seek(0);
            m_engine.play();
        } else {
            playIndex(next);
        }
        return;
    }

    // 播放结束保留最后一帧，避免清空 OpenGL 画面后露出桌面。
    const QImage lastFrame = m_engine.currentFrame();
    const double lastAspect = m_engine.currentAspect();
    stopPlayback();
    if (!lastFrame.isNull()) {
        m_emptyState->hide();
        m_video->setFrame(lastFrame, lastAspect);
    }
    showToast(QStringLiteral("播放结束"));
}

void MainWindow::showToast(const QString& text)
{
    m_toast->showMessage(text);
    m_toast->raise();
}

void MainWindow::showControls()
{
    if (!m_controlBar)
        return;
    const bool wasHidden =
        !m_controlBar->isVisible() || (isFullscreenState() && !m_titleBar->isVisible());
    if (isFullscreenState()) {
        m_titleBar->show();
        m_titleBar->raise();
    }
    m_controlBar->show();
    m_controlBar->raise();
    unsetCursor();
    if (wasHidden)
        positionOverlays();
    m_controlBar->update();
}

void MainWindow::hideControls()
{
    if (m_settingsPanel && m_settingsPanel->isVisible())
        return;
    if (m_controlBar->underMouse() || m_titleBar->underMouse())
        return;

    if (isFullscreenState()) {
        m_titleBar->hide();
        m_controlBar->hide();
        positionOverlays();
        setCursor(Qt::BlankCursor);
        return;
    }

    if (!m_engine.hasMedia() || m_engine.state() != PlayerEngine::State::Playing)
        return;
    if (!m_engine.mediaInfo().hasVideo)
        return;

    m_controlBar->hide();
}

void MainWindow::restartHideTimer()
{
    if (!m_hideTimer)
        return;
    m_hideTimer->stop();
    if (isFullscreenState() ||
        (m_engine.state() == PlayerEngine::State::Playing && m_engine.hasMedia()))
        m_hideTimer->start();
}

QString MainWindow::progressKey(const QString& path) const
{
    const QByteArray digest =
        QCryptographicHash::hash(QFileInfo(path).absoluteFilePath().toUtf8(),
                                 QCryptographicHash::Md5)
            .toHex();
    return QStringLiteral("progress/") + QString::fromLatin1(digest);
}

qint64 MainWindow::loadResumePosition(const QString& path) const
{
    return QSettings().value(progressKey(path), 0).toLongLong();
}

void MainWindow::saveProgress() const
{
    if (!m_engine.hasMedia())
        return;
    const QString path = m_engine.mediaPath();
    if (path.isEmpty())
        return;
    QSettings settings;
    settings.setValue(progressKey(path), m_engine.positionMs());
    settings.setValue(QStringLiteral("playlist/lastFile"), path);
}

void MainWindow::positionOverlays()
{
    if (!m_body)
        return;
    const QRect area = m_body->rect();
    // 覆盖式布局：视频区域铺满到窗口底部，控制栏透明浮在视频之上。
    QRect videoArea(0, 0, area.width(), area.height());
    if (m_playlistVisible && !isFullscreenState())
        videoArea.setWidth(area.width() - m_playlistWidth);

    m_video->setGeometry(videoArea);
    m_emptyState->setGeometry(videoArea);
    m_subtitleOverlay->setGeometry(videoArea);

    m_playlistPanel->setVisible(m_playlistVisible && !m_playlistCollapsed
                                && !isFullscreenState());
    if (m_playlistVisible && !m_playlistCollapsed && !isFullscreenState()) {
        m_playlistPanel->setGeometry(area.width() - m_playlistWidth, 0, m_playlistWidth,
                                     area.height());
        m_playlistPanel->show();
    }

    if (isFullscreenState())
        m_titleBar->setGeometry(0, 0, area.width(), 52);

    const int overlayWidth =
        (m_playlistVisible && !m_playlistCollapsed && !isFullscreenState())
            ? area.width() - m_playlistWidth
            : area.width();
    m_controlBar->setGeometry(0, area.height() - ControlBarHeight, overlayWidth,
                              ControlBarHeight);

    if (m_playlistVisible && !m_playlistCollapsed && !isFullscreenState())
        m_playlistPanel->raise();
    if (isFullscreenState() && m_titleBar->isVisible())
        m_titleBar->raise();
    m_controlBar->raise();
    // 字幕位于控制栏之上，避免半透明工具栏遮挡字幕。
    m_subtitleOverlay->raise();

    if (m_playlistHandle) {
        // 展开时手柄右边缘紧贴面板左边界；折叠时贴窗口右侧内缘。均垂直居中。
        const int handleWidth = m_playlistHandle->width();
        const int handleX = m_playlistCollapsed
            ? area.width() - handleWidth
            : area.width() - PlaylistWidth - handleWidth;
        m_playlistHandle->setGeometry(handleX,
                                      (area.height() - m_playlistHandle->height()) / 2,
                                      handleWidth, m_playlistHandle->height());
        updatePlaylistHandle();
        if (m_playlistHandle->isVisible())
            m_playlistHandle->raise();
    }
    m_toast->raise();
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_body && event->type() == QEvent::Resize) {
        positionOverlays();
        return false;
    }

    if (watched == m_playlistHandle) {
        return false; // 悬停反馈由 IconButton 自身的图标颜色过渡完成
    }

    // 折叠状态下，只有鼠标在窗口内移动时才浮出展开柄，静止或移出窗口后收起。
    if (event->type() == QEvent::MouseMove && m_playlistCollapsed && m_playlistVisible) {
        auto* mouse = static_cast<QMouseEvent*>(event);
        if (frameGeometry().contains(mouse->globalPosition().toPoint())) {
            m_handleHoverShown = true;
            updatePlaylistHandle();
            m_expandHideTimer->start();
        }
    }

    // ---------------------------------------------------------------------
    // 手动拖动窗口：标题栏 / 顶部空白 / 视频画面都走同一条路径。
    // startSystemMove 在部分环境下无效，这里用全局坐标差值直接移动窗口。
    // ---------------------------------------------------------------------
    bool dragZone = false;
    if (auto* widget = qobject_cast<QWidget*>(watched)) {
        if (widget->window() == this) {
            const bool inControlBar =
                widget == m_controlBar || m_controlBar->isAncestorOf(widget);
            const bool inPlaylist =
                widget == m_playlistPanel || m_playlistPanel->isAncestorOf(widget);
            const bool interactive = qobject_cast<QAbstractButton*>(widget)
                || qobject_cast<QSlider*>(widget) || qobject_cast<QLineEdit*>(widget);
            dragZone = !inControlBar && !inPlaylist && !interactive
                && (widget == m_body || widget == m_titleBar
                    || m_body->isAncestorOf(widget) || m_titleBar->isAncestorOf(widget));
        }
    }
    if (dragZone) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            const QPoint local = mapFromGlobal(mouse->globalPosition().toPoint());
            constexpr int edge = 7;
            const bool onEdge = local.x() <= edge || local.x() >= width() - edge
                || local.y() <= edge || local.y() >= height() - edge;
            if (mouse->button() == Qt::LeftButton && !isFullscreenState() && !onEdge) {
                m_dragCandidate = true;
                m_dragActive = false;
                m_dragStartGlobal = mouse->globalPosition().toPoint();
                m_dragStartFrame = frameGeometry().topLeft();
                m_dragSource = watched;
                logDragEvent(QStringLiteral("press on %1 at %2,%3 frame %4,%5")
                                 .arg(watched->metaObject()->className())
                                 .arg(m_dragStartGlobal.x())
                                 .arg(m_dragStartGlobal.y())
                                 .arg(m_dragStartFrame.x())
                                 .arg(m_dragStartFrame.y()));            }
        } else if (event->type() == QEvent::MouseMove && m_dragCandidate
                   && (static_cast<QMouseEvent*>(event)->buttons() & Qt::LeftButton)) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            QPoint delta = mouse->globalPosition().toPoint() - m_dragStartGlobal;
            if (!m_dragActive && delta.manhattanLength() >= 4) {
                const QRect available = screen() ? screen()->availableGeometry() : QRect();
                bool nativeMaximized = false;
#ifdef Q_OS_WIN
                nativeMaximized = IsZoomed(reinterpret_cast<HWND>(winId())) != FALSE;
#endif
                const bool qtMaximized = isMaximized()
                    || windowState().testFlag(Qt::WindowMaximized);
                const bool looksMaximized = qtMaximized || nativeMaximized
                    || (available.isValid() && frameGeometry().left() <= 2
                        && frameGeometry().top() <= 2
                        && frameGeometry().width() >= available.width() - 4
                        && frameGeometry().height() >= available.height() - 4);
                if (looksMaximized) {
                    const QRect maxFrame = frameGeometry();
                    const QPoint cursor = mouse->globalPosition().toPoint();
                    const double relX = maxFrame.width() > 0
                        ? double(cursor.x() - maxFrame.left()) / maxFrame.width() : 0.5;
                    const double relY = maxFrame.height() > 0
                        ? double(cursor.y() - maxFrame.top()) / maxFrame.height() : 0.04;
                    showNormal();
#ifdef Q_OS_WIN
                    if (nativeMaximized)
                        ShowWindow(reinterpret_cast<HWND>(winId()), SW_RESTORE);
#endif
                    QRect target;
                    if (m_hasNormalGeometry) {
                        target = m_lastNormalGeometry;
                    } else if (available.isValid()) {
                        const QSize size(1280, 780);
                        target = QRect(QPoint(cursor.x() - int(relX * size.width()),
                                              cursor.y() - int(relY * size.height())),
                                       size);
                    } else {
                        target = QRect(0, 0, 1280, 780);
                    }
                    setGeometry(target);
                    m_dragStartFrame = target.topLeft();
                    m_dragStartGlobal =
                        QPoint(cursor.x() - int(relX * target.width()),
                               cursor.y() - int(relY * target.height()));
                    delta = cursor - m_dragStartGlobal;
                    logDragEvent(QStringLiteral("restore from maximized to %1,%2 %3x%4")
                                     .arg(target.x()).arg(target.y())
                                     .arg(target.width()).arg(target.height()));
                }
                m_dragActive = true;
                if (m_video)
                    m_video->cancelPendingClick();
                logDragEvent(QStringLiteral("start moving from %1,%2")
                                 .arg(m_dragStartFrame.x())
                                 .arg(m_dragStartFrame.y()));
            }
            if (m_dragActive) {
                move(m_dragStartFrame + delta);
                event->accept();
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonRelease) {
            if (m_dragActive) {
                logDragEvent(QStringLiteral("released at %1,%2")
                                 .arg(frameGeometry().left())
                                 .arg(frameGeometry().top()));
                m_dragActive = false;
                m_dragCandidate = false;
                m_dragSource = nullptr;
                event->accept();
                return true;
            }
            m_dragCandidate = false;
            m_dragSource = nullptr;
        }
    }

    if (event->type() == QEvent::Wheel &&
        (watched == m_video || watched == m_emptyState || watched == m_subtitleOverlay)) {
        auto* wheel = static_cast<QWheelEvent*>(event);
        const int steps = wheel->angleDelta().y() / 120;
        if (steps != 0) {
            if (wheel->modifiers() & Qt::ControlModifier) {
                seekRelative(steps * 5000);
                showToast(QStringLiteral("进度 %1 秒").arg(steps * 5));
            } else if (wheel->modifiers() == Qt::NoModifier) {
                const int volume = std::clamp(m_engine.volume() + steps * 5, 0, 100);
                m_engine.setVolume(volume);
                showToast(QStringLiteral("音量 %1%").arg(volume));
            }
            return true;
        }
    }

    auto* widget = qobject_cast<QWidget*>(watched);
    if (widget && (widget == this || isAncestorOf(widget))) {
        const auto resizeEdgesAt = [this](const QPoint& pos, int zone) {
            Qt::Edges edges;
            if (pos.x() <= zone)
                edges |= Qt::LeftEdge;
            if (pos.x() >= width() - zone)
                edges |= Qt::RightEdge;
            if (pos.y() <= zone)
                edges |= Qt::TopEdge;
            if (pos.y() >= height() - zone)
                edges |= Qt::BottomEdge;
            return edges;
        };
        const auto cursorForEdges = [](Qt::Edges edges) {
            const bool left = edges & Qt::LeftEdge;
            const bool right = edges & Qt::RightEdge;
            const bool top = edges & Qt::TopEdge;
            const bool bottom = edges & Qt::BottomEdge;
            if ((left && top) || (right && bottom))
                return Qt::SizeFDiagCursor;
            if ((right && top) || (left && bottom))
                return Qt::SizeBDiagCursor;
            if (left || right)
                return Qt::SizeHorCursor;
            if (top || bottom)
                return Qt::SizeVerCursor;
            return Qt::ArrowCursor;
        };
        switch (event->type()) {
        case QEvent::MouseMove:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::Wheel:
        case QEvent::KeyPress:
            if (event->type() == QEvent::MouseButtonPress && !isFullscreenState()
                && !isMaximized()) {
                const QPoint local = mapFromGlobal(QCursor::pos());
                constexpr int edge = 9;
                const Qt::Edges edges = resizeEdgesAt(local, edge);
                if (edges && windowHandle()) {
                    windowHandle()->startSystemResize(edges);
                    return true;
                }
            }
            if (event->type() == QEvent::MouseMove && !isFullscreenState() && !isMaximized()
                && !(static_cast<QMouseEvent*>(event)->buttons() & Qt::LeftButton)) {
                const Qt::Edges edges =
                    resizeEdgesAt(mapFromGlobal(static_cast<QMouseEvent*>(event)
                                                    ->globalPosition().toPoint()),
                                  9);
                setCursor(cursorForEdges(edges));
            }
            if (m_controlBar && !m_controlBar->isVisible())
                showControls();
            restartHideTimer();
            break;
        case QEvent::Enter:
            if (watched == m_controlBar || watched == m_titleBar)
                m_hideTimer->stop();
            break;
        case QEvent::Leave:
            if (watched == m_controlBar || watched == m_titleBar)
                restartHideTimer();
            break;
        default:
            break;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (m_wallpaperMode)
        exitWallpaperMode(false);
    if (!m_closing) {
        m_closing = true;
        saveProgress();
        saveSettings();
    }
    m_engine.stop();
    updatePlaylistUi();
    event->accept();
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MainWindow::dragMoveEvent(QDragMoveEvent* event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event)
{
    QStringList files;
    QStringList directories;
    for (const QUrl& url : event->mimeData()->urls()) {
        if (!url.isLocalFile())
            continue;
        const QFileInfo info(url.toLocalFile());
        if (info.isDir())
            directories << info.absoluteFilePath();
        else if (info.isFile() && PlaylistManager::isVideoFile(info.absoluteFilePath()))
            files << info.absoluteFilePath();
    }

    const int before = m_playlistModel.count();
    for (const QString& directory : directories)
        m_playlistModel.scanDirectory(directory);
    updatePlaylistUi();

    QString preferred = files.isEmpty() ? QString() : files.first();
    if (preferred.isEmpty() && m_playlistModel.count() > before)
        preferred = m_playlistModel.fileAt(before);

    addFilesAndPlay(files, preferred);
    event->acceptProposedAction();
}

void MainWindow::changeEvent(QEvent* event)
{
    QMainWindow::changeEvent(event);
    if (event->type() != QEvent::WindowStateChange || !m_titleBar)
        return;

    // 外部（系统菜单 / Win+↑ / 双击）改变最大化状态时同步状态机，
    // 全屏期间忽略，避免污染进入全屏前记录的状态。
    if (isFullscreenState())
        return;

    if (isMaximized() || windowState().testFlag(Qt::WindowMaximized)) {
        if (m_windowState != WindowState::Maximized)
            applyWindowState(WindowState::Maximized);
    } else if (m_windowState != WindowState::Normal) {
        applyWindowState(WindowState::Normal);
    }
    m_titleBar->setMaximized(m_windowState == WindowState::Maximized);
}

void MainWindow::applyWindowState(WindowState state)
{
    m_windowState = state;
    if (m_titleBar)
        m_titleBar->setMaximized(state != WindowState::Normal);
    updateWindowRounding();
}

void MainWindow::updateWindowRounding()
{
#ifdef Q_OS_WIN
    // 纯 DWM 圆角：普通窗口 12px 圆角，最大化/全屏改为方角。
    // 同时关闭系统亮色描边，避免圆角处露出白边。
    HWND hwnd = reinterpret_cast<HWND>(winId());
    if (!hwnd)
        return;
    const DWORD darkMode = 1u;
    DwmSetWindowAttribute(hwnd, 20, &darkMode, sizeof(darkMode)); // 深色标题/边框
    const DWORD preference = (m_windowState == WindowState::Normal) ? 2u : 1u;
    DwmSetWindowAttribute(hwnd, 33, &preference, sizeof(preference));
    const DWORD borderNone = 0x000D0908u; // 与窗口底色一致的深色描边（COLORREF: #08090D）
    DwmSetWindowAttribute(hwnd, 34, &borderNone, sizeof(borderNone));
#endif
}
