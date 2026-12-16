#include "ui/MainWindow.h"

#include "core/FFmpegUtils.h"
#include "core/ArchiveEngine.h"
#include "core/Demuxer.h"
#include "core/SubtitleOverlay.h"
#include "core/SubtitleService.h"
#include "core/TorrentEngine.h"
#include "core/UrlResolver.h"
#include "core/VideoRender.h"
#include "platform/WallpaperMode.h"
#include "ui/AdOverlay.h"
#include "ui/BrandLogo.h"
#include "ui/ControlBar.h"
#include "ui/EmptyState.h"
#include "ui/FileDialog.h"
#include "ui/ImageView.h"
#include "ui/ImageToolBar.h"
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
#include <QHBoxLayout>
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
#include <QDirIterator>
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
#include <QEventLoop>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QScreen>
#include <QSettings>
#include <QSlider>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QRunnable>
#include <QSystemTrayIcon>
#include <QThreadPool>
#include <QTimer>

static void mwSeekLog(const QString& message)
{
    QFile f(QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                .filePath(QStringLiteral("mp_seek.log")));
    if (f.open(QIODevice::Append | QIODevice::Text))
        f.write((QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz "))
                 + message + QLatin1Char('\n')).toUtf8());
}
#include <QUrl>
#include <QUrlQuery>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <QVector>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

#ifdef Q_OS_WIN
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace {

constexpr int PlaylistWidth = 320;
constexpr int PlaylistMinWidth = 240;
constexpr int PlaylistWidthSafetyMargin = 320; // 视频区域至少保留的宽度
constexpr int ControlBarHeight = 92;
constexpr int ImageToolBarHeight = 46;

// 种子 / 压缩包的文件子项都用「来源 + 标记 + 序号」表示，避免与真实路径冲突。
QString groupFileToken(const QString& source, const QString& marker, int index)
{
    return source + marker + QString::number(index);
}

bool parseGroupFileToken(const QString& token, const QString& marker, QString* source,
                         int* index)
{
    const int split = token.lastIndexOf(marker);
    if (split < 0)
        return false;
    bool ok = false;
    const int value = token.mid(split + marker.size()).toInt(&ok);
    if (!ok || value < 0)
        return false;
    if (source)
        *source = token.left(split);
    if (index)
        *index = value;
    return true;
}

QString torrentFileToken(const QString& source, int index)
{
    return groupFileToken(source, QStringLiteral("\nbtfile:"), index);
}

bool parseTorrentFileToken(const QString& token, QString* source, int* index)
{
    return parseGroupFileToken(token, QStringLiteral("\nbtfile:"), source, index);
}

QString archiveFileToken(const QString& source, int index)
{
    return groupFileToken(source, QStringLiteral("\narfile:"), index);
}

bool parseArchiveFileToken(const QString& token, QString* source, int* index)
{
    return parseGroupFileToken(token, QStringLiteral("\narfile:"), source, index);
}

QString torrentFileSize(qint64 bytes)
{
    if (bytes >= 1024LL * 1024LL * 1024LL)
        return QStringLiteral("%1 GB").arg(bytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
    if (bytes >= 1024LL * 1024LL)
        return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
    if (bytes >= 1024LL)
        return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 B").arg(bytes);
}
#ifdef Q_OS_WIN
constexpr int WallpaperHotkeyId = 0xB001;
// 壁纸模式下接管系统媒体键，让桌面播放时也能播放/暂停。
constexpr int WallpaperMediaHotkeyId = 0xB002;
#endif

// 播放列表左边缘的拖动分隔条：只负责显示，鼠标按下由 MainWindow 的全局事件过滤处理，
// 这样不会被「拖动窗口」的逻辑抢走。
class PlaylistResizeGrip : public QWidget {
public:
    explicit PlaylistResizeGrip(QWidget* parent)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setToolTip(QStringLiteral("拖动调整播放列表宽度，双击恢复默认"));
    }

    void setActive(bool active)
    {
        if (m_active == active)
            return;
        m_active = active;
        update();
    }

    void setHovered(bool hovered)
    {
        if (m_hovered == hovered)
            return;
        m_hovered = hovered;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        if (!m_hovered && !m_active)
            return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Theme::withAlpha(Theme::accent(), m_active ? 225 : 130));
        const qreal lineWidth = m_active ? 3.0 : 2.0;
        painter.drawRoundedRect(QRectF((width() - lineWidth) / 2.0, 0, lineWidth, height()),
                                lineWidth / 2.0, lineWidth / 2.0);
    }

private:
    bool m_hovered = false;
    bool m_active = false;
};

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

// 剧集地址比对忽略查询参数与末尾斜杠（同一集可能带 tvid 等追踪参数）。
QString pageKeyOf(QString url)
{
    const int query = url.indexOf(QLatin1Char('?'));
    if (query > 0)
        url.truncate(query);
    while (url.endsWith(QLatin1Char('/')))
        url.chop(1);
    return url;
}

// 在分集列表里定位某一集：完整地址 → tvid → 去参数比对。
// 爱奇艺每集页面地址相同，只有 tvid 不同，直接比 pageKey 会全部命中第一集。
int episodeIndexFor(const QList<UrlResolver::Episode>& episodes, const QString& url)
{
    if (url.isEmpty())
        return -1;
    for (int i = 0; i < episodes.size(); ++i) {
        if (episodes.at(i).url == url)
            return i;
    }
    const QString wantedTvId =
        QUrlQuery(QUrl(url)).queryItemValue(QStringLiteral("tvid"));
    if (!wantedTvId.isEmpty()) {
        for (int i = 0; i < episodes.size(); ++i) {
            if (QUrlQuery(QUrl(episodes.at(i).url)).queryItemValue(QStringLiteral("tvid"))
                == wantedTvId) {
                return i;
            }
        }
    }
    const QString wanted = pageKeyOf(url);
    for (int i = 0; i < episodes.size(); ++i) {
        if (pageKeyOf(episodes.at(i).url) == wanted)
            return i;
    }
    return -1;
}

// 临时诊断：记录所有会往播放列表写入条目的调用，定位「点剧集却多出一行」。
void logPlaylistDebug(const QString& message){
    QFile file(QDir::tempPath() + QStringLiteral("/matrixplayer_playlist.log"));
    if (!file.open(QIODevice::Append | QIODevice::Text))
        return;
    QTextStream stream(&file);
    stream << QDateTime::currentDateTime().toString(QStringLiteral("hh:mm:ss.zzz")) << ' '
           << message << '\n';
}

} // namespace

// 本地「下载」= 另存一份副本。大文件在 UI 线程里直接 QFile::copy 会把窗口卡死，
// 这里放到独立线程池中按块复制，进度通过事件队列回到主线程刷新提示。
class FileCopyTask : public QRunnable {
public:
    FileCopyTask(QObject* context, const QString& source, const QString& target,
                 std::shared_ptr<std::atomic_bool> cancel)
        : m_context(context)
        , m_source(source)
        , m_target(target)
        , m_cancel(std::move(cancel))
    {
        setAutoDelete(true);
    }

    void setProgressCallback(std::function<void(int)> callback)
    {
        m_progress = std::move(callback);
    }

    void setFinishedCallback(std::function<void(bool, const QString&)> callback)
    {
        m_finished = std::move(callback);
    }

    void run() override
    {
        QFile input(m_source);
        if (!input.open(QIODevice::ReadOnly)) {
            finish(false, QStringLiteral("无法读取源文件，请检查文件是否被占用"));
            return;
        }
        // 覆盖前先删掉旧文件：复制失败时不会留下半新半旧的残留。
        if (QFileInfo::exists(m_target) && !QFile::remove(m_target)) {
            finish(false, QStringLiteral("无法覆盖目标文件，请换一个位置"));
            return;
        }
        QFile output(m_target);
        if (!output.open(QIODevice::WriteOnly)) {
            finish(false, QStringLiteral("无法写入目标文件，请检查目录权限"));
            return;
        }

        const qint64 total = input.size();
        QByteArray buffer(1024 * 1024, '\0');
        qint64 copied = 0;
        int lastPercent = -2;
        QString error;
        while (!m_cancel->load()) {
            const qint64 read = input.read(buffer.data(), buffer.size());
            if (read < 0) {
                error = QStringLiteral("读取源文件失败");
                break;
            }
            if (read == 0)
                break;
            if (output.write(buffer.constData(), read) != read) {
                error = QStringLiteral("写入目标文件失败，请检查磁盘空间");
                break;
            }
            copied += read;
            const int percent =
                total > 0 ? static_cast<int>(std::min<qint64>(100, copied * 100 / total)) : -1;
            if (percent != lastPercent) {
                lastPercent = percent;
                postProgress(percent);
            }
        }
        output.close();
        input.close();

        if (m_cancel->load()) {
            QFile::remove(m_target);
            finish(false, QStringLiteral("已取消复制"));
            return;
        }
        if (!error.isEmpty()) {
            QFile::remove(m_target);
            finish(false, error);
            return;
        }
        finish(true, QString());
    }

private:
    void postProgress(int percent)
    {
        auto callback = m_progress;
        QMetaObject::invokeMethod(
            m_context,
            [callback, percent] {
                if (callback)
                    callback(percent);
            },
            Qt::QueuedConnection);
    }

    void finish(bool ok, const QString& message)
    {
        auto callback = m_finished;
        QMetaObject::invokeMethod(
            m_context,
            [callback, ok, message] {
                if (callback)
                    callback(ok, message);
            },
            Qt::QueuedConnection);
    }

    QObject* m_context = nullptr;
    QString m_source;
    QString m_target;
    std::shared_ptr<std::atomic_bool> m_cancel;
    std::function<void(int)> m_progress;
    std::function<void(bool, const QString&)> m_finished;
};

// 定义在后面，构造函数里的解析回调需要提前声明。
bool isHlsPlaylistPath(const QString& path);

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
    logPlaylistDebug(QStringLiteral("APP_START build=%1 %2")
                         .arg(QString::fromLatin1(__DATE__),
                              QString::fromLatin1(__TIME__)));

    m_urlResolver = new UrlResolver(this);
    connect(m_urlResolver, &UrlResolver::pageReady, this,
            [this](const UrlResolver::PagePreview& preview) {
                if (preview.isMedia && !preview.restricted &&
                    UrlResolver::isSupportedSiteUrl(preview.requestedUrl) &&
                    !preview.title.isEmpty()) {
                    storeSiteTitle(preview.requestedUrl, preview.title);
                }
                if (preview.isMedia && !preview.finalUrl.isEmpty()) {
                    logPlaylistDebug(QStringLiteral("pageReady req=%1 final=%2 directEpisode=%3 pendingIndex=%4")
                                         .arg(preview.requestedUrl, preview.finalUrl)
                                         .arg(m_directEpisodePlay ? 1 : 0)
                                         .arg(m_pendingPlayIndex));
                    m_pendingMediaTitle = preview.title;
                    m_pendingDurationMs = preview.durationMs;
                    m_streamingPlayback = preview.streaming;
                    // 只有「本次请求还没收到缓冲完成通知」时才清缓存路径；
                    // 小视频可能在开播前就下完了，这时要保留，否则进度条会一直拖不动。
                    if (preview.streaming && m_streamCachePageUrl != preview.requestedUrl)
                        m_streamCachePath.clear();
                    // 播放列表里点开的剧集：不写入列表，解析完成直接开播。
                    if (m_directEpisodePlay) {
                        m_directEpisodePlay = false;
                        playDirectResolved(preview.finalUrl);
                        return;
                    }
                    // 播放列表中保存的是站点原链接，解析完成后只替换本次打开的地址。
                    if (m_pendingPlayIndex >= 0) {
                        const int index = m_pendingPlayIndex;
                        m_pendingPlayIndex = -1;
                        playResolved(index, preview.finalUrl);
                        return;
                    }
                    // 解析结果本身是 HLS 清单（站点缓存 / 直链）：直接播放，不写入列表。
                    if (isHlsPlaylistPath(preview.finalUrl)) {
                        playDirectResolved(preview.finalUrl);
                        return;
                    }
                    // 从页面解析出来的直链不能当列表条目：条目名会变成一长串网址，
                    // 下次也无法重新解析。列表里保留原始页面地址 + 标题，直链只用于本次播放。
                    const QString pageUrl = preview.requestedUrl.isEmpty()
                                                ? preview.finalUrl
                                                : preview.requestedUrl;
                    if (pageUrl != preview.finalUrl) {
                        int index = m_playlistModel.files().indexOf(pageUrl);
                        if (index < 0)
                            index = m_playlistModel.addFile(pageUrl);
                        if (index >= 0) {
                            QString title = preview.title.trimmed();
                            if (title.isEmpty())
                                title = m_urlTitles.value(UrlResolver::sitePageUrl(pageUrl));
                            if (!title.isEmpty())
                                storeSiteTitle(pageUrl, title);
                            m_pendingPlayIndex = -1;
                            updatePlaylistUi();
                            playResolved(index, preview.finalUrl);
                            return;
                        }
                    }
                    openPath(preview.finalUrl, false);
                    return;
                }
                m_pendingPlayIndex = -1;
                m_directEpisodePlay = false;
                // 解析结果不是可播放的媒体：撤销剧集高亮，避免点亮一集却什么都没播。
                m_directEpisodeUrl.clear();
                m_playlistPanel->setPlayingEpisode(QString());
                showUrlPreview(preview.title, preview.notice, preview.cover, preview.finalUrl);
            });
    connect(m_urlResolver, &UrlResolver::failed, this, [this](const QString& message) {
        m_pendingPlayIndex = -1;
        m_directEpisodePlay = false;
        m_directEpisodeUrl.clear();
        m_playlistPanel->setPlayingEpisode(QString());
        m_pendingMediaTitle.clear();
        m_qualitySeekMs = -1;
        m_switchingQuality = false;
        // 解析失败的说明通常比较长，默认 2.2 秒一闪就没了；
        // 同时把欢迎页放回来，避免用户对着一块黑屏不知道发生了什么。
        if (!m_engine.hasMedia()) {
            m_video->clearFrame();
            m_emptyState->show();
            m_emptyState->raise();
            m_controlBar->setPlaying(false);
            m_playlistModel.setCurrentIndex(-1);
            updatePlaylistUi();
            m_titleBar->setTitle(QStringLiteral("MatrixPlayer"));
            setWindowTitle(QStringLiteral("MatrixPlayer"));
        }
        m_toast->showMessage(message, 6000);
        m_toast->raise();
    });
    connect(m_urlResolver, &UrlResolver::statusMessage, this,
            [this](const QString& message) { m_toast->showMessage(message, 15000); });
    connect(m_urlResolver, &UrlResolver::downloadProgress, this, [this](int percent) {
        m_toast->showMessage(QStringLiteral("正在下载并合并音视频… %1%").arg(percent), 15000);
    });
    connect(m_urlResolver, &UrlResolver::streamBuffered, this,
            [this](qint64 bytes, int) {
                // 只在开播前提示缓冲进度，开播后不再打扰。
                if (m_streamingPlayback || m_engine.hasMedia())
                    return;
                m_toast->showMessage(
                    QStringLiteral("正在缓冲…已下载 %1 MB").arg(bytes / (1024 * 1024)),
                    15000);
            });
    connect(m_urlResolver, &UrlResolver::streamFinished, this,
            [this](const QString& pageUrl, const QString& path, bool ok) {
                if (!ok) {
                    m_streamCachePath.clear();
                    m_streamCachePageUrl.clear();
                    m_pendingStreamSeekMs = -1;
                    return;
                }
                m_streamCachePath = path;
                m_streamCachePageUrl = pageUrl;
                if (!m_streamingPlayback)
                    return;
                if (m_pendingStreamSeekMs >= 0) {
                    // 缓冲期间用户拖过进度条：下载一完成就切到本地文件并跳过去。
                    const qint64 target = m_pendingStreamSeekMs;
                    m_pendingStreamSeekMs = -1;
                    switchToStreamCache(target);
                } else {
                    m_toast->showMessage(QStringLiteral("缓冲完成，现在可以拖动进度条"), 3000);
                }
            });
    connect(m_urlResolver, &UrlResolver::saveProgress, this, [this](int percent) {
        const QString message = m_batchDownloadActive
            ? QStringLiteral("正在批量下载 %1/%2 集… %3%")
                  .arg(m_batchDownloadIndex + 1)
                  .arg(m_batchDownloadEpisodes.size())
                  .arg(percent)
            : QStringLiteral("正在下载… %1%").arg(percent);
        m_toast->showMessage(message, 15000);
    });
    connect(m_urlResolver, &UrlResolver::saveFinished, this,
            [this](const QString& path, bool ok, const QString& message) {
                if (m_batchDownloadActive) {
                    if (ok) {
                        ++m_batchDownloadSuccesses;
                    } else {
                        ++m_batchDownloadFailures;
                        if (m_batchDownloadFirstError.isEmpty()) {
                            const QString episodeTitle =
                                m_batchDownloadEpisodes.value(m_batchDownloadIndex).title;
                            m_batchDownloadFirstError =
                                QStringLiteral("%1：%2")
                                    .arg(episodeTitle.isEmpty()
                                             ? QStringLiteral("某一集")
                                             : episodeTitle,
                                         message);
                        }
                    }
                    ++m_batchDownloadIndex;
                    QTimer::singleShot(0, this, &MainWindow::startNextEpisodeDownload);
                    return;
                }
                if (!ok) {
                    m_toast->showMessage(QStringLiteral("下载未完成：%1").arg(message), 6000);
                } else {
                    m_toast->showMessage(
                        QStringLiteral("已保存到 %1")
                            .arg(QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath())),
                        8000);
                }
                m_toast->raise();
            });
    connect(m_urlResolver, &UrlResolver::siteTitleReady, this,
            [this](const QString& url, const QString& title) {
                if (title.isEmpty())
                    return;
                storeSiteTitle(url, title);
                if (url == m_pendingTitleToastUrl) {
                    m_pendingTitleToastUrl.clear();
                    showToast(QStringLiteral("已添加：%1").arg(title));
                }
            });
    connect(m_urlResolver, &UrlResolver::episodesReady, this,
            [this](const QString& pageUrl, const QString& playlistTitle,
                   const QList<UrlResolver::Episode>& episodes) {
                handleSiteEpisodes(pageUrl, playlistTitle, episodes);
            });
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this,
            &MainWindow::onClipboardChanged);

    // 种子 / 磁力链接：自带顺序下载器，凑够缓冲再交给播放器。
    m_torrent = new TorrentEngine(this);
    connect(m_torrent, &TorrentEngine::statusMessage, this, [this](const QString& message) {
        logPlaylistDebug(QStringLiteral("torrentStatus %1").arg(message));
        m_toast->showMessage(message, 15000);
        m_toast->raise();
    });
    connect(m_torrent, &TorrentEngine::failed, this, [this](const QString& message) {
        logPlaylistDebug(QStringLiteral("torrentFailed %1").arg(message));
        m_toast->showMessage(message, 9000);
        m_toast->raise();
        if (!m_engine.hasMedia()) {
            m_emptyState->show();
            m_emptyState->raise();
        }
    });
    connect(m_torrent, &TorrentEngine::metadataReady, this,
            [this](const QString& title, const QList<TorrentEngine::File>& files) {
                logPlaylistDebug(QStringLiteral("torrentMetadata source=%1 title=%2 count=%3")
                                     .arg(m_torrentSource, title)
                                     .arg(files.size()));
                if (m_torrentSource.isEmpty() || files.isEmpty())
                    return;
                m_urlTitles.insert(m_torrentSource,
                                   title.trimmed().isEmpty()
                                       ? TorrentEngine::displayName(m_torrentSource)
                                       : title.trimmed());
                QList<UrlResolver::Episode> items;
                items.reserve(files.size());
                for (int i = 0; i < files.size(); ++i) {
                    UrlResolver::Episode item;
                    item.title = files.at(i).path;
                    item.url = torrentFileToken(m_torrentSource, i);
                    item.number = i + 1;
                    item.subtitle = torrentFileSize(files.at(i).length);
                    item.sizeBytes = files.at(i).length;
                    items.append(item);
                }
                // 先让整表接收最新标题和条目，再挂文件组，避免随后的一次 setFiles 把组清掉。
                updatePlaylistUi();
                m_playlistPanel->setFileGroup(m_torrentSource, items);
                logPlaylistDebug(QStringLiteral("torrentFiles source=%1 count=%2 first=%3 group=%4")
                                     .arg(m_torrentSource)
                                     .arg(items.size())
                                     .arg(items.isEmpty() ? QString() : items.first().title)
                                     .arg(m_playlistPanel->hasFileGroup(m_torrentSource) ? 1 : 0));
                if (m_pendingTorrentFileIndex >= 0) {
                    const int wanted = m_pendingTorrentFileIndex;
                    m_pendingTorrentFileIndex = -1;
                    QTimer::singleShot(0, this, [this, wanted] {
                        if (m_torrent && m_torrent->isActive())
                            m_torrent->selectFile(wanted);
                    });
                }
            });
    connect(m_torrent, &TorrentEngine::ready, this,
            [this](const QString& streamUrl, const QString& title) {
                // 本地流地址按「直接播放」处理：不跳列表下一集，但种子条目仍留在列表里。
                m_torrentStreamUrl = streamUrl;
                const int selected = m_torrent->selectedFileIndex();
                const QString token = selected >= 0 && !m_torrentSource.isEmpty()
                    ? torrentFileToken(m_torrentSource, selected)
                    : QString();
                playDirect(streamUrl, title);
                if (!token.isEmpty()) {
                    m_directEpisodeUrl = token;
                    m_directEpisodeTitle = title;
                    m_playlistPanel->setPlayingEpisode(token);
                    updatePlaylistUi();
                }
                m_toast->showMessage(
                    QStringLiteral("种子边下边播：%1").arg(title), 4000);
                m_toast->raise();
            });
    // 开播前显示缓冲进度；元数据还没到手时（total 为 0）保留状态提示，不刷「0 MB」。
    connect(m_torrent, &TorrentEngine::progress, this,
            [this](qint64 done, qint64 total) {
                if (m_engine.hasMedia() || total <= 0)
                    return;
                const QString text = done > 0
                    ? QStringLiteral("正在缓冲种子…%1 / %2 MB")
                          .arg(done / (1024 * 1024))
                          .arg(total / (1024 * 1024))
                    : QStringLiteral("种子信息已就绪，正在连接可下载 peer…");
                m_toast->showMessage(text, 15000);
                m_toast->raise();
            });

    // 压缩包：先用 7-Zip 列出包内音视频，选中条目后解压到缓存再交给播放器。
    m_archive = new ArchiveEngine(this);
    connect(m_archive, &ArchiveEngine::statusMessage, this, [this](const QString& message) {
        m_toast->showMessage(message, 15000);
        m_toast->raise();
    });
    connect(m_archive, &ArchiveEngine::failed, this, [this](const QString& message) {
        m_toast->showMessage(message, 9000);
        m_toast->raise();
        if (!m_engine.hasMedia()) {
            m_emptyState->show();
            m_emptyState->raise();
        }
    });
    connect(m_archive, &ArchiveEngine::metadataReady, this,
            [this](const QString& title, const QList<ArchiveEngine::File>& files) {
                if (m_archiveSource.isEmpty() || files.isEmpty())
                    return;
                m_urlTitles.insert(m_archiveSource,
                                   title.trimmed().isEmpty()
                                       ? ArchiveEngine::displayName(m_archiveSource)
                                       : title.trimmed());
                QList<UrlResolver::Episode> items;
                items.reserve(files.size());
                for (int i = 0; i < files.size(); ++i) {
                    UrlResolver::Episode item;
                    item.title = files.at(i).path;
                    item.url = archiveFileToken(m_archiveSource, i);
                    item.number = i + 1;
                    item.subtitle = torrentFileSize(files.at(i).length);
                    item.sizeBytes = files.at(i).length;
                    items.append(item);
                }
                // 先刷新整表再挂文件组，避免随后的 setFiles 把组清掉。
                updatePlaylistUi();
                m_playlistPanel->setFileGroup(m_archiveSource, items);

                const int wanted = m_pendingArchiveFileIndex;
                m_pendingArchiveFileIndex = -1;
                if (wanted >= 0 && wanted < files.size()) {
                    QTimer::singleShot(0, this, [this, wanted] {
                        if (m_archive && m_archive->isActive())
                            m_archive->play(wanted);
                    });
                } else {
                    m_toast->showMessage(
                        QStringLiteral("压缩包内找到 %1 个音视频文件，点击列表中的文件即可播放")
                            .arg(files.size()),
                        6000);
                    m_toast->raise();
                }
            });
    connect(m_archive, &ArchiveEngine::progress, this, [this](int percent) {
        if (m_engine.hasMedia())
            return;
        m_toast->showMessage(percent >= 0 ? QStringLiteral("正在解压…%1%").arg(percent)
                                          : QStringLiteral("正在解压…"),
                             15000);
        m_toast->raise();
    });
    connect(m_archive, &ArchiveEngine::ready, this,
            [this](const QString& localPath, const QString& title) {
                const int selected = m_archive ? m_archive->selectedFileIndex() : -1;
                const QString token =
                    selected >= 0 && !m_archiveSource.isEmpty()
                        ? archiveFileToken(m_archiveSource, selected)
                        : QString();
                if (m_archive)
                    m_archive->stop();
                // 解压结果是普通本地文件，直接按直链播放，不参与列表自动下一首。
                playDirect(localPath, title);
                if (!token.isEmpty()) {
                    m_directEpisodeUrl = token;
                    m_directEpisodeTitle = title;
                    m_playlistPanel->setPlayingEpisode(token);
                    updatePlaylistUi();
                }
                m_toast->showMessage(QStringLiteral("正在播放：%1").arg(title), 4000);
                m_toast->raise();
            });

    m_uiTimer = new QTimer(this);
    // 字幕命中按秒生效，40ms 只会让整个视频区大小的字幕层反复全量重绘；
    // 降到 12.5Hz 足够，且与窗口缩放动画叠加时明显少一次主线程争用。
    m_uiTimer->setInterval(80);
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

    // 图片幻灯片：图片模式下按空格开启，每 3 秒切下一张。
    m_slideshowTimer = new QTimer(this);
    m_slideshowTimer->setInterval(3000);
    connect(m_slideshowTimer, &QTimer::timeout, this, [this] {
        if (m_imageMode && m_slideshowEnabled)
            stepImage(1);
    });

    qApp->installEventFilter(this);
    createShortcuts();
    showControls();
    updatePlaylistUi();

    // 隐藏诊断参数：自动跑一轮最大化 / 还原动画后退出，用于测量缩放动画帧率。
    // 不模拟鼠标键盘、不抢占前台焦点，正常启动完全不受影响。
    if (qApp->arguments().contains(QStringLiteral("--bench-animation"))) {
        // 等启动初始化（Qt/GL/播放列表扫描）完全稳定后再测，避免首帧被冷启动拖慢。
        QTimer::singleShot(2500, this, [this] { toggleMaximized(); });
        QTimer::singleShot(4000, this, [this] { toggleMaximized(); });
        QTimer::singleShot(6000, this, [this] { close(); });
    }
}

MainWindow::~MainWindow()
{
#ifdef Q_OS_WIN
    UnregisterHotKey(reinterpret_cast<HWND>(winId()), WallpaperHotkeyId);
    UnregisterHotKey(reinterpret_cast<HWND>(winId()), WallpaperMediaHotkeyId);
#endif
    // 关闭窗口时让正在复制的本地文件尽快停下，避免线程池析构时卡住退出。
    if (m_localCopyCancel)
        m_localCopyCancel->store(true);
    if (m_localCopyPool)
        m_localCopyPool->waitForDone(3000);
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
    if (msg && msg->message == WM_HOTKEY && msg->wParam == WallpaperMediaHotkeyId) {
        if (m_wallpaperMode && m_engine.hasMedia())
            QTimer::singleShot(0, this, &MainWindow::togglePlayPause);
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

    m_rootLayout = new QVBoxLayout(root);
    m_rootLayout->setContentsMargins(0, 0, 0, 0);
    m_rootLayout->setSpacing(0);

    m_titleBar = new TitleBar(root);
    m_rootLayout->addWidget(m_titleBar);

    m_body = new QWidget(root);
    m_body->setObjectName(QStringLiteral("body"));
    m_body->installEventFilter(this);
    m_rootLayout->addWidget(m_body, 1);

    setCentralWidget(root);

    m_video = new VideoRender(m_body);
    // 图片浏览画布：默认隐藏，打开图片时覆盖在视频区之上。
    m_imageView = new ImageView(m_body);
    m_imageView->setVisible(false);
    connect(m_imageView, &ImageView::stepRequested, this, [this](int delta) {
        if (m_imageMode)
            stepImage(delta);
    });
    connect(m_imageView, &ImageView::contextMenuRequested, this,
            [this](const QPoint& globalPos) { showVideoContextMenu(globalPos); });
    connect(m_imageView, &ImageView::zoomChanged, this,
            [this](double scale, bool fit) {
                if (m_imageToolBar)
                    m_imageToolBar->setZoom(scale, fit);
            });

    // 图片浏览浮动工具栏：底部居中的半透明胶囊，随鼠标活动浮现 / 自动隐藏。
    m_imageToolBar = new ImageToolBar(m_body);
    m_imageToolBar->setVisible(false);
    connect(m_imageToolBar, &ImageToolBar::previousRequested, this, [this] { stepImage(-1); });
    connect(m_imageToolBar, &ImageToolBar::nextRequested, this, [this] { stepImage(1); });
    connect(m_imageToolBar, &ImageToolBar::zoomOutRequested, this, [this] {
        if (m_imageMode && m_imageView)
            m_imageView->zoomStep(-1);
    });
    connect(m_imageToolBar, &ImageToolBar::zoomInRequested, this, [this] {
        if (m_imageMode && m_imageView)
            m_imageView->zoomStep(1);
    });
    connect(m_imageToolBar, &ImageToolBar::fitRequested, this, [this] {
        if (m_imageMode && m_imageView)
            m_imageView->setFitMode();
    });
    connect(m_imageToolBar, &ImageToolBar::actualRequested, this, [this] {
        if (m_imageMode && m_imageView)
            m_imageView->setActualScale();
    });
    connect(m_imageToolBar, &ImageToolBar::rotateRequested, this, [this] {
        if (m_imageMode && m_imageView)
            m_imageView->rotateClockwise();
    });
    connect(m_imageToolBar, &ImageToolBar::slideshowRequested, this,
            &MainWindow::toggleImageSlideshow);
    connect(m_imageToolBar, &ImageToolBar::exitRequested, this,
            [this] { leaveImageMode(true); });
    m_emptyState = new EmptyState(m_body);
    m_subtitleOverlay = new SubtitleOverlay(m_engine.subtitles(), m_body);
    m_playlistPanel = new PlaylistPanel(m_body);
    m_controlBar = new ControlBar(m_body);
    m_settingsPanel = new SettingsPanel(this);
    m_adOverlay = new AdOverlay(m_body);
    m_toast = new Toast(m_body);
    connect(m_toast, &Toast::actionTriggered, this, [this] {
        const QString url = m_pendingClipboardUrl;
        m_pendingClipboardUrl.clear();
        if (!url.isEmpty())
            handleUrl(url);
    });

    // 播放列表左边缘的拖动分隔条：拖动即改变面板宽度（视频区同步收缩）。
    // 播放列表左边缘的拖动分隔条：只做视觉提示，拖动由 eventFilter 统一处理。
    if (auto* grip = new PlaylistResizeGrip(m_body)) {
        grip->setVisible(false);
        m_playlistGrip = grip;
    }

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

    // 纯沉浸式无边框模式的退出按钮：标题栏隐藏后浮在画面右上角，点击回到普通窗口。
    m_immersiveExitButton = new IconButton(IconButton::Icon::Restore, m_body);
    m_immersiveExitButton->setIconSize(13);
    m_immersiveExitButton->setFixedSize(28, 28);
    m_immersiveExitButton->setFlatBackground(true);
    m_immersiveExitButton->setToolTip(QStringLiteral("退出无边框模式 (Ctrl+Shift+M / Esc)"));
    m_immersiveExitButton->setVisible(false);
    connect(m_immersiveExitButton, &QAbstractButton::clicked, this,
            [this] { setImmersiveMode(false); });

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
    connect(m_titleBar, &TitleBar::miniClicked, this, &MainWindow::toggleImmersiveMode);
    connect(m_titleBar, &TitleBar::closeClicked, this, &QWidget::close);
    connect(m_emptyState, &EmptyState::openClicked, this, &MainWindow::openFileDialog);
    connect(m_video, &VideoRender::doubleClicked, this,
            [this] { setFullscreen(!isFullscreenState()); });

    connect(m_controlBar, &ControlBar::playPauseClicked, this, &MainWindow::togglePlayPause);
    connect(m_controlBar, &ControlBar::previousClicked, this, &MainWindow::playPrevious);
    connect(m_controlBar, &ControlBar::nextClicked, this, &MainWindow::playNext);
    connect(m_controlBar, &ControlBar::stopClicked, this, &MainWindow::stopPlayback);
    connect(m_controlBar, &ControlBar::seekRequested, this, [this](qint64 position) {
        mwSeekLog(QStringLiteral("seekRequested pos=%1 scrubFlagBefore=%2")
                      .arg(position).arg(m_scrubbing));
        m_scrubbing = false;
        if (m_streamingPlayback) {
            // 边下边播的管道容器没有索引，不能随机 seek。缓冲完成后换成本地文件
            // 再跳；没完成就先记住目标，别让这一次拖动白费。
            m_pendingStreamSeekMs = position;
            if (m_streamCachePath.isEmpty()) {
                showToast(QStringLiteral("正在缓冲，完成后自动跳到 %1")
                              .arg(FFmpegUtils::formatTime(position)));
                m_controlBar->setTime(m_engine.positionMs(), m_engine.durationMs());
                return;
            }
            switchToStreamCache(position);
            m_pendingStreamSeekMs = -1;
            showControls();
            return;
        }
        m_pendingStreamSeekMs = -1;
        mwSeekLog(QStringLiteral("engine.seek pos=%1").arg(position));
        m_engine.seek(position);
        showControls();
    });
    connect(m_controlBar, &ControlBar::scrubbing, this, [this](qint64 position) {
        mwSeekLog(QStringLiteral("scrubbing pos=%1").arg(position));
        m_scrubbing = true;
        m_scrubPosition = position;
        // 左侧时间跟着鼠标走，与滑块、悬停气泡一致；否则拖动时文字仍显示
        // 实际播放位置，看起来就是「拖过去的时间不准」。
        m_controlBar->setScrubTime(position);
        m_subtitleOverlay->setTime(position / 1000.0);
        restartHideTimer();
    });
    connect(m_controlBar, &ControlBar::scrubStarted, this, [this] {
        m_scrubbing = true;
        m_scrubPosition = m_engine.positionMs();
        mwSeekLog(QStringLiteral("scrubStarted pos=%1").arg(m_scrubPosition));
    });
    connect(m_controlBar, &ControlBar::scrubEnded, this, [this] {
        // 拖动异常中断（失焦、切换窗口、seekable 变化）时兜底复位，
        // 避免 m_scrubbing 残留让进度条再也不跟随播放位置。
        m_scrubbing = false;
        mwSeekLog(QStringLiteral("scrubEnded"));
    });
    connect(m_controlBar, &ControlBar::volumeChanged, &m_engine, &PlayerEngine::setVolume);
    connect(m_controlBar, &ControlBar::muteToggled, this,
            [this] { m_engine.setMuted(!m_engine.isMuted()); });
    connect(m_controlBar, &ControlBar::speedMenuRequested, this,
            [this] { showSpeedMenu(QCursor::pos()); });
    connect(m_controlBar, &ControlBar::qualityMenuRequested, this,
            [this] { showQualityMenu(QCursor::pos()); });
    connect(m_controlBar, &ControlBar::subtitleMenuRequested, this,
            [this] { showSubtitleMenu(QCursor::pos()); });
    connect(m_controlBar, &ControlBar::audioMenuRequested, this,
            [this] { showAudioMenu(QCursor::pos()); });
    connect(m_controlBar, &ControlBar::screenshotClicked, this, &MainWindow::takeScreenshot);
    connect(m_controlBar, &ControlBar::downloadClicked, this,
            &MainWindow::downloadCurrentMedia);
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
    connect(m_playlistPanel, &PlaylistPanel::addUrlRequested, this,
            [this] { openUrlDialog(true); });
    connect(m_playlistPanel, &PlaylistPanel::addMagnetRequested, this,
            &MainWindow::openMagnetDialog);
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
        m_replayMedia.clear();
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
    connect(m_playlistPanel, &PlaylistPanel::episodeActivated, this,
            [this](const QString& url, const QString& title) {
                QString source;
                int fileIndex = -1;
                if (parseTorrentFileToken(url, &source, &fileIndex)) {
                    playTorrentFile(url, title);
                    return;
                }
                if (parseArchiveFileToken(url, &source, &fileIndex)) {
                    playArchiveFile(url, title);
                    return;
                }
                playSiteEpisode(UrlResolver::Episode{title, url, 0});
            });
    connect(m_playlistPanel, &PlaylistPanel::episodesRequested, this,
            [this](const QString& pageUrl) {
                if (pageUrl.isEmpty())
                    return;
                // 双击一个条目：展开它在整部剧里的全部剧集。
                if (m_playlistPanel->hasAnyGroup(pageUrl)) {
                    m_playlistPanel->toggleEpisodeGroup(pageUrl);
                    return;
                }
                if (!UrlResolver::isSupportedSiteUrl(pageUrl)) {
                    // 本地视频本来就没有剧集：双击直接播放这一条。
                    const int index = m_playlistModel.files().indexOf(pageUrl);
                    if (index >= 0)
                        playIndex(index);
                    return;
                }
                requestSiteEpisodes(pageUrl, SiteIntent::Expand);
            });
    connect(m_playlistPanel, &PlaylistPanel::batchDownloadRequested, this,
            &MainWindow::downloadEpisodes);

    connect(m_settingsPanel, &SettingsPanel::pictureChanged, &m_engine,
            &PlayerEngine::setPictureParams);
    connect(m_settingsPanel, &SettingsPanel::introChanged, this, [this](bool enabled) {
        m_showIntro = enabled;
        QSettings().setValue(QStringLiteral("ui/showIntro"), enabled);
        showToast(enabled ? QStringLiteral("已开启启动开场动画")
                          : QStringLiteral("已关闭启动开场动画"));
    });
    connect(m_settingsPanel, &SettingsPanel::themeSelected, this, [this](const QString& id) {
        setUiTheme(id, true);
    });
    connect(m_settingsPanel, &SettingsPanel::customThemeSelected, this, [this](const QColor& color) {
        QSettings().setValue(QStringLiteral("ui/customAccent"), color.name());
        setUiTheme(QStringLiteral("custom"), true);
    });
    connect(m_settingsPanel, &SettingsPanel::hardwareChanged, this, [this](bool enabled) {
        m_engine.setHardwareDecoding(enabled);
        QSettings().setValue(QStringLiteral("video/hardware"), enabled);
        showToast(enabled ? QStringLiteral("已启用硬件解码")
                          : QStringLiteral("已切换为软件解码"));
    });
    connect(m_settingsPanel, &SettingsPanel::lowMemoryChanged, this, [this](bool enabled) {
        m_engine.setLowMemoryMode(enabled);
        QSettings().setValue(QStringLiteral("video/lowMemory"), enabled);
        showToast(enabled ? QStringLiteral("已启用低内存模式")
                          : QStringLiteral("已关闭低内存模式"));
    });
    // 原「迷你模式」入口统一改为无边框模式（隐藏标题栏与播放列表，只留画面）。
    connect(m_settingsPanel, &SettingsPanel::borderlessModeChanged, this,
            &MainWindow::setImmersiveMode);
    connect(m_settingsPanel, &SettingsPanel::windowOpacityChanged, this,
            &MainWindow::applyWindowOpacity);
    connect(m_settingsPanel, &SettingsPanel::subtitleAppearanceChanged, this,
            [this](double scale, const QColor& color, bool overrideColor, int position,
                   double offset) {
                m_subtitleOverlay->setFontScale(scale);
                m_subtitleOverlay->setTextColor(color);
                m_subtitleOverlay->setColorOverride(overrideColor);
                m_subtitleOverlay->setPositionMode(position);
                m_subtitleOverlay->setVerticalOffset(offset);
                QSettings settings;
                settings.setValue(QStringLiteral("subtitle/fontScale"), scale);
                settings.setValue(QStringLiteral("subtitle/color"), color.name());
                settings.setValue(QStringLiteral("subtitle/override"), overrideColor);
                settings.setValue(QStringLiteral("subtitle/position"), position);
                settings.setValue(QStringLiteral("subtitle/offset"), offset);
            });
    connect(m_settingsPanel, &SettingsPanel::subtitleVisibilityChanged, this,
            [this](bool enabled) {
                m_subtitleOverlay->setEnabled(enabled);
                QSettings().setValue(QStringLiteral("subtitle/enabled"), enabled);
            });
    connect(m_settingsPanel, &SettingsPanel::subtitleOutlineChanged, this,
            [this](double scale, bool overrideEnabled) {
                m_subtitleOverlay->setOutlineScale(scale);
                m_subtitleOverlay->setOutlineOverride(overrideEnabled);
                QSettings settings;
                settings.setValue(QStringLiteral("subtitle/outlineScale"), scale);
                settings.setValue(QStringLiteral("subtitle/outlineOverride"), overrideEnabled);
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
        if (m_trayPlayAction)
            m_trayPlayAction->setText(playing ? QStringLiteral("暂停")
                                              : QStringLiteral("播放"));
        if (playing) {
            restartHideTimer();
        } else {
            showControls();
            m_hideTimer->stop();
        }
    });
    connect(&m_engine, &PlayerEngine::positionChanged, this, [this](qint64 position) {
        static qint64 lastLogged = -1;
        if (lastLogged >= 0 && qAbs(position - lastLogged) > 1500)
            mwSeekLog(QStringLiteral("positionChanged jump %1 -> %2 scrubbing=%3")
                          .arg(lastLogged).arg(position).arg(m_scrubbing));
        lastLogged = position;
        if (m_scrubbing)
            return; // 预览期间保留鼠标位置的时间文字，不用实际播放位置覆盖
        m_controlBar->setTime(position, m_engine.durationMs());
    });
    connect(&m_engine, &PlayerEngine::durationChanged, this, [this](qint64 duration) {
        m_controlBar->setTime(m_engine.positionMs(), duration);
    });
    connect(&m_engine, &PlayerEngine::seekableChanged, this, [this](bool seekable) {
        // 边下边播的管道容器天然不可 seek，滑块仍要能拖（拖动会记住目标位置，
        // 缓冲完成后切到本地文件再跳）。open() 会在 mediaOpened 之后发这个信号，
        // 不能让它把 handleMediaOpened 里刚设好的可拖状态覆盖掉。
        m_controlBar->setSeekable(seekable || m_streamingPlayback);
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

    addShortcut(QKeySequence(Qt::Key_Space), [this] {
        if (m_imageMode) {
            toggleImageSlideshow();
            return;
        }
        togglePlayPause();
    });
    addShortcut(QKeySequence(Qt::Key_Left), [this] {
        if (m_imageMode) {
            stepImage(-1);
            return;
        }
        seekRelative(-5000);
    });
    addShortcut(QKeySequence(Qt::Key_Right), [this] {
        if (m_imageMode) {
            stepImage(1);
            return;
        }
        seekRelative(5000);
    });
    addShortcut(QKeySequence(QStringLiteral("Shift+Left")), [this] { seekRelative(-30000); });
    addShortcut(QKeySequence(QStringLiteral("Shift+Right")), [this] { seekRelative(30000); });
    addShortcut(QKeySequence(Qt::Key_Up), [this] {
        m_engine.setVolume(std::min(100, m_engine.volume() + 5));
    });
    addShortcut(QKeySequence(Qt::Key_Down), [this] {
        m_engine.setVolume(std::max(0, m_engine.volume() - 5));
    });
    addShortcut(QKeySequence(Qt::Key_M), [this] { m_engine.setMuted(!m_engine.isMuted()); });
    addShortcut(QKeySequence(Qt::Key_S), [this] {
        if (!m_imageMode)
            takeScreenshot();
    });
    addShortcut(QKeySequence(QStringLiteral("Ctrl+D")), [this] { downloadCurrentMedia(); });
    addShortcut(QKeySequence(Qt::Key_F), [this] { setFullscreen(!isFullscreenState()); });
    addShortcut(QKeySequence(Qt::Key_Escape), [this] {
        if (isFullscreenState())
            setFullscreen(false);
        else if (m_immersiveMode)
            setImmersiveMode(false);
        else if (m_imageMode)
            leaveImageMode(true);
        else if (m_miniMode)
            setMiniMode(false);
    });
    addShortcut(QKeySequence::Open, [this] { openFileDialog(); });
    addShortcut(QKeySequence(QStringLiteral("Ctrl+L")), [this] { togglePlaylist(); });
    addShortcut(QKeySequence(QStringLiteral("Ctrl+F")), [this] { openFolderDialog(); });
    addShortcut(QKeySequence(QStringLiteral("Ctrl+V")), [this] { pasteClipboardUrl(); });
    addShortcut(QKeySequence(QStringLiteral("Ctrl+U")), [this] { openUrlDialog(); });
    addShortcut(QKeySequence(QStringLiteral("Ctrl+M")), [this] { openMagnetDialog(); });
    addShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+M")), [this] { toggleImmersiveMode(); });
    // 无边框模式的备用快捷键，与 Ctrl+Shift+M 等价。
    addShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+I")), [this] { toggleImmersiveMode(); });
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
    addShortcut(QKeySequence(Qt::Key_Delete), [this] {
        if (m_imageMode) {
            leaveImageMode(true);
            return;
        }
        stopPlayback();
    });
    // 图片浏览：缩放 / 适应 / 1:1 / 旋转。
    addShortcut(QKeySequence(Qt::Key_Plus), [this] {
        if (m_imageMode && m_imageView)
            m_imageView->zoomStep(1);
    });
    addShortcut(QKeySequence(Qt::Key_Equal), [this] {
        if (m_imageMode && m_imageView)
            m_imageView->zoomStep(1);
    });
    addShortcut(QKeySequence(Qt::Key_Minus), [this] {
        if (m_imageMode && m_imageView)
            m_imageView->zoomStep(-1);
    });
    addShortcut(QKeySequence(Qt::Key_0), [this] {
        if (m_imageMode && m_imageView)
            m_imageView->setFitMode();
    });
    addShortcut(QKeySequence(Qt::Key_1), [this] {
        if (m_imageMode && m_imageView)
            m_imageView->setActualScale();
    });
    addShortcut(QKeySequence(Qt::Key_R), [this] {
        if (m_imageMode && m_imageView)
            m_imageView->rotateClockwise();
    });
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
    m_engine.setLowMemoryMode(
        settings.value(QStringLiteral("video/lowMemory"), false).toBool());
    m_showIntro = settings.value(QStringLiteral("ui/showIntro"), false).toBool();
    setUiTheme(settings.value(QStringLiteral("ui/accentTheme"), QStringLiteral("violet"))
                   .toString(),
               false);
    // 主窗口不透明度：缺失或越界时按 100% 处理。
    applyWindowOpacity(
        qBound(30, settings.value(QStringLiteral("ui/opacity"), 100).toInt(), 100));
    m_engine.setPictureParams(settings.value(QStringLiteral("video/brightness"), 0).toInt(),
                              settings.value(QStringLiteral("video/contrast"), 0).toInt(),
                              settings.value(QStringLiteral("video/saturation"), 0).toInt());

    int loopMode = settings.value(QStringLiteral("playlist/loop"), 1).toInt();
    if (loopMode < 0 || loopMode > 4)
        loopMode = 1;
    m_playlistModel.setLoopMode(static_cast<PlaylistManager::LoopMode>(loopMode));
    updateLoopUi();

    m_videoQuality = settings.value(QStringLiteral("video/quality"), 0).toInt();
    if (m_videoQuality < -1 || m_videoQuality > 2160)
        m_videoQuality = 0;
    if (m_controlBar)
        m_controlBar->setQuality(qualityLabel(m_videoQuality), false);

    // 恢复已抓取过的站点视频标题，播放列表不必等 yt-dlp 重新解析。
    const QVariantMap titles = settings.value(QStringLiteral("playlist/titles")).toMap();
    for (auto it = titles.cbegin(); it != titles.cend(); ++it) {
        const QString title = it.value().toString().trimmed();
        if (!title.isEmpty())
            m_urlTitles.insert(it.key(), title);
    }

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
    m_subtitleOverlay->setEnabled(
        settings.value(QStringLiteral("subtitle/enabled"), true).toBool());
    m_subtitleOverlay->setOutlineScale(
        settings.value(QStringLiteral("subtitle/outlineScale"), 0.09).toDouble());
    m_subtitleOverlay->setOutlineOverride(
        settings.value(QStringLiteral("subtitle/outlineOverride"), false).toBool());

    m_playlistVisible =
        settings.value(QStringLiteral("ui/playlistVisible"), true).toBool();
    m_playlistCollapsed =
        settings.value(QStringLiteral("ui/playlistCollapsed"), false).toBool();
    // 恢复用户拖出来的宽度（限制在合理范围，避免旧配置把窗口挤没）。
    m_playlistPreferredWidth = qBound(PlaylistMinWidth,
                                      settings.value(QStringLiteral("ui/playlistWidth"),
                                                     PlaylistWidth)
                                          .toInt(),
                                      900);
    m_playlistWidth = m_playlistCollapsed ? 0 : m_playlistPreferredWidth;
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
        // 先把状态与过渡标记摆好，再让系统最大化：否则过渡期间的 resize
        // 会被当成「普通几何」记录下来，之后的「还原」就回不到小窗口。
        m_windowState = WindowState::Maximized;
        m_windowTransition = true;
        setWindowState(windowState() | Qt::WindowMaximized);
        m_windowTransition = false;
    }

    QStringList files = settings.value(QStringLiteral("playlist/files")).toStringList();
    // 旧版本会把站点解析出的本地清单（MatrixPlayerCache 下的 m3u8/m3u）当成视频存进列表，
    // 这类缓存文件不该出现在播放列表里，加载时直接丢弃。
    for (int i = files.size() - 1; i >= 0; --i) {
        const QString file = files.at(i);
        const bool hls = file.endsWith(QStringLiteral(".m3u8"), Qt::CaseInsensitive) ||
                         file.endsWith(QStringLiteral(".m3u"), Qt::CaseInsensitive);
        if (hls && QDir::fromNativeSeparators(file).contains(QStringLiteral("MatrixPlayerCache/")))
            files.removeAt(i);
    }
    m_playlistModel.setFiles(files);
    m_playlistModel.setCurrentIndex(
        settings.value(QStringLiteral("playlist/current"), -1).toInt());
    // 记住上次的当前视频：点播放按钮可直接续播，而不是弹打开文件对话框。
    if (m_playlistModel.currentIndex() >= 0 &&
        m_playlistModel.currentIndex() < m_playlistModel.count()) {
        m_replayMedia.playlistIndex = m_playlistModel.currentIndex();
    }

    m_titleBar->setMaximized(m_windowState == WindowState::Maximized || isMaximized());

    // 开机恢复纯沉浸式无边框模式：隐藏标题栏与播放列表的形态在首次显示前就位。
    if (settings.value(QStringLiteral("ui/immersive"), false).toBool()
        && !isFullscreenState()) {
        m_immersiveMode = true;
        m_playlistVisibleBeforeImmersive = m_playlistVisible;
        m_rootLayout->removeWidget(m_titleBar);
        m_titleBar->setParent(m_body);
        m_titleBar->hide();
        m_playlistVisible = false;
        m_playlistPanel->hide();
        m_playlistHandle->setVisible(false);
        m_controlBar->setPlaylistButtonHidden(true);
        if (m_immersiveExitButton) {
            m_immersiveExitButton->show();
            m_immersiveExitButton->raise();
        }
    }
    showControls();
}

void MainWindow::saveSettings()
{
    QSettings settings;
    settings.setValue(QStringLiteral("audio/volume"), m_engine.volume());
    settings.setValue(QStringLiteral("audio/muted"), m_engine.isMuted());
    settings.setValue(QStringLiteral("audio/speed"), m_engine.speed());
    settings.setValue(QStringLiteral("video/hardware"), m_engine.hardwareDecoding());
    settings.setValue(QStringLiteral("video/lowMemory"), m_engine.lowMemoryMode());
    settings.setValue(QStringLiteral("video/brightness"), m_engine.brightness());
    settings.setValue(QStringLiteral("video/contrast"), m_engine.contrast());
    settings.setValue(QStringLiteral("video/saturation"), m_engine.saturation());
    settings.setValue(QStringLiteral("playlist/loop"),
                      static_cast<int>(m_playlistModel.loopMode()));
    settings.setValue(QStringLiteral("playlist/files"), m_playlistModel.files());
    settings.setValue(QStringLiteral("playlist/current"), m_playlistModel.currentIndex());
    QVariantMap titles;
    for (auto it = m_urlTitles.cbegin(); it != m_urlTitles.cend(); ++it)
        titles.insert(it.key(), it.value());
    settings.setValue(QStringLiteral("playlist/titles"), titles);
    settings.setValue(QStringLiteral("video/quality"), m_videoQuality);
    // 迷你 / 沉浸式无边框期间隐藏的是展示状态，不污染用户偏好。
    const bool playlistVisibleToSave =
        m_miniMode ? m_playlistVisibleBeforeMini
        : m_immersiveMode ? m_playlistVisibleBeforeImmersive : m_playlistVisible;
    settings.setValue(QStringLiteral("ui/playlistVisible"), playlistVisibleToSave);
    // 迷你模式下记录的是进入前的普通窗口几何，避免下次启动以小窗尺寸启动。
    settings.setValue(QStringLiteral("ui/geometry"),
                      m_miniMode && !m_geometryBeforeMini.isEmpty() ? m_geometryBeforeMini
                                                                    : saveGeometry());
    settings.setValue(QStringLiteral("ui/opacity"), qRound(windowOpacity() * 100.0));
    settings.setValue(QStringLiteral("ui/maximized"),
                      m_windowState == WindowState::Maximized || isMaximized());
    settings.setValue(QStringLiteral("ui/immersive"), m_immersiveMode);
    settings.setValue(QStringLiteral("subtitle/fontScale"), m_subtitleOverlay->fontScale());
    settings.setValue(QStringLiteral("subtitle/color"),
                      m_subtitleOverlay->textColor().name());
    settings.setValue(QStringLiteral("subtitle/override"),
                      m_subtitleOverlay->colorOverride());
    settings.setValue(QStringLiteral("subtitle/position"),
                      m_subtitleOverlay->positionMode());
    settings.setValue(QStringLiteral("subtitle/offset"),
                      m_subtitleOverlay->verticalOffset());
    settings.setValue(QStringLiteral("subtitle/enabled"), m_subtitleOverlay->isEnabled());
    settings.setValue(QStringLiteral("subtitle/outlineScale"),
                      m_subtitleOverlay->outlineScale());
    settings.setValue(QStringLiteral("subtitle/outlineOverride"),
                      m_subtitleOverlay->outlineOverride());
    settings.setValue(QStringLiteral("ui/showIntro"), m_showIntro);
    settings.sync();
}

// 从路径判断是否为 HLS 清单（本地 .m3u8/.m3u，或带查询参数的网络 m3u8）。
bool isHlsPlaylistPath(const QString& path)
{
    QString probe = path.trimmed();
    const int query = probe.indexOf(QLatin1Char('?'));
    if (query >= 0)
        probe.truncate(query);
    return probe.endsWith(QStringLiteral(".m3u8"), Qt::CaseInsensitive) ||
           probe.endsWith(QStringLiteral(".m3u"), Qt::CaseInsensitive);
}

void MainWindow::playTorrent(const QString& source, int fileIndex)
{
    if (!m_torrent || source.trimmed().isEmpty())
        return;
    if (m_imageMode)
        leaveImageMode(false);
    m_replayMedia.clear();
    const QString trimmed = source.trimmed();
    logPlaylistDebug(QStringLiteral("playTorrent source=%1 fileIndex=%2")
                         .arg(trimmed)
                         .arg(fileIndex));
    m_torrentSource = trimmed;
    m_pendingTorrentFileIndex = fileIndex;
    // 换到种子播放时，之前还没解压完的压缩包任务不再需要。
    if (m_archive)
        m_archive->stop();

    // 种子/磁力也作为播放列表条目：先占位，拿到 info 段后再补标题和文件子列表。
    const int index = m_playlistModel.addFile(trimmed);
    if (index >= 0) {
        // 列表会把本地种子转成绝对路径；后续标题/分组必须用完全相同的 key。
        m_torrentSource = m_playlistModel.fileAt(index);
        // 先显示 dn / 哈希占位标题，避免磁力没有 host 和路径时列表出现空白。
        const QString fallbackTitle = TorrentEngine::displayName(m_torrentSource);
        if (m_urlTitles.value(m_torrentSource).trimmed().isEmpty() && !fallbackTitle.isEmpty())
            m_urlTitles.insert(m_torrentSource, fallbackTitle);
        m_playlistModel.setCurrentIndex(index);
        updatePlaylistUi();
    }

    if (m_engine.hasMedia()) {
        saveProgress();
        m_engine.stop();
    }
    // 种子播放走「直接播放」，不进列表的自动下一首逻辑。
    m_directPlayback = false;
    m_directEpisodeUrl.clear();
    m_directEpisodeTitle.clear();
    m_pendingPlayIndex = -1;
    m_torrentStreamUrl.clear();
    m_playlistPanel->setPlayingEpisode(QString());
    updatePlaylistUi();
    showControls();
    showToast(QStringLiteral("正在读取种子信息…"));
    m_torrent->start(trimmed);
}

void MainWindow::playTorrentFile(const QString& token, const QString& title)
{
    QString source;
    int fileIndex = -1;
    if (!parseTorrentFileToken(token, &source, &fileIndex))
        return;
    if (!m_torrent || source.isEmpty())
        return;

    m_replayMedia.clear();
    // 点的是另一个种子分组：重新读取那个种子，不能在当前会话上 selectFile。
    if (!m_torrent->isActive() || source != m_torrentSource) {
        playTorrent(source, fileIndex);
        return;
    }

    m_torrentSource = source;
    m_directEpisodeUrl = token;
    m_directEpisodeTitle = title;
    m_directPlayback = true;
    m_playlistPanel->setPlayingEpisode(token);

    if (m_engine.hasMedia()) {
        saveProgress();
        m_engine.stop();
    }
    m_torrent->selectFile(fileIndex);
}

void MainWindow::playArchive(const QString& archivePath, int fileIndex)
{
    if (!m_archive || archivePath.trimmed().isEmpty())
        return;
    if (m_imageMode)
        leaveImageMode(false);
    m_replayMedia.clear();
    m_archiveSource = QFileInfo(archivePath.trimmed()).absoluteFilePath();
    m_pendingArchiveFileIndex = fileIndex;

    // 压缩包本身作为播放列表条目，包内音视频挂成文件组。
    const int index = m_playlistModel.addFile(m_archiveSource);
    if (index >= 0) {
        m_archiveSource = m_playlistModel.fileAt(index);
        const QString fallbackTitle = ArchiveEngine::displayName(m_archiveSource);
        if (m_urlTitles.value(m_archiveSource).trimmed().isEmpty() && !fallbackTitle.isEmpty())
            m_urlTitles.insert(m_archiveSource, fallbackTitle);
        m_playlistModel.setCurrentIndex(index);
        updatePlaylistUi();
    }

    if (m_engine.hasMedia()) {
        saveProgress();
        m_engine.stop();
    }
    if (m_torrent)
        m_torrent->stop();
    m_directPlayback = false;
    m_directEpisodeUrl.clear();
    m_directEpisodeTitle.clear();
    m_pendingPlayIndex = -1;
    m_playlistPanel->setPlayingEpisode(QString());
    updatePlaylistUi();
    showControls();

    const QString title = ArchiveEngine::displayName(m_archiveSource);
    m_titleBar->setTitle(title);
    setWindowTitle(QStringLiteral("%1 — MatrixPlayer").arg(title));
    m_archive->open(m_archiveSource);
}

void MainWindow::playArchiveFile(const QString& token, const QString& title)
{
    QString source;
    int fileIndex = -1;
    if (!parseArchiveFileToken(token, &source, &fileIndex))
        return;
    if (!m_archive || source.isEmpty())
        return;

    m_replayMedia.clear();
    // 换了一个压缩包（或上一次会话已结束）：重新读取目录后再播放指定条目。
    if (!m_archive->isActive() || source != m_archiveSource) {
        playArchive(source, fileIndex);
        return;
    }

    m_archiveSource = source;
    m_directEpisodeUrl = token;
    m_directEpisodeTitle = title;
    m_directPlayback = true;
    m_playlistPanel->setPlayingEpisode(token);

    if (m_engine.hasMedia()) {
        saveProgress();
        m_engine.stop();
    }
    if (m_torrent)
        m_torrent->stop();
    m_archive->play(fileIndex);
}

void MainWindow::openPath(const QString& path)
{
    openPath(path, true);
}

void MainWindow::openPath(const QString& path, bool directHls)
{
    logPlaylistDebug(QStringLiteral("openPath path=%1 directHls=%2")
                         .arg(path)
                         .arg(directHls ? 1 : 0));
    // HLS 清单直接播放，不往播放列表里添加条目，也不接管列表的「下一集」逻辑。
    // 站点解析回调传 false：那种 finalUrl 的 m3u8 需要保留边下边播/标题等状态。
    if (directHls && isHlsPlaylistPath(path)) {
        playDirect(path, QString());
        return;
    }

    // 种子文件：交给 BT 引擎边下边播。
    if (TorrentEngine::looksLikeTorrent(path)) {
        playTorrent(path);
        return;
    }

    // 压缩包：展开包内音视频列表，选中后解压播放。
    if (ArchiveEngine::looksLikeArchive(path)) {
        playArchive(path);
        return;
    }

    // 图片：进入图片浏览模式，不加入视频播放列表。
    if (PlaylistManager::isImageFile(path) && QFileInfo(path).isFile()) {
        browseImages(QStringList{ QFileInfo(path).absoluteFilePath() }, 0);
        return;
    }

    if (PlaylistManager::isNetworkUrl(path)) {
        logPlaylistDebug(QStringLiteral("openPath(network) addFile path=%1").arg(path));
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
            // 目录里没有音视频时，有图片就直接开始浏览。
            const QStringList images = collectImageFiles(info.absoluteFilePath(), true);
            if (!images.isEmpty()) {
                browseImages(images, 0);
                return;
            }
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

    logPlaylistDebug(QStringLiteral("openPath(local) addFile path=%1").arg(info.absoluteFilePath()));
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
    QStringList images;
    QStringList media;
    for (const QString& file : files) {
        if (PlaylistManager::isImageFile(file))
            images << file;
        else
            media << file;
    }
    // 只选了图片：进入图片浏览；混选时视频优先，图片忽略。
    if (media.isEmpty() && !images.isEmpty()) {
        browseImages(images, 0);
        return;
    }
    addFilesAndPlay(media, media.first());
}

void MainWindow::openImageDialog()
{
    const QStringList files = FileDialog::pickImageFiles(this);
    if (files.isEmpty())
        return;
    browseImages(files, 0);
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
        // 目录里没有音视频时，有图片就直接开始浏览。
        QStringList images;
        for (const QString& dir : dirs)
            images << collectImageFiles(dir, true);
        if (!images.isEmpty()) {
            browseImages(images, 0);
            return;
        }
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
    if (QFileInfo::exists(text)) {
        openPath(text);
        return;
    }
    if (UrlResolver::classify(text) != UrlResolver::Kind::Invalid) {
        handleUrl(text);
        return;
    }
    showToast(QStringLiteral("剪贴板中没有可播放的链接"));
}

void MainWindow::onClipboardChanged()
{
    const QString text = QApplication::clipboard()->text().trimmed();
    if (text.isEmpty() || !UrlResolver::isClipboardCandidate(text)) {
        m_lastClipboardUrl.clear();
        return;
    }
    if (!isVisible() || isMinimized())
        return;
    if (text == m_lastClipboardUrl || text == m_engine.mediaPath())
        return;

    m_lastClipboardUrl = text;
    m_pendingClipboardUrl = text;
    const bool magnet = text.trimmed().startsWith(QStringLiteral("magnet:"),
                                                  Qt::CaseInsensitive);
    const QString site = UrlResolver::siteName(text);
    const QString message = magnet ? QStringLiteral("检测到磁力链接，是否播放？")
                            : site.isEmpty()
                                ? QStringLiteral("检测到视频链接，是否播放？")
                                : QStringLiteral("检测到 %1 链接，是否播放？").arg(site);
    m_toast->showAction(message, QStringLiteral("播放"), 9000);
    m_toast->raise();
}

void MainWindow::handleUrl(const QString& text)
{
    // 磁力链接 / 种子文件：直接边下边播。
    if (TorrentEngine::looksLikeTorrent(text)) {
        playTorrent(text);
        return;
    }

    const QString normalized = UrlResolver::normalizedUrl(text);
    if (normalized.isEmpty()) {
        showToast(QStringLiteral("无法识别的链接"));
        return;
    }

    m_lastClipboardUrl = normalized;
    m_pendingClipboardUrl.clear();
    m_toast->hide();

    const UrlResolver::Kind kind = UrlResolver::classify(normalized);
    if (kind == UrlResolver::Kind::DirectMedia || kind == UrlResolver::Kind::Hls) {
        openPath(normalized);
        return;
    }
    const QString siteUrl = UrlResolver::sitePageUrl(normalized);
    if (!siteUrl.isEmpty()) {
        // 先探测分集：剧集 / 多 P 视频弹分集列表，单集直接进入播放解析。
        requestSiteEpisodes(siteUrl, SiteIntent::Play);
        return;
    }
    if (kind == UrlResolver::Kind::Page) {
        if (m_urlResolver) {
            m_urlResolver->fetchPage(normalized);
            showToast(QStringLiteral("正在读取公开页面信息…"));
        }
        return;
    }
    showToast(QStringLiteral("无法识别的链接"));
}

void MainWindow::addUrl(const QString& text)
{
    // 种子/磁力加入播放列表分组，并由 BT 引擎边下边播。
    if (TorrentEngine::looksLikeTorrent(text)) {
        playTorrent(text);
        return;
    }

    const QString normalized = UrlResolver::normalizedUrl(text);
    if (normalized.isEmpty()) {
        showToast(QStringLiteral("无法识别的链接"));
        return;
    }

    const UrlResolver::Kind kind = UrlResolver::classify(normalized);
    const QString siteUrl = UrlResolver::sitePageUrl(normalized);
    if (!siteUrl.isEmpty()) {
        // 分集页面先让用户挑选：可选单集，也可整季加入播放列表。
        requestSiteEpisodes(siteUrl, SiteIntent::Add);
        return;
    }
    if (kind != UrlResolver::Kind::DirectMedia && kind != UrlResolver::Kind::Hls) {
        showToast(QStringLiteral("分享页无法加入播放列表，请提供视频直链或视频网站链接"));
        return;
    }

    if (m_playlistModel.files().contains(normalized)) {
        showToast(QStringLiteral("该视频地址已在播放列表中"));
        return;
    }
    if (m_playlistModel.addFile(normalized) < 0) {
        showToast(QStringLiteral("无法添加该视频地址"));
        return;
    }
    updatePlaylistUi();
    showToast(QStringLiteral("已添加视频地址"));
}

void MainWindow::requestSiteEpisodes(const QString& pageUrl, SiteIntent intent)
{
    if (!m_urlResolver) {
        showToast(QStringLiteral("链接解析模块不可用"));
        return;
    }
    m_siteIntent = intent;
    m_pendingSiteRequestUrl = pageUrl;
    m_urlResolver->setMaxHeight(m_videoQuality);
    const QString site = UrlResolver::siteName(pageUrl);
    // 站点分集探测需要联网，提示保留到结果返回。
    m_toast->showMessage(
        QStringLiteral("正在读取 %1 视频信息…")
            .arg(site.isEmpty() ? QStringLiteral("站点") : site),
        15000);
    m_toast->raise();
    m_urlResolver->fetchEpisodes(pageUrl);
}

void MainWindow::handleSiteEpisodes(const QString& pageUrl, const QString& playlistTitle,
                                    const QList<UrlResolver::Episode>& episodes)
{
    logPlaylistDebug(QStringLiteral("handleSiteEpisodes url=%1 n=%2 pending=%3 directEpisode=%4")
                         .arg(pageUrl)
                         .arg(episodes.size())
                         .arg(m_pendingSiteRequestUrl)
                         .arg(m_directEpisodePlay ? 1 : 0));
    // 直接播放剧集时不做分集入库，避免点一集就在列表里多出一行。
    if (m_directEpisodePlay) {
        if (!pageUrl.isEmpty() && !playlistTitle.isEmpty())
            storeSiteTitle(pageUrl, playlistTitle);
        return;
    }

    // 解析器常把地址规范化（例如去掉 tvid），比对时忽略查询参数。
    auto pageKey = [](QString url) {
        const int query = url.indexOf(QLatin1Char('?'));
        if (query > 0)
            url.truncate(query);
        return url;
    };
    const QString requestUrl = m_pendingSiteRequestUrl;
    if (requestUrl.isEmpty() || pageKey(requestUrl) != pageKey(pageUrl))
        return;
    const SiteIntent intent = m_siteIntent;
    m_pendingSiteRequestUrl.clear();
    // 列表里保存的原始地址（可能带 tvid），剧集组以它为 key。
    const QString rowUrl = requestUrl;

    // 双击展开：只要剧集，不改变播放状态。
    if (intent == SiteIntent::Expand) {
        if (episodes.size() > 1) {
            m_playlistPanel->setEpisodeGroup(rowUrl, episodes);
            if (!playlistTitle.isEmpty())
                storeSiteTitle(rowUrl, playlistTitle);
            showToast(QStringLiteral("已展开全部 %1 集").arg(episodes.size()));
            return;
        }
        // 没有更多剧集（单集 / 取不到列表）：双击就当作播放，直接开这一条原视频。
        const UrlResolver::Episode episode =
            episodes.isEmpty() ? UrlResolver::Episode{QString(), pageUrl, 1} : episodes.first();
        const QString target = episode.url.isEmpty() ? pageUrl : episode.url;
        int index = m_playlistModel.files().indexOf(target);
        if (index < 0)
            index = m_playlistModel.files().indexOf(rowUrl);
        if (index < 0)
            index = m_playlistModel.files().indexOf(pageUrl);
        if (index >= 0)
            m_pendingPlayIndex = index;
        if (!episode.title.isEmpty())
            storeSiteTitle(target, episode.title);
        logPlaylistDebug(QStringLiteral("handleSiteEpisodes(expand,no-extra) -> play index=%1 target=%2")
                             .arg(index)
                             .arg(target));
        showToast(QStringLiteral("开始播放"));
        resolveAndPlaySite(target, episode.title);
        return;
    }

    // 探测失败或只有一集：退回原来的单集解析流程，不额外打扰用户。
    if (episodes.size() <= 1) {
        const UrlResolver::Episode episode =
            episodes.isEmpty() ? UrlResolver::Episode{QString(), pageUrl, 1} : episodes.first();
        const QString target = episode.url.isEmpty() ? pageUrl : episode.url;
        if (intent == SiteIntent::Add) {
            addSiteUrlToPlaylist(target, episode.title);
            return;
        }
        // 从播放列表点进来的：解析结果（可能是本地 m3u8 缓存）只用来播放，
        // 不要再 addFile 成新条目，当前高亮的仍是用户点的那一行。
        int index = m_playlistModel.files().indexOf(target);
        if (index < 0)
            index = m_playlistModel.files().indexOf(rowUrl);
        if (index < 0)
            index = m_playlistModel.files().indexOf(pageUrl);
        if (index >= 0) {
            m_pendingPlayIndex = index;
            if (!episode.title.isEmpty())
                storeSiteTitle(target, episode.title);
            logPlaylistDebug(QStringLiteral("handleSiteEpisodes -> playInPlace index=%1 target=%2")
                                 .arg(index)
                                 .arg(target));
        }
        resolveAndPlaySite(target, episode.title);
        return;
    }

    QString title = playlistTitle;
    if (title.isEmpty())
        title = UrlResolver::siteName(pageUrl) + QStringLiteral(" 剧集");

    // 打开 / 粘贴一个剧集链接就是要看：挂上分集组后立刻播对应的一集，
    // 地址对不上（例如粘贴的是专辑页）就播第一集，避免只展开列表什么都不播。
    auto startPlayback = [this, &episodes, &rowUrl] {
        int position = episodeIndexFor(episodes, rowUrl);
        if (position < 0)
            position = 0;
        const UrlResolver::Episode& episode = episodes.at(position);
        if (!episode.title.isEmpty())
            storeSiteTitle(episode.url, episode.title);
        playSiteEpisode(episode);
    };

    // 这一行已经在播放列表里：只挂「全集」剧集组，不再添加新条目。
    const int existing = m_playlistModel.files().indexOf(rowUrl);
    if (existing >= 0) {
        m_playlistPanel->setEpisodeGroup(rowUrl, episodes);
        if (!playlistTitle.isEmpty())
            storeSiteTitle(rowUrl, playlistTitle);
        startPlayback();
        return;
    }

    addSiteEpisodeGroup(pageUrl, title, episodes);
    showToast(QStringLiteral("已展开 %1 集").arg(episodes.size()));
    startPlayback();
}

void MainWindow::resolveAndPlaySite(const QString& pageUrl, const QString& title)
{
    if (!m_urlResolver)
        return;
    m_replayMedia.clear();
    if (!title.isEmpty())
        storeSiteTitle(pageUrl, title);
    m_urlResolver->setMaxHeight(m_videoQuality);
    m_urlResolver->fetchPage(pageUrl);
}

void MainWindow::addSiteUrlToPlaylist(const QString& pageUrl, const QString& title)
{
    if (pageUrl.isEmpty())
        return;
    if (!title.isEmpty())
        storeSiteTitle(pageUrl, title);

    if (m_playlistModel.files().contains(pageUrl)) {
        showToast(QStringLiteral("该视频地址已在播放列表中"));
        return;
    }
    if (m_playlistModel.addFile(pageUrl) < 0) {
        showToast(QStringLiteral("无法添加该视频地址"));
        return;
    }
    logPlaylistDebug(QStringLiteral("addSiteUrlToPlaylist url=%1").arg(pageUrl));
    updatePlaylistUi();

    const QString knownTitle = m_urlTitles.value(pageUrl);
    if (!knownTitle.isEmpty()) {
        showToast(QStringLiteral("已添加：%1").arg(knownTitle));
        return;
    }
    m_pendingTitleToastUrl = pageUrl;
    if (m_urlResolver)
        m_urlResolver->fetchSiteTitle(pageUrl);
    showToast(QStringLiteral("已添加 %1 视频，正在获取标题…")
                  .arg(UrlResolver::siteName(pageUrl)));
}

void MainWindow::addSiteEpisodeGroup(const QString& pageUrl, const QString& title,
                                     const QList<UrlResolver::Episode>& episodes)
{
    if (pageUrl.isEmpty() || episodes.isEmpty())
        return;
    const int index = m_playlistModel.addFile(pageUrl);
    logPlaylistDebug(QStringLiteral("addSiteEpisodeGroup url=%1 index=%2")
                         .arg(pageUrl)
                         .arg(index));
    if (index < 0) {
        showToast(QStringLiteral("无法将剧集添加到播放列表"));
        return;
    }
    if (!title.isEmpty())
        storeSiteTitle(pageUrl, title);
    updatePlaylistUi();
    m_playlistPanel->setEpisodeGroup(pageUrl, episodes);
}

void MainWindow::playSiteEpisode(const UrlResolver::Episode& episode)
{
    if (episode.url.isEmpty())
        return;
    if (!episode.title.isEmpty())
        storeSiteTitle(episode.url, episode.title);

    // 已经在播放列表里的（之前添加过），直接播放那条记录，不重复添加。
    const int index = m_playlistModel.files().indexOf(episode.url);
    logPlaylistDebug(QStringLiteral("playSiteEpisode url=%1 inList=%2")
                         .arg(episode.url)
                         .arg(index));
    if (index >= 0) {
        m_directEpisodeUrl.clear();
        m_directSitePlayUrl = episode.url;
        playIndex(index);
        return;
    }
    // 不在列表里：直接解析播放，不往播放列表里新增条目。
    playDirectEpisode(episode.url, episode.title);
}

// 当前正在播放的剧集页地址：直接播放的用 m_directEpisodeUrl，
// 从播放列表里播的分集组条目则用该行地址（分组行的地址本身就是某一集）。
QString MainWindow::currentEpisodePage() const
{
    if (!m_directEpisodeUrl.isEmpty())
        return m_directEpisodeUrl;
    const QString current = m_playlistModel.currentFile();
    if (!current.isEmpty() && m_playlistPanel->hasEpisodeGroup(current))
        return current;
    return QString();
}

// 按剧集顺序切集：只在当前所属分集组内部移动，走到头就停在边界。
MainWindow::EpisodeStep MainWindow::playAdjacentEpisode(bool forward)
{
    const QString page = currentEpisodePage();
    if (page.isEmpty())
        return EpisodeStep::NotInGroup;
    const QList<UrlResolver::Episode> episodes =
        m_playlistPanel->episodeGroupContaining(page);
    if (episodes.size() < 2)
        return EpisodeStep::NotInGroup;

    const int position = episodeIndexFor(episodes, page);
    if (position < 0)
        return EpisodeStep::NotInGroup;
    const int target = forward ? position + 1 : position - 1;
    if (target < 0 || target >= episodes.size())
        return EpisodeStep::AtBoundary;

    const UrlResolver::Episode& episode = episodes.at(target);
    logPlaylistDebug(QStringLiteral("playAdjacentEpisode %1 from=%2 to=%3")
                         .arg(forward ? QStringLiteral("next") : QStringLiteral("prev"),
                              page, episode.url));
    if (!episode.title.isEmpty())
        showToast(QStringLiteral("继续播放：%1").arg(episode.title));
    playSiteEpisode(episode);
    return EpisodeStep::Moved;
}

void MainWindow::playDirectEpisode(const QString& pageUrl, const QString& title)
{
    if (pageUrl.isEmpty() || !m_urlResolver)
        return;

    m_replayMedia.clear();
    m_directEpisodeUrl = pageUrl;
    m_directEpisodeTitle = title;
    m_directEpisodePlay = true;
    m_pendingPlayIndex = -1;
    m_pendingSiteRequestUrl.clear();
    m_pendingMediaTitle = title;
    logPlaylistDebug(QStringLiteral("playDirectEpisode url=%1").arg(pageUrl));
    // 解析期间就先点亮对应的剧集行，用户能立刻看出点的是哪一集。
    m_playlistPanel->setPlayingIndex(-1);
    m_playlistPanel->setPlayingEpisode(pageUrl);

    if (m_engine.hasMedia()) {
        saveProgress();
        m_engine.stop();
    }

    QString displayTitle = title.trimmed();
    if (displayTitle.isEmpty())
        displayTitle = m_urlTitles.value(UrlResolver::sitePageUrl(pageUrl));
    if (displayTitle.isEmpty())
        displayTitle = QStringLiteral("%1 视频").arg(UrlResolver::siteName(pageUrl));

    m_emptyState->hide();
    m_video->clearFrame();
    m_subtitleOverlay->setTime(0.0);
    m_titleBar->setTitle(displayTitle);
    setWindowTitle(QStringLiteral("%1 — MatrixPlayer").arg(displayTitle));
    if (m_controlBar)
        m_controlBar->setQuality(qualityLabel(m_videoQuality), true);
    showControls();
    showToast(QStringLiteral("正在解析 %1…").arg(displayTitle));

    m_urlResolver->setMaxHeight(m_videoQuality);
    m_urlResolver->fetchPage(pageUrl);
}

void MainWindow::playDirectResolved(const QString& path)
{
    if (path.isEmpty())
        return;
    if (m_imageMode)
        leaveImageMode(false);
    logPlaylistDebug(QStringLiteral("playDirectResolved path=%1").arg(path));

    // 不进播放列表，所以不设置列表 currentIndex；播完也不跳到列表下一集。
    m_directPlayback = true;
    m_pendingPlayIndex = -1;
    m_pendingResume = false;
    m_pendingResumeMs = 0;
    m_switchingQuality = false;

    QString displayTitle = m_pendingMediaTitle.trimmed();
    if (displayTitle.isEmpty())
        displayTitle = m_directEpisodeTitle.trimmed();
    if (displayTitle.isEmpty())
        displayTitle = m_urlTitles.value(UrlResolver::sitePageUrl(m_directEpisodeUrl));
    if (displayTitle.isEmpty())
        displayTitle = QStringLiteral("视频");
    m_pendingMediaTitle = displayTitle;

    const bool network = PlaylistManager::isNetworkUrl(path);
    m_emptyState->hide();
    m_video->clearFrame();
    m_subtitleOverlay->setTime(0.0);
    m_titleBar->setTitle(displayTitle);
    setWindowTitle(QStringLiteral("%1 — MatrixPlayer").arg(displayTitle));
    if (m_controlBar)
        m_controlBar->setQuality(qualityLabel(m_videoQuality), !m_directEpisodeUrl.isEmpty());

    // 边下边播的容器没有总时长，用解析阶段拿到的时长补上。
    if (m_pendingDurationMs > 0) {
        m_engine.setDurationHint(m_pendingDurationMs);
        m_pendingDurationMs = 0;
    }

    Demuxer::setHttpProxy(network && m_urlResolver ? m_urlResolver->mediaProxy()
                                                   : QString());

    // 网络 HLS 的 avformat_open_input() 是同步阻塞：腾讯的清单和分片在慢速 CDN 上
    // 要几十秒才凑够探测数据，期间界面完全没反应，看起来就是“点了不播”。
    // 打开前先把标题切成“正在加载”，并强制刷一次界面，让用户知道在读流。
    const bool slowNetwork = network && isHlsPlaylistPath(path);
    if (slowNetwork) {
        m_titleBar->setTitle(QStringLiteral("正在打开 %1…").arg(displayTitle));
        m_controlBar->setPlaying(false);
        showToast(QStringLiteral("正在读取视频流，网络较慢时可能要等一会儿"));
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    }

    if (!m_engine.open(path, 0)) {
        m_directPlayback = false;
        m_directEpisodeUrl.clear();
        m_emptyState->show();
        m_emptyState->raise();
        m_titleBar->setTitle(displayTitle);
        return;
    }
    m_titleBar->setTitle(displayTitle);
    m_playlistPanel->setPlayingIndex(-1);
    m_playlistPanel->setPlayingEpisode(m_directEpisodeUrl);
    updatePlaylistUi();
    showControls();
    restartHideTimer();
}

void MainWindow::openUrlDialog(bool addOnly)
{
    m_hideTimer->stop();

    QDialog dialog(this);
    dialog.setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dialog.setAttribute(Qt::WA_TranslucentBackground, false);
    dialog.setAttribute(Qt::WA_OpaquePaintEvent, true);
    dialog.setFixedSize(520, 276);
    dialog.setStyleSheet(QStringLiteral(
        "QDialog { background: %3; border: 1px solid #2C3242; }"
        "QLabel { color: #C9D0E0; }"
        "QLineEdit { background: %4; border: 1px solid #2C3242; border-radius: 8px;"
        " padding: 10px 12px; color: #F2F4FA; font-size: 13px;"
        " selection-background-color: %1; }"
        "QLineEdit:focus { border-color: %1; }"
        "QPushButton { background: %1; border: none; border-radius: 8px;"
        " color: white; padding: 8px 22px; font-weight: 600; }"
        "QPushButton:hover { background: %2; }"
        "QPushButton#secondary { background: %5; color: #C9D0E0; }"
        "QPushButton#secondary:hover { background: %6; }")
        .arg(Theme::accentHex(), Theme::hoverHex(), Theme::surface().name(),
             Theme::field().name(), Theme::elevated().name(),
             Theme::elevated().lighter(112).name()));

    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(26, 22, 26, 20);
    layout->setSpacing(12);

    auto* title = new QLabel(addOnly ? QStringLiteral("添加视频地址")
                                     : QStringLiteral("打开网络视频链接"),
                             &dialog);
    QFont titleFont(QStringLiteral("Microsoft YaHei UI"));
    titleFont.setPixelSize(18);
    titleFont.setWeight(QFont::DemiBold);
    title->setFont(titleFont);
    title->setStyleSheet(QStringLiteral("color: #F2F4FA;"));
    layout->addWidget(title);

    auto* hint = new QLabel(
        addOnly
            ? QStringLiteral("支持公开直链（mp4 / flv / ts 等）、公开 HLS，以及 YouTube、B 站、\n"
                             "爱奇艺、腾讯视频、优酷的视频页；分集内容会先弹出分集列表。\n"
                             "也可以直接粘贴磁力链接（magnet:?xt=…）或 .torrent 种子。")
            : QStringLiteral("支持公开直链（mp4 / flv / ts 等）、公开 HLS，以及 YouTube、B 站、\n"
                             "爱奇艺、腾讯视频、优酷的视频页；磁力链接与种子可直接播放。\n"
                             "需登录、会员或加密的内容请在原平台观看。"),
        &dialog);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: #7E869B; font-size: 12px;"));
    layout->addWidget(hint);

    auto* edit = new QLineEdit(&dialog);
    edit->setPlaceholderText(QStringLiteral(
        "https://example.com/video.mp4、.m3u8、视频网站播放页或 magnet:?xt=…"));
    QString prefill = QApplication::clipboard()->text().trimmed();
    if (UrlResolver::classify(prefill) == UrlResolver::Kind::Invalid &&
        !TorrentEngine::looksLikeTorrent(prefill))
        prefill.clear();
    edit->setText(prefill);
    edit->selectAll();
    layout->addWidget(edit);

    auto* row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(10);
    row->addStretch(1);
    auto* cancel = new QPushButton(QStringLiteral("取消"), &dialog);
    cancel->setObjectName(QStringLiteral("secondary"));
    cancel->setCursor(Qt::PointingHandCursor);
    auto* play = new QPushButton(addOnly ? QStringLiteral("添加") : QStringLiteral("播放"),
                                 &dialog);
    play->setCursor(Qt::PointingHandCursor);
    play->setDefault(true);
    row->addWidget(cancel);
    row->addWidget(play);
    layout->addLayout(row);

    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(play, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(edit, &QLineEdit::returnPressed, &dialog, &QDialog::accept);

    dialog.move(geometry().center() -
                QPoint(dialog.width() / 2, dialog.height() / 2));
    if (dialog.exec() == QDialog::Accepted) {
        const QString text = edit->text().trimmed();
        if (!text.isEmpty()) {
            if (addOnly)
                addUrl(text);
            else
                handleUrl(text);
        }
    }
    restartHideTimer();
}

void MainWindow::openMagnetDialog()
{
    m_hideTimer->stop();

    QDialog dialog(this);
    dialog.setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dialog.setAttribute(Qt::WA_TranslucentBackground, false);
    dialog.setAttribute(Qt::WA_OpaquePaintEvent, true);
    dialog.setFixedSize(560, 236);
    dialog.setStyleSheet(QStringLiteral(
        "QDialog { background: %3; border: 1px solid #2C3242; }"
        "QLabel { color: #C9D0E0; }"
        "QLineEdit { background: %4; border: 1px solid #2C3242; border-radius: 8px;"
        " padding: 10px 12px; color: #F2F4FA; font-size: 13px;"
        " selection-background-color: %1; }"
        "QLineEdit:focus { border-color: %1; }"
        "QPushButton { background: %1; border: none; border-radius: 8px;"
        " color: white; padding: 8px 22px; font-weight: 600; }"
        "QPushButton:hover { background: %2; }"
        "QPushButton#secondary { background: %5; color: #C9D0E0; }"
        "QPushButton#secondary:hover { background: %6; }")
        .arg(Theme::accentHex(), Theme::hoverHex(), Theme::surface().name(),
             Theme::field().name(), Theme::elevated().name(),
             Theme::elevated().lighter(112).name()));

    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(26, 22, 26, 20);
    layout->setSpacing(12);

    auto* title = new QLabel(QStringLiteral("添加磁力链接播放"), &dialog);
    QFont titleFont(QStringLiteral("Microsoft YaHei UI"));
    titleFont.setPixelSize(18);
    titleFont.setWeight(QFont::DemiBold);
    title->setFont(titleFont);
    title->setStyleSheet(QStringLiteral("color: #F2F4FA;"));
    layout->addWidget(title);

    auto* hint = new QLabel(
        QStringLiteral("支持 magnet:?xt=urn:btih:… 磁力链接，也支持 .torrent 文件路径。\n"
                       "会加入播放列表并可展开查看文件，缓冲约 4MB 后自动边下边播。"),
        &dialog);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: #7E869B; font-size: 12px;"));
    layout->addWidget(hint);

    auto* edit = new QLineEdit(&dialog);
    edit->setPlaceholderText(QStringLiteral(
        "magnet:?xt=urn:btih:XXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXX"));
    QString prefill = QApplication::clipboard()->text().trimmed();
    if (!TorrentEngine::looksLikeTorrent(prefill))
        prefill.clear();
    edit->setText(prefill);
    edit->selectAll();
    layout->addWidget(edit);

    auto* row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(10);
    row->addStretch(1);
    auto* cancel = new QPushButton(QStringLiteral("取消"), &dialog);
    cancel->setObjectName(QStringLiteral("secondary"));
    cancel->setCursor(Qt::PointingHandCursor);
    auto* play = new QPushButton(QStringLiteral("播放"), &dialog);
    play->setCursor(Qt::PointingHandCursor);
    play->setDefault(true);
    row->addWidget(cancel);
    row->addWidget(play);
    layout->addLayout(row);

    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(play, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(edit, &QLineEdit::returnPressed, &dialog, &QDialog::accept);

    dialog.move(geometry().center() -
                QPoint(dialog.width() / 2, dialog.height() / 2));
    if (dialog.exec() == QDialog::Accepted) {
        const QString text = edit->text().trimmed();
        if (text.isEmpty()) {
            showToast(QStringLiteral("请先填写磁力链接"));
        } else if (!TorrentEngine::looksLikeTorrent(text)) {
            showToast(QStringLiteral("不是有效的磁力链接（应以 magnet:?xt= 开头）"));
        } else {
            playTorrent(text);
        }
    }
    restartHideTimer();
}

void MainWindow::showUrlPreview(const QString& title, const QString& notice, const QImage& cover,
                                const QString& pageUrl)
{
    m_hideTimer->stop();

    QDialog dialog(this);
    dialog.setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dialog.setAttribute(Qt::WA_TranslucentBackground, false);
    dialog.setAttribute(Qt::WA_OpaquePaintEvent, true);
    dialog.setFixedSize(548, 500);
    dialog.setStyleSheet(QStringLiteral(
        "QDialog { background: %3; border: 1px solid #2C3242; }"
        "QLabel { color: #C9D0E0; }"
        "QPushButton { background: %1; border: none; border-radius: 8px;"
        " color: white; padding: 8px 22px; font-weight: 600; }"
        "QPushButton:hover { background: %2; }"
        "QPushButton#secondary { background: %4; color: #C9D0E0; }"
        "QPushButton#secondary:hover { background: %5; }")
        .arg(Theme::accentHex(), Theme::hoverHex(), Theme::surface().name(),
             Theme::elevated().name(), Theme::elevated().lighter(112).name()));

    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(24, 20, 24, 20);
    layout->setSpacing(12);

    auto* header = new QLabel(QStringLiteral("网络视频链接"), &dialog);
    header->setStyleSheet(QStringLiteral("color: #7E869B; font-size: 12px;"));
    layout->addWidget(header);

    auto* coverLabel = new QLabel(&dialog);
    coverLabel->setFixedSize(500, 258);
    coverLabel->setAlignment(Qt::AlignCenter);
    coverLabel->setStyleSheet(QStringLiteral(
        "background: %1; border: 1px solid %2; border-radius: 10px;"
        " color: #5A6274; font-size: 12px;")
        .arg(Theme::field().name(), Theme::elevated().name()));
    if (cover.isNull()) {
        coverLabel->setText(QStringLiteral("暂无封面"));
    } else {
        coverLabel->setPixmap(QPixmap::fromImage(cover).scaled(
            coverLabel->size() - QSize(8, 8), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
    layout->addWidget(coverLabel);

    auto* titleLabel =
        new QLabel(title.isEmpty() ? QStringLiteral("未获取到标题") : title, &dialog);
    titleLabel->setWordWrap(true);
    titleLabel->setStyleSheet(QStringLiteral("color: #F2F4FA; font-size: 16px; font-weight: 600;"));
    layout->addWidget(titleLabel);

    auto* noticeLabel = new QLabel(notice, &dialog);
    noticeLabel->setWordWrap(true);
    noticeLabel->setStyleSheet(
        notice.startsWith(QStringLiteral("该内容需在原平台观看"))
            ? QStringLiteral("color: #E8A0A0; font-size: 12px;")
            : QStringLiteral("color: #9AA3B8; font-size: 12px;"));
    layout->addWidget(noticeLabel, 1);

    auto* row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(10);
    row->addStretch(1);
    // YouTube 的登录验证、腾讯视频的完整版（未登录只给约 3 分钟试看）都需要登录态：
    // 这里提供浏览器 Cookies / cookies.txt 入口，导入后立刻重新解析，不用重新粘贴。
    const bool youTubeSite = UrlResolver::isYouTubeUrl(pageUrl);
    if (youTubeSite || UrlResolver::isTencentUrl(pageUrl)) {
        auto* cookies = new QPushButton(QStringLiteral("使用 Cookies 重试"), &dialog);
        cookies->setObjectName(QStringLiteral("secondary"));
        cookies->setCursor(Qt::PointingHandCursor);
        auto* menu = new QMenu(cookies);
        Theme::prepareMenu(*menu);
        if (youTubeSite) {
            const QStringList browsers = UrlResolver::detectedCookieBrowsers();
            for (const QString& browser : browsers) {
                const QString label = UrlResolver::cookieBrowserLabel(browser);
                QAction* action = menu->addAction(
                    QStringLiteral("读取 %1 登录 Cookies 并重试").arg(label));
                connect(action, &QAction::triggered, &dialog,
                        [this, &dialog, pageUrl, browser, label] {
                            m_urlResolver->useBrowserCookies(browser);
                            showToast(QStringLiteral("正在使用 %1 Cookies 重试…").arg(label));
                            dialog.accept();
                            m_urlResolver->fetchPage(pageUrl);
                        });
            }
            if (browsers.isEmpty()) {
                QAction* none = menu->addAction(QStringLiteral("未检测到已安装的浏览器"));
                none->setEnabled(false);
            }
            menu->addSeparator();
        }
        QAction* import = menu->addAction(
            youTubeSite ? QStringLiteral("导入 cookies.txt 文件…")
                        : QStringLiteral("导入腾讯视频 cookies.txt 文件…"));
        connect(import, &QAction::triggered, &dialog, [this, &dialog, pageUrl] {
            const QString path = QFileDialog::getOpenFileName(
                &dialog, QStringLiteral("选择 cookies.txt"), QDir::homePath(),
                QStringLiteral("Cookies 文件 (*.txt);;所有文件 (*)"));
            if (path.isEmpty())
                return;
            QString error;
            if (!m_urlResolver->importCookiesFile(path, &error)) {
                showToast(error);
                return;
            }
            showToast(QStringLiteral("Cookies 已导入，正在重试…"));
            dialog.accept();
            m_urlResolver->fetchPage(pageUrl);
        });
        cookies->setMenu(menu);
        row->addWidget(cookies);
    }
    auto* openBrowser = new QPushButton(QStringLiteral("在浏览器打开"), &dialog);
    openBrowser->setCursor(Qt::PointingHandCursor);
    auto* close = new QPushButton(QStringLiteral("关闭"), &dialog);
    close->setObjectName(QStringLiteral("secondary"));
    close->setCursor(Qt::PointingHandCursor);
    row->addWidget(openBrowser);
    row->addWidget(close);
    layout->addLayout(row);

    connect(openBrowser, &QPushButton::clicked, &dialog, [&dialog, pageUrl] {
        if (!pageUrl.isEmpty())
            QDesktopServices::openUrl(QUrl(pageUrl));
        dialog.accept();
    });
    connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);

    dialog.move(geometry().center() -
                QPoint(dialog.width() / 2, dialog.height() / 2));
    dialog.exec();
    restartHideTimer();
}

void MainWindow::showShortcutHelp()
{
    m_hideTimer->stop();

    QDialog dialog(this);
    dialog.setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dialog.setAttribute(Qt::WA_TranslucentBackground, false);
    dialog.setAttribute(Qt::WA_OpaquePaintEvent, true);
    dialog.setFixedSize(560, 576);
    dialog.setStyleSheet(QStringLiteral(
        "QDialog { background: %3; border: 1px solid #2C3242; }"
        "QLabel { color: #C9D0E0; }"
        "QPushButton { background: %1; border: none; border-radius: 8px;"
        " color: white; padding: 8px 22px; font-weight: 600; }"
        "QPushButton:hover { background: %2; }")
        .arg(Theme::accentHex(), Theme::hoverHex(), Theme::surface().name()));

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
        "td.key { color: %1; font-weight: 600; }</style>"
        "<table>"
        "<tr><td class='key'>空格</td><td>播放 / 暂停</td></tr>"
        "<tr><td class='key'>← / →</td><td>快退 / 快进 5 秒</td></tr>"
        "<tr><td class='key'>Shift + ← / →</td><td>快退 / 快进 30 秒</td></tr>"
        "<tr><td class='key'>↑ / ↓</td><td>音量 +5 / -5</td></tr>"
        "<tr><td class='key'>M</td><td>静音开关</td></tr>"
        "<tr><td class='key'>F / 双击视频</td><td>进入 / 退出全屏</td></tr>"
        "<tr><td class='key'>Esc</td><td>退出全屏 / 无边框模式</td></tr>"
        "<tr><td class='key'>Ctrl + O</td><td>打开文件</td></tr>"
        "<tr><td class='key'>Ctrl + U</td><td>打开网络链接</td></tr>"
        "<tr><td class='key'>Ctrl + V</td><td>粘贴链接并播放</td></tr>"
        "<tr><td class='key'>滚轮</td><td>调节音量</td></tr>"
        "<tr><td class='key'>Ctrl + 滚轮</td><td>调节进度</td></tr>"
        "<tr><td class='key'>S</td><td>截取当前帧</td></tr>"
        "<tr><td class='key'>N / PageDown</td><td>下一曲</td></tr>"
        "<tr><td class='key'>P / PageUp</td><td>上一曲</td></tr>"
        "<tr><td class='key'>[ / ]</td><td>减速 / 加速</td></tr>"
        "<tr><td class='key'>Ctrl + 0</td><td>恢复 1.0x</td></tr>"
        "<tr><td class='key'>Ctrl + L</td><td>显示 / 隐藏播放列表</td></tr>"
        "<tr><td class='key'>Ctrl + Shift + M</td><td>无边框模式（Ctrl + Shift + I 同效）</td></tr>"
        "<tr><td class='key'>← / →</td><td>图片模式：上一张 / 下一张（Shift + 滚轮同效）</td></tr>"
        "<tr><td class='key'>空格</td><td>图片模式：幻灯片播放 / 暂停</td></tr>"
        "<tr><td class='key'>滚轮 / + / -</td><td>图片模式：以光标为锚放大缩小</td></tr>"
        "<tr><td class='key'>0 / 1 · 双击</td><td>图片模式：适应窗口 / 1:1</td></tr>"
        "<tr><td class='key'>R</td><td>图片模式：顺时针旋转 90°</td></tr>"
        "<tr><td class='key'>Ctrl + Shift + W</td><td>动态壁纸模式</td></tr>"
        "<tr><td class='key'>Ctrl + Alt + W</td><td>全局退出 / 进入壁纸</td></tr>"
        "<tr><td class='key'>Delete</td><td>停止播放</td></tr>"
        "</table>")
        .arg(Theme::accentHex()));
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
    if (m_imageMode)
        leaveImageMode(false);

    m_replayMedia.clear();
    const QString path = m_playlistModel.fileAt(index);
    // 列表里的磁力/种子条目：重新读取元数据并按默认文件播放。
    if (TorrentEngine::looksLikeTorrent(path)) {
        playTorrent(path);
        return;
    }
    // 列表里的压缩包条目：重新展开包内音视频列表。
    if (ArchiveEngine::looksLikeArchive(path)) {
        playArchive(path);
        return;
    }
    // 换片了：还在跑的种子下载与压缩包解压没必要继续。
    if (m_torrent)
        m_torrent->stop();
    if (m_archive)
        m_archive->stop();
    logPlaylistDebug(QStringLiteral("playIndex index=%1 path=%2").arg(index).arg(path));
    m_directPlayback = false;
    // 从列表播放时，之前的「直接播放剧集」状态失效。
    m_directEpisodeUrl.clear();
    m_directEpisodeTitle.clear();
    m_playlistPanel->setPlayingEpisode(QString());
    if (m_siteIntent == SiteIntent::Play && !m_pendingSiteRequestUrl.isEmpty() &&
        m_pendingSiteRequestUrl != path) {
        m_pendingSiteRequestUrl.clear();
    }

    // 只有“切换清晰度”触发的重新打开才沿用旧的播放位置。
    const bool qualitySwitch = m_switchingQuality;
    m_switchingQuality = false;
    if (!qualitySwitch)
        m_qualitySeekMs = -1;

    const bool directEpisode = m_directSitePlayUrl == path;
    m_directSitePlayUrl.clear();
    if (!directEpisode && UrlResolver::isSupportedSiteUrl(path) &&
        !m_playlistPanel->hasEpisodeGroup(path)) {
        requestSiteEpisodes(path, SiteIntent::Play);
        return;
    }
    if (UrlResolver::isSupportedSiteUrl(path)) {
        // 播放列表里保存站点原链接，播放前才解析成可播放的地址。
        if (m_engine.hasMedia()) {
            saveProgress();
            m_engine.stop();
        }
        const QString knownTitle = m_urlTitles.value(path);
        const QString siteTitle = knownTitle.isEmpty()
                                      ? QStringLiteral("%1 视频").arg(UrlResolver::siteName(path))
                                      : knownTitle;
        m_playlistModel.setCurrentIndex(index);
        m_pendingResume = false;
        m_pendingPlayIndex = index;
        m_emptyState->hide();
        m_video->clearFrame();
        m_subtitleOverlay->setTime(0.0);
        m_titleBar->setTitle(siteTitle);
        setWindowTitle(QStringLiteral("%1 — MatrixPlayer").arg(siteTitle));
        m_controlBar->setQuality(qualityLabel(m_videoQuality), true);
        showControls();
        showToast(QStringLiteral("正在解析 %1…").arg(siteTitle));
        if (m_urlResolver) {
            m_urlResolver->setMaxHeight(m_videoQuality);
            m_urlResolver->fetchPage(path);
        }
        return;
    }

    m_pendingPlayIndex = -1;
    playResolved(index, path);
}

void MainWindow::playResolved(int index, const QString& path)
{
    if (index < 0 || index >= m_playlistModel.count())
        return;

    if (m_engine.hasMedia())
        saveProgress();

    // 本地流地址（127.0.0.1）是边下边播的服务端，不算“切走”；
    // 播放本地文件或普通网络地址时，把后台还在下载的流停掉。
    const bool localPipe = path.contains(QStringLiteral("127.0.0.1:")) ||
                           path.contains(QStringLiteral("localhost:"));
    if (!localPipe) {
        m_streamingPlayback = false;
        m_streamCachePath.clear();
        m_streamCachePageUrl.clear();
        m_pendingStreamSeekMs = -1;
        m_pendingDurationMs = 0;
        if (m_urlResolver)
            m_urlResolver->stopStream();
    }

    const bool network = PlaylistManager::isNetworkUrl(path);
    m_playlistModel.setCurrentIndex(index);
    m_pendingResumeMs = network ? 0 : loadResumePosition(path);
    m_pendingResume = !network && m_pendingResumeMs > 0;

    QFileInfo localInfo(path);
    // 站点解析出的本地清单/缓存文件名没有意义（如 iqiyi_xxx.m3u8），优先用解析到的标题。
    QString title = m_pendingMediaTitle.trimmed();
    if (title.isEmpty()) {
        title = network ? (QFileInfo(QUrl(path).path()).fileName().isEmpty()
                               ? QUrl(path).host()
                               : QFileInfo(QUrl(path).path()).fileName())
                        : localInfo.fileName();
    }

    m_emptyState->hide();
    m_video->clearFrame();
    m_subtitleOverlay->setTime(0.0);
    m_titleBar->setTitle(title);
    setWindowTitle(QStringLiteral("%1 — MatrixPlayer").arg(title));
    if (m_controlBar)
        m_controlBar->setQuality(qualityLabel(m_videoQuality), currentSiteSupportsQuality());

    // 边下边播的容器没有总时长，用解析阶段拿到的时长补上，进度条才有长度。
    if (m_pendingDurationMs > 0) {
        m_engine.setDurationHint(m_pendingDurationMs);
        m_pendingDurationMs = 0;
    }

    // 境外站点的地址和解析时的出口 IP 绑定，播放要沿用同一个代理；
    // 本地文件与本地流地址不需要，直接清掉。
    Demuxer::setHttpProxy(network && m_urlResolver ? m_urlResolver->mediaProxy()
                                                   : QString());

    if (!m_engine.open(path, 0)) {
        m_pendingMediaTitle.clear();
        m_emptyState->show();
        m_emptyState->raise();
        return;
    }
    m_playlistPanel->setPlayingIndex(index);
    updatePlaylistUi();
    showControls();
    restartHideTimer();
}

void MainWindow::playDirect(const QString& path, const QString& title)
{
    if (m_imageMode)
        leaveImageMode(false);
    m_replayMedia.clear();
    // HLS 清单等「不进播放列表」的媒体：直接开播，不设置列表 currentIndex，
    // 播完也不要自动跳到列表里的下一集。
    // 切到别的直链时先把还在跑的种子停掉（种子自己的流地址除外）。
    if (m_torrent && m_torrent->isActive() && path != m_torrentStreamUrl)
        m_torrent->stop();
    // 压缩包解压任务不跟随直链播放：解压完成后的本地文件已经不存在这个任务了。
    if (m_archive && m_archive->isActive())
        m_archive->stop();

    if (m_engine.hasMedia())
        saveProgress();

    m_streamingPlayback = false;
    m_streamCachePath.clear();
    m_streamCachePageUrl.clear();
    m_pendingStreamSeekMs = -1;
    m_pendingDurationMs = 0;
    m_pendingResume = false;
    m_pendingResumeMs = 0;
    m_pendingPlayIndex = -1;
    m_qualitySeekMs = -1;
    m_directPlayback = true;
    m_directEpisodeUrl.clear();
    m_directEpisodeTitle.clear();
    m_playlistPanel->setPlayingEpisode(QString());
    if (m_urlResolver)
        m_urlResolver->stopStream();

    const bool network = PlaylistManager::isNetworkUrl(path);
    QString displayTitle = title.trimmed();
    if (displayTitle.isEmpty()) {
        displayTitle = network
                           ? (QFileInfo(QUrl(path).path()).fileName().isEmpty()
                                  ? QUrl(path).host()
                                  : QFileInfo(QUrl(path).path()).fileName())
                           : QFileInfo(path).fileName();
    }
    if (displayTitle.isEmpty())
        displayTitle = QStringLiteral("视频");

    m_pendingMediaTitle = displayTitle;
    m_emptyState->hide();
    m_video->clearFrame();
    m_subtitleOverlay->setTime(0.0);
    m_titleBar->setTitle(displayTitle);
    setWindowTitle(QStringLiteral("%1 — MatrixPlayer").arg(displayTitle));
    if (m_controlBar)
        m_controlBar->setQuality(qualityLabel(m_videoQuality), false);

    Demuxer::setHttpProxy(network && m_urlResolver ? m_urlResolver->mediaProxy()
                                                   : QString());

    if (!m_engine.open(path, 0)) {
        m_directPlayback = false;
        m_pendingMediaTitle.clear();
        m_emptyState->show();
        m_emptyState->raise();
        return;
    }
    m_playlistPanel->setPlayingIndex(-1);
    showControls();
    restartHideTimer();
}

void MainWindow::playNext()
{
    // 分集组内优先按剧集顺序走下一集。
    const EpisodeStep step = playAdjacentEpisode(true);
    if (step == EpisodeStep::Moved)
        return;
    if (step == EpisodeStep::AtBoundary) {
        showToast(QStringLiteral("已经是最后一集"));
        return;
    }
    if (m_playlistModel.count() == 0) {
        showToast(QStringLiteral("播放列表为空"));
        return;
    }
    playIndex(m_playlistModel.nextIndex(false));
}

void MainWindow::playPrevious()
{
    const EpisodeStep step = playAdjacentEpisode(false);
    if (step == EpisodeStep::Moved)
        return;
    if (step == EpisodeStep::AtBoundary) {
        showToast(QStringLiteral("已经是第一集"));
        return;
    }
    if (m_playlistModel.count() == 0) {
        showToast(QStringLiteral("播放列表为空"));
        return;
    }
    playIndex(m_playlistModel.previousIndex());
}

void MainWindow::stopPlayback()
{
    if (m_imageMode) {
        leaveImageMode(true);
        return;
    }
    stopPlaybackInternal(false);
}

void MainWindow::stopPlaybackInternal(bool keepReplayMedia)
{
    if (!m_engine.hasMedia() && !(m_torrent && m_torrent->isActive()) &&
        !(m_archive && m_archive->isActive())) {
        if (!keepReplayMedia)
            m_replayMedia.clear();
        return;
    }
    if (keepReplayMedia) {
        // 记录当前视频，播放按钮可直接重播，而不是弹出打开文件对话框。
        ReplayMedia replay;
        replay.playlistIndex = m_directPlayback ? -1 : m_playlistModel.currentIndex();
        replay.path = m_engine.mediaPath();
        replay.title = m_currentMediaTitle;
        replay.episodeUrl = m_directEpisodeUrl;
        replay.episodeTitle = m_directEpisodeTitle;
        m_replayMedia = replay;
    } else {
        m_replayMedia.clear();
    }
    saveProgress();
    if (m_torrent)
        m_torrent->stop();
    if (m_archive)
        m_archive->stop();
    m_pendingResume = false;
    // 主动停止时也要结束后台下载，避免继续占用带宽。
    if (m_urlResolver)
        m_urlResolver->stopStream();
    m_streamingPlayback = false;
    m_streamCachePath.clear();
    m_streamCachePageUrl.clear();
    m_pendingStreamSeekMs = -1;
    m_engine.stop();
    m_video->clearFrame();
    if (m_adOverlay)
        m_adOverlay->hideAd();
    m_subtitleOverlay->setTime(0.0);
    m_titleBar->setTitle(QStringLiteral("MatrixPlayer"));
    setWindowTitle(QStringLiteral("MatrixPlayer"));
    m_controlBar->setTime(0, 0);
    m_controlBar->setPlaying(false);
    m_controlBar->setHasAudio(false);
    m_controlBar->setQuality(qualityLabel(m_videoQuality), false);
    m_qualitySeekMs = -1;
    m_switchingQuality = false;
    m_directEpisodeUrl.clear();
    m_directEpisodeTitle.clear();
    m_playlistModel.setCurrentIndex(-1);
    updatePlaylistUi();
    m_emptyState->show();
    m_emptyState->raise();
    showControls();
}

void MainWindow::downloadCurrentMedia()
{
    if (!m_urlResolver)
        return;
    if (m_batchDownloadActive || m_localCopyActive || m_urlResolver->isSaving()) {
        showToast(QStringLiteral("已有下载任务在进行，请等它结束"));
        return;
    }

    const int index = m_playlistModel.currentIndex();
    const QString source = index >= 0 ? m_playlistModel.fileAt(index) : QString();
    if (source.isEmpty()) {
        showToast(QStringLiteral("没有正在播放的视频"));
        return;
    }

    // 文件名优先用站点原标题，本地文件沿用原名；去掉 Windows 不允许的字符。
    QString baseName = m_currentMediaTitle;
    if (baseName.isEmpty())
        baseName = QFileInfo(source).completeBaseName();
    static const QRegularExpression invalidChars(QStringLiteral("[\\\\/:*?\"<>|]"));
    baseName.remove(invalidChars);
    baseName = baseName.trimmed();
    if (baseName.isEmpty())
        baseName = QStringLiteral("video");
    if (baseName.size() > 80)
        baseName.truncate(80);

    const bool remote = UrlResolver::isSupportedSiteUrl(source) ||
                        PlaylistManager::isNetworkUrl(source);
    // 站点视频合并成 mp4 兼容性最好；直链 / HLS 和本地文件沿用原扩展名。
    QString suffix = QStringLiteral(".mp4");
    if (!remote) {
        const QString localSuffix = QFileInfo(source).suffix();
        if (!localSuffix.isEmpty())
            suffix = QLatin1Char('.') + localSuffix;
    }

    QString dir = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (dir.isEmpty())
        dir = QDir::homePath();

    const QString target = QFileDialog::getSaveFileName(
        this, QStringLiteral("保存视频"), dir + QLatin1Char('/') + baseName + suffix,
        QStringLiteral("视频文件 (*.mp4 *.mkv);;所有文件 (*.*)"));
    if (target.isEmpty())
        return;

    if (!remote) {
        if (QFileInfo(target).absoluteFilePath() == QFileInfo(source).absoluteFilePath()) {
            showToast(QStringLiteral("源文件和目标文件是同一个"));
            return;
        }
        startLocalFileCopy(source, target);
        return;
    }

    m_toast->showMessage(QStringLiteral("开始下载：%1").arg(QFileInfo(target).fileName()), 4000);
    m_urlResolver->saveMedia(source, target, m_videoQuality);
}

// 本地文件另存为副本。复制在后台线程完成，主窗口保持可交互。
void MainWindow::startLocalFileCopy(const QString& source, const QString& target)
{
    if (!m_localCopyPool) {
        m_localCopyPool = new QThreadPool(this);
        m_localCopyPool->setMaxThreadCount(1);
    }
    m_localCopyActive = true;
    m_localCopyCancel = std::make_shared<std::atomic_bool>(false);

    auto* task = new FileCopyTask(this, source, target, m_localCopyCancel);
    task->setProgressCallback([this](int percent) {
        if (!m_localCopyActive)
            return;
        if (percent >= 0)
            m_toast->showMessage(QStringLiteral("正在保存本地视频… %1%").arg(percent), 15000);
        else
            m_toast->showMessage(QStringLiteral("正在保存本地视频…"), 15000);
    });
    task->setFinishedCallback([this, target](bool ok, const QString& message) {
        m_localCopyActive = false;
        m_localCopyCancel.reset();
        if (!ok) {
            showToast(QStringLiteral("保存失败：%1").arg(message));
            return;
        }
        m_toast->showMessage(
            QStringLiteral("已保存到 %1")
                .arg(QDir::toNativeSeparators(QFileInfo(target).absoluteFilePath())),
            8000);
        m_toast->raise();
    });
    m_localCopyPool->start(task);
}

void MainWindow::downloadEpisodes(const QList<UrlResolver::Episode>& episodes)
{
    if (!m_urlResolver || episodes.isEmpty())
        return;
    if (m_batchDownloadActive || m_localCopyActive || m_urlResolver->isSaving()) {
        showToast(QStringLiteral("已有下载任务在进行，请等它结束"));
        return;
    }

    QString dir = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (dir.isEmpty())
        dir = QDir::homePath();
    const QString targetDir =
        QFileDialog::getExistingDirectory(this, QStringLiteral("选择批量下载目录"), dir);
    if (targetDir.isEmpty())
        return;

    m_batchDownloadEpisodes = episodes;
    m_batchDownloadDirectory = targetDir;
    m_batchDownloadIndex = 0;
    m_batchDownloadSuccesses = 0;
    m_batchDownloadFailures = 0;
    m_batchDownloadFirstError.clear();
    m_batchDownloadActive = true;
    startNextEpisodeDownload();
}

void MainWindow::startNextEpisodeDownload()
{
    if (!m_batchDownloadActive || !m_urlResolver)
        return;
    if (m_batchDownloadIndex >= m_batchDownloadEpisodes.size()) {
        m_batchDownloadActive = false;
        QString summary = QStringLiteral("批量下载完成：成功 %1 集，失败 %2 集")
                              .arg(m_batchDownloadSuccesses)
                              .arg(m_batchDownloadFailures);
        if (!m_batchDownloadFirstError.isEmpty())
            summary += QStringLiteral("；首个失败：%1").arg(m_batchDownloadFirstError);
        m_toast->showMessage(summary, 8000);
        m_toast->raise();
        m_batchDownloadEpisodes.clear();
        m_batchDownloadDirectory.clear();
        m_batchDownloadFirstError.clear();
        return;
    }

    const UrlResolver::Episode& episode =
        m_batchDownloadEpisodes.at(m_batchDownloadIndex);
    QString baseName = episode.title.trimmed();
    if (baseName.isEmpty())
        baseName = QStringLiteral("第 %1 集").arg(episode.number, 2, 10, QLatin1Char('0'));
    static const QRegularExpression invalidChars(QStringLiteral("[\\\\/:*?\"<>|]"));
    baseName.remove(invalidChars);
    baseName = baseName.trimmed();
    if (baseName.size() > 80)
        baseName.truncate(80);
    if (baseName.isEmpty())
        baseName = QStringLiteral("video");
    if (episode.number > 0)
        baseName = QStringLiteral("%1 - %2")
                       .arg(episode.number, 2, 10, QLatin1Char('0'))
                       .arg(baseName);

    QString target = QDir(m_batchDownloadDirectory).filePath(baseName + QStringLiteral(".mp4"));
    int duplicate = 2;
    while (QFileInfo::exists(target)) {
        target = QDir(m_batchDownloadDirectory)
                     .filePath(baseName + QStringLiteral(" (%1).mp4").arg(duplicate++));
    }

    m_toast->showMessage(
        QStringLiteral("正在批量下载 %1/%2：%3")
            .arg(m_batchDownloadIndex + 1)
            .arg(m_batchDownloadEpisodes.size())
            .arg(QFileInfo(target).fileName()),
        15000);
    m_toast->raise();
    m_urlResolver->saveMedia(episode.url, target, m_videoQuality);
}

void MainWindow::togglePlayPause()
{
    if (m_engine.hasMedia()) {
        m_engine.togglePlayPause();
        return;
    }
    // 没有打开的媒体时，先尝试继续播放当前视频（列表当前项 / 上次播放的媒体），
    // 只有完全没有内容时才弹出选择文件窗口。
    if (replayCurrentMedia())
        return;
    openFileDialog();
}

bool MainWindow::replayCurrentMedia()
{
    if (!m_replayMedia.isValid())
        return false;

    // 先复制一份：下面调用的播放函数会清空 m_replayMedia，避免引用到被清掉的内容。
    const int playlistIndex = m_replayMedia.playlistIndex;
    const QString path = m_replayMedia.path;
    const QString title = m_replayMedia.title;
    const QString episodeUrl = m_replayMedia.episodeUrl;
    const QString episodeTitle = m_replayMedia.episodeTitle;

    // 种子剧集：按文件索引重新开播（内部会重启种子会话）。
    QString torrentSource;
    int torrentIndex = -1;
    if (!episodeUrl.isEmpty() &&
        parseTorrentFileToken(episodeUrl, &torrentSource, &torrentIndex)) {
        playTorrentFile(episodeUrl, episodeTitle);
        return true;
    }

    // 压缩包内的文件：按条目索引重新解压 / 命中缓存后播放。
    QString archiveSource;
    int archiveIndex = -1;
    if (!episodeUrl.isEmpty() &&
        parseArchiveFileToken(episodeUrl, &archiveSource, &archiveIndex)) {
        playArchiveFile(episodeUrl, episodeTitle);
        return true;
    }

    // 站点剧集：重新解析页面后播放，避免使用可能已经过期的流地址。
    if (!episodeUrl.isEmpty() && UrlResolver::isSupportedSiteUrl(episodeUrl)) {
        playDirectEpisode(episodeUrl, episodeTitle);
        return true;
    }

    // 播放列表里的当前视频：按列表项重新打开，沿用上次保存的播放进度。
    if (playlistIndex >= 0 && playlistIndex < m_playlistModel.count()) {
        playIndex(playlistIndex);
        return true;
    }

    // 种子边下边播的本地流地址在停止后已失效，重新走种子播放。
    if (!m_torrentSource.isEmpty() && !path.isEmpty() && path == m_torrentStreamUrl) {
        playTorrent(m_torrentSource);
        return true;
    }

    // 不进播放列表的直接播放（HLS / 直链等）。
    if (!path.isEmpty() &&
        (PlaylistManager::isNetworkUrl(path) || QFileInfo::exists(path))) {
        playDirect(path, title);
        return true;
    }

    return false;
}

void MainWindow::seekRelative(qint64 deltaMs)
{
    if (!m_engine.hasMedia())
        return;
    const qint64 target = std::max<qint64>(0, m_engine.positionMs() + deltaMs);
    if (m_streamingPlayback) {
        m_pendingStreamSeekMs = target;
        if (m_streamCachePath.isEmpty()) {
            showToast(QStringLiteral("正在缓冲，完成后自动跳到 %1")
                          .arg(FFmpegUtils::formatTime(target)));
            m_controlBar->setTime(m_engine.positionMs(), m_engine.durationMs());
        } else {
            switchToStreamCache(target);
            m_pendingStreamSeekMs = -1;
        }
        showControls();
        return;
    }
    if (!m_engine.isSeekable())
        return;
    m_engine.seek(target);
    showControls();
}

void MainWindow::switchToStreamCache(qint64 positionMs)
{
    const QString path = m_streamCachePath;
    if (path.isEmpty() || !QFileInfo::exists(path))
        return;

    const bool wasPlaying = m_engine.state() == PlayerEngine::State::Playing;

    // 本地文件是可 seek 的，切过去之后拖动、续播都按普通视频处理。
    m_streamingPlayback = false;
    m_streamCachePath.clear();
    m_pendingDurationMs = 0;
    m_pendingResume = false;
    m_pendingResumeMs = 0;
    // 重开后标题从 MediaInfo 里读不到原始视频名，先交回给 handleMediaOpened。
    m_pendingMediaTitle = m_currentMediaTitle;

    const int index = m_playlistModel.currentIndex();
    if (!m_engine.open(path, positionMs)) {
        // 打开失败要保持边下边播状态，否则缓存路径丢了就再也没法拖到目标位置。
        m_streamingPlayback = true;
        m_streamCachePath = path;
        m_pendingStreamSeekMs = -1;
        showToast(QStringLiteral("切换到本地缓存失败，仍使用边下边播"));
        return;
    }
    m_streamCachePageUrl.clear();
    m_playlistPanel->setPlayingIndex(index);
    if (!wasPlaying)
        m_engine.pause();
    m_toast->showMessage(QStringLiteral("已切换到本地缓存，可以自由拖动"), 3000);
}

void MainWindow::handleMediaOpened(const MediaInfo& info)
{
    m_replayMedia.clear();
    m_emptyState->hide();
    // 只有视频才展示右下角广告；音频文件保持干净画面。
    if (m_adOverlay) {
        if (info.hasVideo) {
            m_adOverlay->showAd();
            positionOverlays();
        } else {
            m_adOverlay->hideAd();
        }
    }
    // 站点解析出的流地址不具备可读文件名，使用解析阶段记录的原视频标题。
    const QString displayTitle =
        m_pendingMediaTitle.isEmpty() ? info.title : m_pendingMediaTitle;
    m_pendingMediaTitle.clear();
    m_currentMediaTitle = displayTitle;
    m_titleBar->setTitle(displayTitle);
    setWindowTitle(QStringLiteral("%1 — MatrixPlayer").arg(displayTitle));
    m_controlBar->setTime(m_engine.positionMs(), info.durationMs);
    m_controlBar->setPlaying(true);
    m_controlBar->setHasAudio(info.hasAudio);
    // 边下边播时允许拖动：缓冲未完成会提示，完成后切到本地文件继续。
    m_controlBar->setSeekable(m_engine.isSeekable() || m_streamingPlayback);
    m_controlBar->setSpeed(m_engine.speed());
    m_controlBar->setQuality(qualityLabel(m_videoQuality), currentSiteSupportsQuality());
    updateSubtitleUi();
    updatePlaylistUi();

    if (m_qualitySeekMs >= 0) {
        // 切换清晰度后重新打开同一视频，尽量回到原来的播放位置。
        const qint64 seek = m_qualitySeekMs;
        m_qualitySeekMs = -1;
        if (seek > 1000 && (info.durationMs <= 0 || seek < info.durationMs - 3000))
            m_engine.seek(seek);
        if (!m_qualityAutoplay)
            m_engine.pause();
    } else if (m_pendingResume) {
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

void MainWindow::toggleMiniMode()
{
    setMiniMode(!m_miniMode);
}

void MainWindow::setMiniMode(bool mini)
{
    if (mini == m_miniMode)
        return;
    // 壁纸模式下主窗口本身是隐藏的，没有可收起的窗口形态。
    if (m_wallpaperMode)
        return;

    if (mini) {
        if (isFullscreenState())
            setFullscreen(false);
        // 从沉浸式无边框切到迷你模式：先把标题栏放回正常位置再收起窗口。
        if (m_immersiveMode)
            setImmersiveMode(false);
        // 迷你窗永远以普通窗口形态存在，先从最大化还原。
        if (isZoomedState()) {
            m_windowTransition = true;
            showNormal();
            m_windowTransition = false;
            applyWindowState(WindowState::Normal);
        }
        if (m_settingsPanel)
            m_settingsPanel->hide();
        rememberNormalGeometry();
        m_geometryBeforeMini = saveGeometry();
        m_playlistVisibleBeforeMini = m_playlistVisible;
        m_miniMode = true;
        m_playlistVisible = false;

        setMinimumSize(560, 360);
        // 窗口缩成 840x500：16:9 画面 + 顶部的标题栏（品牌 logo 与窗口按钮）
        // 和底部悬浮控制栏都能完整显示，不会把 logo / 按钮挤掉。
        QRect target(geometry().topLeft(), QSize(840, 500));
        if (QScreen* targetScreen = screen() ? screen() : QGuiApplication::primaryScreen()) {
            const QRect available = targetScreen->availableGeometry();
            target.setWidth(qMin(target.width(), available.width()));
            target.setHeight(qMin(target.height(), available.height()));
            target.moveLeft(qBound(available.left(), target.left(),
                                   available.right() - target.width() + 1));
            target.moveTop(qBound(available.top(), target.top(),
                                  available.bottom() - target.height() + 1));
        }
        m_windowTransition = true;
        setGeometry(target);
        m_windowTransition = false;

        m_controlBar->setMiniMode(true);
        m_controlBar->setPlaylistVisible(false);
        m_titleBar->setMiniMode(true);
        // 迷你模式把标题栏改为悬浮透明层浮在画面上方：品牌 logo 与窗口按钮
        // 保持可见，背景是半透明渐变不遮挡画面；用 Ctrl+Shift+M 或 Esc 退出。
        m_rootLayout->removeWidget(m_titleBar);
        m_titleBar->setParent(m_body);
        m_titleBar->show();
        m_playlistPanel->hide();
        m_playlistHandle->setVisible(false);
        positionOverlays();
        showControls();
        restartHideTimer();
        showToast(QStringLiteral("已进入迷你模式，按 Ctrl+Shift+M 可切换回普通窗口"));
    } else {
        m_miniMode = false;
        setMinimumSize(880, 560);
        m_titleBar->setMiniMode(false);
        m_controlBar->setMiniMode(false);
        // 退出 mini：标题栏从悬浮层放回根布局，恢复普通窗口形态。
        m_rootLayout->insertWidget(0, m_titleBar);
        m_titleBar->show();

        m_windowTransition = true;
        if (!m_geometryBeforeMini.isEmpty())
            restoreGeometry(m_geometryBeforeMini);
        m_windowTransition = false;
        m_geometryBeforeMini.clear();

        m_playlistVisible = m_playlistVisibleBeforeMini;
        m_playlistPanel->setVisible(m_playlistVisible && !m_playlistCollapsed);
        m_controlBar->setPlaylistVisible(m_playlistVisible);
        positionOverlays();
        updatePlaylistHandle();
        showControls();
        showToast(QStringLiteral("已退出迷你模式"));
    }
}

void MainWindow::toggleImmersiveMode()
{
    setImmersiveMode(!m_immersiveMode);
}

void MainWindow::setImmersiveMode(bool immersive)
{
    if (immersive == m_immersiveMode)
        return;
    // 壁纸模式下主窗口本身是隐藏的，没有可切换的窗口形态。
    if (m_wallpaperMode)
        return;

    if (immersive) {
        // 沉浸式无边框只适用于普通窗口形态，先退出全屏与迷你模式。
        if (isFullscreenState())
            setFullscreen(false);
        if (m_miniMode)
            setMiniMode(false);
        if (m_settingsPanel)
            m_settingsPanel->hide();

        // 无边框模式不放大窗口：原来是最大化的先还原成普通窗口，
        // 之后只收起标题栏与播放列表，尺寸保持进入前不变。
        if (isZoomedState()) {
            m_windowTransition = true;
            showNormal();
            m_windowTransition = false;
            applyWindowState(WindowState::Normal);
        }

        rememberNormalGeometry();
        m_geometryBeforeImmersive = saveGeometry();
        m_immersiveMode = true;
        m_playlistVisibleBeforeImmersive = m_playlistVisible;

        // 标题栏改为视频区内的悬浮层并隐藏，画面独占窗口。
        m_rootLayout->removeWidget(m_titleBar);
        m_titleBar->setParent(m_body);
        m_titleBar->hide();
        m_playlistVisible = false;
        m_playlistPanel->hide();
        m_playlistHandle->setVisible(false);
        // 无边框模式只留画面：控制栏的播放列表入口一并隐藏。
        m_controlBar->setPlaylistButtonHidden(true);
        m_immersiveExitButton->show();
        m_immersiveExitButton->raise();

        positionOverlays();
        showControls();
        restartHideTimer();
        setCursor(Qt::BlankCursor);
        showToast(QStringLiteral("已进入无边框模式，按 Ctrl+Shift+M 或 Esc 退出"));
    } else {
        m_immersiveMode = false;
        m_immersiveExitButton->hide();

        // 恢复进入沉浸式前的窗口几何。
        m_windowTransition = true;
        if (!m_geometryBeforeImmersive.isEmpty())
            restoreGeometry(m_geometryBeforeImmersive);
        m_windowTransition = false;
        m_geometryBeforeImmersive.clear();

        m_rootLayout->insertWidget(0, m_titleBar);
        m_titleBar->show();
        m_playlistVisible = m_playlistVisibleBeforeImmersive;
        m_playlistPanel->setVisible(m_playlistVisible && !m_playlistCollapsed);
        m_controlBar->setPlaylistVisible(m_playlistVisible);
        m_controlBar->setPlaylistButtonHidden(false);
        updatePlaylistHandle();
        unsetCursor();
        positionOverlays();
        showControls();
        restartHideTimer();
        showToast(QStringLiteral("已退出无边框模式"));
    }
}

void MainWindow::applyWindowOpacity(int percent)
{
    const int clamped = qBound(30, percent, 100);
    setWindowOpacity(clamped / 100.0);
    QSettings().setValue(QStringLiteral("ui/opacity"), clamped);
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
    // 原生重挂载后让 Qt 重新确认窗口可见并请求一次绘制，否则窗口会一直保持空白。
    m_wallpaperWindow->show();
    if (QWindow* handle = m_wallpaperWindow->windowHandle()) {
        handle->setVisible(true);
        handle->requestUpdate();
    }
#ifdef Q_OS_WIN
    RegisterHotKey(reinterpret_cast<HWND>(winId()), WallpaperMediaHotkeyId, 0,
                   VK_MEDIA_PLAY_PAUSE);
#endif
    // 壁纸窗口刚完成原生重挂载，Qt 可能还没收到一次有效的绘制事件；
    // 主动补一帧，保证暂停状态下也能立刻看到当前画面。
    QTimer::singleShot(0, this, [this] {
        if (!m_wallpaperWindow || !m_wallpaperWindow->render())
            return;
        const QImage frame = m_engine.currentFrame();
        if (!frame.isNull())
            m_wallpaperWindow->render()->setFrame(frame, m_engine.currentAspect());
        m_wallpaperWindow->render()->update();
        m_wallpaperWindow->update();
    });
    // 进入壁纸模式意味着开始桌面播放，暂停状态直接恢复播放，
    // 否则用户会看到静止桌面且没有可点击的播放按钮。
    if (m_engine.state() == PlayerEngine::State::Paused)
        m_engine.play();
    hide();

    if (m_trayIcon) {
        m_trayIcon->showMessage(QStringLiteral("动态壁纸"),
                                QStringLiteral("正在桌面播放。右键托盘图标可播放/暂停、切换音频或退出。"),
                                QSystemTrayIcon::Information, 2600);
    }
    return true;
}

void MainWindow::exitWallpaperMode(bool showWindow)
{
    if (!m_wallpaperMode)
        return;

#ifdef Q_OS_WIN
    UnregisterHotKey(reinterpret_cast<HWND>(winId()), WallpaperMediaHotkeyId);
#endif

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
        m_trayPlayAction = nullptr;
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
    Theme::prepareMenu(*m_trayMenu);
    m_trayPlayAction = m_trayMenu->addAction(
        m_engine.state() == PlayerEngine::State::Playing ? QStringLiteral("暂停")
                                                         : QStringLiteral("播放"));
    connect(m_trayPlayAction, &QAction::triggered, this, &MainWindow::togglePlayPause);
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
    // 直接播放（HLS 清单 / 站点剧集）不在播放列表里，不能拿列表的 currentIndex 当高亮，
    // 否则会点亮一个跟当前画面对不上的旧条目。
    const bool direct = m_directPlayback || !m_directEpisodeUrl.isEmpty();
    const int current = direct ? -1 : m_playlistModel.currentIndex();
    const int playing = (m_engine.hasMedia() && !direct) ? current : -1;

    // 标题按站点的规范化地址存（去掉 tvid 等参数），而列表条目里存的是原始地址。
    // 这里补一份「条目地址 → 标题」的映射，否则查不到标题的行会退化成显示一条网址。
    QHash<QString, QString> titles;
    const QStringList files = m_playlistModel.files();
    titles.reserve(files.size());
    for (const QString& file : files) {
        QString title = m_urlTitles.value(file);
        if (title.isEmpty())
            title = m_urlTitles.value(UrlResolver::sitePageUrl(file));
        if (title.isEmpty() && TorrentEngine::looksLikeTorrent(file))
            title = TorrentEngine::displayName(file);
        if (title.isEmpty() && ArchiveEngine::looksLikeArchive(file))
            title = ArchiveEngine::displayName(file);
        if (!title.isEmpty())
            titles.insert(file, title);
    }

    m_playlistPanel->setFiles(files, current, playing, titles);
    m_playlistPanel->setPlayingEpisode(m_directEpisodeUrl);
}

void MainWindow::updateOverlayTime()
{
    // 几何动画期间跳过字幕层全量重绘，避免和每帧 setGeometry 抢主线程。
    if (!m_engine.hasMedia() || m_windowTransition || m_windowAnimTimer)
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
    // 迷你 / 无边框模式下播放列表不可用（控制栏入口也已隐藏）。
    if (m_miniMode || m_immersiveMode)
        return;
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
    if (visible && (isFullscreenState() || m_miniMode || m_immersiveMode))
        return;
    m_playlistVisible = visible;
    m_playlistPanel->setVisible(visible);
    m_controlBar->setPlaylistVisible(visible);
    positionOverlays();
    if (visible)
        m_playlistPanel->raise();
    updatePlaylistHandle();
}

int MainWindow::clampPlaylistWidth(int width) const
{
    const int available = m_body ? m_body->width() : width + PlaylistWidthSafetyMargin;
    const int maxWidth =
        std::max(PlaylistMinWidth, available - PlaylistWidthSafetyMargin);
    return qBound(PlaylistMinWidth, width, maxWidth);
}

void MainWindow::finishPlaylistResize()
{
    QSettings().setValue(QStringLiteral("ui/playlistWidth"), m_playlistPreferredWidth);
}

// 分隔条光标不能只在 MouseMove 里 set/unset：Qt 对未开启 mouseTracking 的
// 子控件（播放列表面板头部、按钮、QListWidget 之外的区域等）不投递 MouseMove，
// 鼠标从分隔条移过去时 unsetCursor() 根本不会执行，左右箭头光标就会一直粘在
// m_body 上。这里改用全局光标位置重算，由 Enter/Leave 等必定投递的事件驱动。
void MainWindow::updatePlaylistResizeCursor()
{
    // 几何动画的每一帧都会间接触发这里；QCursor::pos() / frameGeometry() 是
    // 系统调用，动画期间光标状态也无从体现，结束后 positionOverlays 会刷新。
    if (!m_body || m_windowTransition || m_windowAnimTimer)
        return;

    const bool usable = m_playlistVisible && !m_playlistCollapsed && !isFullscreenState();
    bool hovered = false;
    if (usable) {
        if (m_playlistResizing) {
            // 拖拽过程中保持调宽光标，即使鼠标暂时移出窗口。
            hovered = true;
        } else {
            const QPoint global = QCursor::pos();
            // 鼠标移出窗口（或切到其他窗口）后不再保留分隔条光标。
            if (frameGeometry().contains(global)) {
                const QPoint local = m_body->mapFromGlobal(global);
                const int edge = m_body->width() - clampPlaylistWidth(m_playlistWidth);
                hovered = qAbs(local.x() - edge) <= 4;
            }
        }
    }

    if (hovered == m_playlistResizeCursorActive)
        return;

    m_playlistResizeCursorActive = hovered;
    if (hovered)
        m_body->setCursor(Qt::SplitHCursor);
    else
        m_body->unsetCursor();
    if (auto* grip = static_cast<PlaylistResizeGrip*>(m_playlistGrip))
        grip->setHovered(hovered);
}

void MainWindow::schedulePlaylistResizeCursorUpdate()
{
    if (m_cursorRefreshPending)
        return;
    m_cursorRefreshPending = true;
    QTimer::singleShot(0, this, [this] {
        m_cursorRefreshPending = false;
        updatePlaylistResizeCursor();
    });
}

void MainWindow::endPlaylistResize(bool saveWidth)
{
    if (!m_playlistResizing)
        return;
    m_playlistResizing = false;
    if (m_body) {
        m_body->unsetCursor();
        m_playlistResizeCursorActive = false;
    }
    if (auto* grip = static_cast<PlaylistResizeGrip*>(m_playlistGrip))
        grip->setActive(false);
    if (saveWidth)
        finishPlaylistResize();
    // 松手瞬间重新判断一次：仍停在分隔条上就保持调宽光标，否则还原。
    updatePlaylistResizeCursor();
}

void MainWindow::setPlaylistCollapsed(bool collapsed, bool animate)
{
    m_playlistCollapsed = collapsed;
    m_playlistPanel->setCollapsed(collapsed);
    m_playlistPanel->setVisible(m_playlistVisible && !collapsed);
    m_handleHoverShown = false;
    QSettings().setValue(QStringLiteral("ui/playlistCollapsed"), collapsed);

    // 折叠后播放列表不占宽度，视频与控制栏铺满；展开时回到用户拖出来的宽度。
    const int target = collapsed ? 0 : m_playlistPreferredWidth;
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
    const bool show = !m_miniMode && !m_immersiveMode && m_playlistVisible
        && !isFullscreenState() && (!m_playlistCollapsed || m_handleHoverShown);
    m_playlistHandle->setVisible(show);
    if (show)
        m_playlistHandle->raise();
}

bool MainWindow::isNativeMaximized() const
{
#ifdef Q_OS_WIN
    auto* self = const_cast<MainWindow*>(this);
    return IsZoomed(reinterpret_cast<HWND>(self->winId())) != FALSE;
#else
    return false;
#endif
}

bool MainWindow::isZoomedState() const
{
    return m_windowState == WindowState::Maximized || isMaximized()
        || windowState().testFlag(Qt::WindowMaximized) || isNativeMaximized();
}

namespace {

// 一个「普通窗口」的几何不该几乎铺满可用区域：最大化窗口的客户区只比可用
// 区域小几个像素，全屏窗口则比它还大，这两种都不能当作还原目标。
bool looksLikeFullWindow(const QRect& geometry, const QRect& available)
{
    if (!geometry.isValid() || !available.isValid())
        return false;
    return geometry.width() >= available.width() - 40
        && geometry.height() >= available.height() - 40;
}

} // namespace

QRect MainWindow::restoreTargetGeometry() const
{
    auto* self = const_cast<MainWindow*>(this);
    QScreen* targetScreen = self->screen();
    const QRect available = targetScreen ? targetScreen->availableGeometry() : QRect();

    QRect target = normalGeometry();
    if (target.width() < 320 || target.height() < 240
        || looksLikeFullWindow(target, available)) {
        target = m_lastNormalGeometry;
    }
    if (target.width() < 320 || target.height() < 240
        || looksLikeFullWindow(target, available)) {
        const int width = available.isValid() ? qMin(1280, available.width() - 80) : 1280;
        const int height = available.isValid() ? qMin(780, available.height() - 80) : 780;
        target = QRect(QPoint(0, 0), QSize(width, height));
        if (available.isValid())
            target.moveCenter(available.center());
    }

    if (available.isValid()) {
        target.setWidth(qMin(target.width(), available.width()));
        target.setHeight(qMin(target.height(), available.height()));
        target.moveLeft(qBound(available.left(), target.left(),
                               available.right() - target.width() + 1));
        target.moveTop(qBound(available.top(), target.top(),
                              available.bottom() - target.height() + 1));
    }
    return target;
}

void MainWindow::toggleMaximized()
{
    if (isFullscreenState()) {
        // 全屏中双击标题栏：退出全屏，回到进入全屏前的状态。
        setFullscreen(false);
        return;
    }

    // 上一次过渡还没结束就再次切换：先按当前动画的最终状态收尾，避免动画叠加。
    if (m_windowAnimTimer)
        finishWindowAnimation();

    if (isZoomedState()) {
        // 还原：目标几何要在清掉最大化标志之前取。
        const QRect target = restoreTargetGeometry();
        const QRect current = geometry();
        m_windowTransition = true;
#ifdef Q_OS_WIN
        if (isNativeMaximized())
            ShowWindow(reinterpret_cast<HWND>(winId()), SW_RESTORE);
#endif
        showNormal();
        applyWindowState(WindowState::Normal);
        // showNormal 会先把窗口弹回旧几何：同一轮事件循环里立刻摆回最大化尺寸，
        // 交给动画平滑收缩到目标位置，避免中间闪一帧小窗口。
        setGeometry(current);
        m_windowTransition = false;
        startWindowGeometryAnimation(target, false);
    } else {
        rememberNormalGeometry();
        QScreen* targetScreen = screen();
        QRect target = targetScreen ? targetScreen->availableGeometry() : QRect();
        if (target.width() < 320 || target.height() < 240)
            target = QRect(geometry().topLeft(), QSize(1280, 780));
        startWindowGeometryAnimation(target, true);
    }
}

void MainWindow::startWindowGeometryAnimation(const QRect& target, bool maximizeAtEnd)
{
    if (m_windowAnimTimer) {
        m_windowAnimTimer->stop();
        m_windowAnimTimer->deleteLater();
        m_windowAnimTimer = nullptr;
    }

    m_windowAnimStart = geometry();
    m_windowAnimTarget = target;
    m_windowAnimMaximize = maximizeAtEnd;
    // 标题栏按钮先切到最终形态，点击立刻有反馈。
    if (m_titleBar)
        m_titleBar->setMaximized(maximizeAtEnd);

    // QVariantAnimation 由 Qt 动画框架的统一定时器（约 16ms）驱动，高刷屏上
    // 也只跑到 60fps。这里换成 PreciseTimer 直接按屏幕刷新率出帧，并把时长
    // 量化成整数帧，避免最后一帧落在刷新间隔之间造成视觉停顿。
    m_windowAnimRefreshHz = screen() ? screen()->refreshRate() : 60.0;
    if (m_windowAnimRefreshHz < 60.0 || m_windowAnimRefreshHz > 240.0)
        m_windowAnimRefreshHz = 60.0;
    const int frames = qMax(2, qRound(m_windowAnimRefreshHz * 0.18));
    m_windowAnimDurationMs = qMax(32, qRound(frames * 1000.0 / m_windowAnimRefreshHz));
    m_windowAnimFrames = 0;
    m_windowAnimGeometryMs = 0;
    m_windowAnimMaxGeometryMs = 0;
    m_windowAnimLastTickMs = 0;
    m_windowAnimMaxGapMs = 0;
    m_windowAnimClock.start();

    auto* timer = new QTimer(this);
    m_windowAnimTimer = timer;
    timer->setTimerType(Qt::PreciseTimer);
    timer->setInterval(qMax(4, qRound(1000.0 / m_windowAnimRefreshHz)));
    connect(timer, &QTimer::timeout, this, &MainWindow::advanceWindowAnimation);
    // 过渡期间的 resize / move 是中间尺寸，不能记成「普通几何」。
    // 每帧 setGeometry 会让 Qt 把整窗口（含 QOpenGLWidget 与所有覆盖层）
    // 重绘一遍，实测单帧 ~50ms，这才是掉帧主因。动画期间冻结整窗口更新，
    // 由 DWM 拉伸旧内容跟随时，结束时统一恢复并刷新一次。
    setUpdatesEnabled(false);
    m_windowTransition = true;
    timer->start();
}

void MainWindow::advanceWindowAnimation()
{
    if (!m_windowAnimTimer)
        return;

    const qint64 elapsed = m_windowAnimClock.elapsed();
    if (m_windowAnimLastTickMs > 0)
        m_windowAnimMaxGapMs = qMax(m_windowAnimMaxGapMs, elapsed - m_windowAnimLastTickMs);
    m_windowAnimLastTickMs = elapsed;
    const double progress = qMin(1.0, double(elapsed) / m_windowAnimDurationMs);
    static const QEasingCurve curve(QEasingCurve::OutCubic);
    const double k = curve.valueForProgress(progress);
    const QRect& s = m_windowAnimStart;
    const QRect& t = m_windowAnimTarget;
    const QRect frame(
        qRound(s.left() + (t.left() - s.left()) * k),
        qRound(s.top() + (t.top() - s.top()) * k),
        qRound(s.width() + (t.width() - s.width()) * k),
        qRound(s.height() + (t.height() - s.height()) * k));
    // 同一帧内若没有实际变化就不触发 resize / 重绘。
    const qint64 t0 = m_windowAnimClock.elapsed();
    if (frame != geometry())
        setGeometry(frame);
    const qint64 cost = m_windowAnimClock.elapsed() - t0;
    m_windowAnimGeometryMs += cost;
    m_windowAnimMaxGeometryMs = qMax(m_windowAnimMaxGeometryMs, cost);
    ++m_windowAnimFrames;
    if (progress >= 1.0)
        finishWindowAnimation();
}

void MainWindow::finishWindowAnimation()
{
    if (m_windowAnimTimer) {
        m_windowAnimTimer->stop();
        m_windowAnimTimer->deleteLater();
        m_windowAnimTimer = nullptr;
        // 只在收尾时记一行诊断，动画过程中不产生任何文件 IO。
        const qint64 ms = qMax<qint64>(1, m_windowAnimClock.elapsed());
        logDragEvent(QStringLiteral("anim %1 frames / %2 ms = %3 fps, refresh %4 Hz, "
                                    "setGeometry avg %5 max %6 ms, maxGap %7 ms")
                         .arg(m_windowAnimFrames).arg(ms)
                         .arg(m_windowAnimFrames * 1000.0 / ms, 0, 'f', 1)
                         .arg(m_windowAnimRefreshHz, 0, 'f', 1)
                         .arg(double(m_windowAnimGeometryMs) / qMax(1, m_windowAnimFrames),
                              0, 'f', 1)
                         .arg(m_windowAnimMaxGeometryMs)
                         .arg(m_windowAnimMaxGapMs));
    }

    const bool maximize = m_windowAnimMaximize;
    m_windowAnimMaximize = false;
    // 动画最后一步已经停在目标矩形，这里只补齐系统状态。
    m_windowTransition = true;
    if (maximize)
        showMaximized();
    else
        setGeometry(m_windowAnimTarget);
    m_windowTransition = false;

    applyWindowState(maximize ? WindowState::Maximized : WindowState::Normal);
    if (!maximize)
        rememberNormalGeometry();
    if (m_titleBar)
        m_titleBar->setMaximized(maximize);
    setUpdatesEnabled(true);
    update();
}

void MainWindow::rememberNormalGeometry()
{
    // 状态切换过程中（showNormal / showMaximized / showFullScreen）会连续触发
    // resize/move，这时拿到的几何是过渡尺寸，记下来会把「还原」的目标弄坏。
    if (m_windowTransition || !isVisible() || isFullscreenState() || isZoomedState()
        || m_miniMode)
        return;
    // 排除与屏幕/可用区域几乎等大的“伪普通”几何（最大化、全屏过渡期间可能出现）。
    if (QScreen* s = screen()) {
        const QRect available = s->availableGeometry();
        if (looksLikeFullWindow(geometry(), available))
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
    // 迷你小窗 / 沉浸式模式直接切全屏会带回标题栏或丢掉形态，先回普通窗口。
    if (fullscreen && m_miniMode)
        setMiniMode(false);
    if (fullscreen && m_immersiveMode)
        setImmersiveMode(false);

    if (fullscreen) {
        // 记录进入全屏前的真实状态，供退出时准确恢复。
        m_stateBeforeFullscreen = isZoomedState() ? WindowState::Maximized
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

        m_windowTransition = true;
        showFullScreen();
        m_windowTransition = false;
        m_controlBar->setFullscreen(true);

        // 进入全屏立即隐藏工具栏与鼠标，画面铺满整屏。
        m_hideTimer->stop();
        m_controlBar->hide();
        setCursor(Qt::BlankCursor);
    } else {
        // 退出全屏：进入前是最大化则回最大化，否则回 Normal 并恢复原 geometry。
        // showNormal/showMaximized 会连续触发 resize，快照要跨过这段过渡。
        const QRect normalBefore = restoreTargetGeometry();
        m_windowTransition = true;
        if (m_stateBeforeFullscreen == WindowState::Maximized) {
            showMaximized();
            // 从全屏直接 showMaximized 时 Qt 可能没把最大化标志落到窗口上，
            // 这里补一次显式状态，保证标题栏按钮与后续「还原」判断一致。
            if (!isMaximized() && !isNativeMaximized())
                setWindowState((windowState() & ~Qt::WindowFullScreen) | Qt::WindowMaximized);
        } else {
            showNormal();
        }
        m_windowTransition = false;
        // 过渡期间可能把全屏/最大化尺寸记成普通几何，这里用进入前的快照覆盖回来。
        m_lastNormalGeometry = normalBefore;
        m_hasNormalGeometry = true;

        if (m_stateBeforeFullscreen == WindowState::Maximized) {
            applyWindowState(WindowState::Maximized);
        } else {
            applyWindowState(WindowState::Normal);
            setGeometry(normalBefore);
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
    Theme::prepareMenu(menu);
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

QString MainWindow::qualityLabel(int quality) const
{
    if (quality < 0)
        return QStringLiteral("最高");
    if (quality == 0)
        return QStringLiteral("自动");
    return QStringLiteral("%1p").arg(quality);
}

bool MainWindow::currentSiteSupportsQuality() const
{
    if (!m_directEpisodeUrl.isEmpty())
        return UrlResolver::isSupportedSiteUrl(m_directEpisodeUrl);
    return UrlResolver::isSupportedSiteUrl(m_playlistModel.currentFile());
}

void MainWindow::populateQualityMenu(QMenu* menu)
{
    if (!currentSiteSupportsQuality()) {
        auto* empty = menu->addAction(QStringLiteral("仅站点视频（YouTube / B 站 / 爱奇艺 / 腾讯视频 / 优酷）支持切换清晰度"));
        empty->setEnabled(false);
        return;
    }

    struct QualityItem {
        int value;
        const char* label;
    };
    static const QualityItem items[] = {
        {0, "自动（480p 以内）"}, {360, "360p"},  {480, "480p"},
        {720, "720p"},           {1080, "1080p"}, {-1, "最高画质"},
    };

    auto* group = new QActionGroup(menu);
    group->setExclusive(true);
    for (const QualityItem& item : items) {
        auto* action = menu->addAction(QString::fromUtf8(item.label));
        action->setCheckable(true);
        action->setChecked(item.value == m_videoQuality);
        group->addAction(action);
        const int value = item.value;
        connect(action, &QAction::triggered, this, [this, value] { applyQuality(value); });
    }
}

void MainWindow::showQualityMenu(const QPoint& globalPos)
{
    m_hideTimer->stop();
    QMenu menu(this);
    Theme::prepareMenu(menu);
    populateQualityMenu(&menu);
    menu.exec(globalPos);
    restartHideTimer();
}

void MainWindow::applyQuality(int quality)
{
    if (quality == m_videoQuality)
        return;

    m_videoQuality = quality;
    QSettings().setValue(QStringLiteral("video/quality"), quality);
    if (m_controlBar)
        m_controlBar->setQuality(qualityLabel(quality), currentSiteSupportsQuality());

    if (!currentSiteSupportsQuality()) {
        showToast(QStringLiteral("清晰度设置将在播放站点视频时生效"));
        return;
    }
    if (!m_engine.hasMedia()) {
        showToast(QStringLiteral("已选择 %1，播放时生效").arg(qualityLabel(quality)));
        return;
    }

    // 直接播放的剧集不在列表里，重新解析同一个地址即可换清晰度。
    if (!m_directEpisodeUrl.isEmpty()) {
        const QString pageUrl = m_directEpisodeUrl;
        const QString title = m_currentMediaTitle;
        m_qualitySeekMs = std::max<qint64>(0, m_engine.positionMs());
        m_qualityAutoplay = m_engine.state() == PlayerEngine::State::Playing;
        m_switchingQuality = true;
        showToast(QStringLiteral("正在切换到 %1…").arg(qualityLabel(quality)));
        playDirectEpisode(pageUrl, title);
        return;
    }

    const int index = m_playlistModel.currentIndex();
    if (index < 0)
        return;

    // 记录当前位置，重新解析后回到同一时间点。
    m_qualitySeekMs = std::max<qint64>(0, m_engine.positionMs());
    m_qualityAutoplay = m_engine.state() == PlayerEngine::State::Playing;
    m_switchingQuality = true;
    showToast(QStringLiteral("正在切换到 %1…").arg(qualityLabel(quality)));
    playIndex(index);
}

void MainWindow::storeSiteTitle(const QString& url, const QString& title)
{
    const QString pageUrl = UrlResolver::sitePageUrl(url);
    const QString trimmed = title.trimmed();
    if (pageUrl.isEmpty() || trimmed.isEmpty())
        return;
    if (m_urlTitles.value(pageUrl) == trimmed)
        return;

    m_urlTitles.insert(pageUrl, trimmed);
    QVariantMap titles;
    for (auto it = m_urlTitles.cbegin(); it != m_urlTitles.cend(); ++it)
        titles.insert(it.key(), it.value());
    QSettings().setValue(QStringLiteral("playlist/titles"), titles);
    updatePlaylistUi();
}

void MainWindow::showAudioMenu(const QPoint& globalPos)
{
    m_hideTimer->stop();
    QMenu menu(this);
    Theme::prepareMenu(menu);
    populateAudioMenu(&menu);
    menu.exec(globalPos);
    restartHideTimer();
}

void MainWindow::showSubtitleMenu(const QPoint& globalPos)
{
    m_hideTimer->stop();
    QMenu menu(this);
    Theme::prepareMenu(menu);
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

    auto* visibility = menu->addAction(QStringLiteral("显示字幕"));
    visibility->setCheckable(true);
    visibility->setChecked(m_subtitleOverlay->isEnabled());
    connect(visibility, &QAction::toggled, this, [this](bool enabled) {
        m_subtitleOverlay->setEnabled(enabled);
        QSettings().setValue(QStringLiteral("subtitle/enabled"), enabled);
    });

    menu->addSeparator();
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
    auto* appearance = menu->addAction(QStringLiteral("字幕显示设置…"));
    connect(appearance, &QAction::triggered, this,
            [this] { openSettingsPanel(SettingsPanel::Section::Subtitle); });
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
    Theme::prepareMenu(menu);
    if (index >= 0) {
        const QString itemPath = m_playlistModel.fileAt(index);
        auto* play = menu.addAction(QStringLiteral("播放"));
        connect(play, &QAction::triggered, this, [this, index] { playIndex(index); });

        if (m_playlistPanel->hasEpisodeGroup(itemPath)) {
            auto* toggleEpisodes = menu.addAction(QStringLiteral("展开 / 收起剧集"));
            connect(toggleEpisodes, &QAction::triggered, this, [this, itemPath] {
                m_playlistPanel->toggleEpisodeGroup(itemPath);
            });
        }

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
        auto* downloadItem = menu.addAction(QStringLiteral("下载本视频…"));
        connect(downloadItem, &QAction::triggered, this, [this, index] {
            if (index != m_playlistModel.currentIndex()) {
                showToast(QStringLiteral("先播放这一项再下载"));
                return;
            }
            downloadCurrentMedia();
        });
        menu.addSeparator();
    }
    if (m_playlistPanel->hasEpisodeGroups()) {
        const bool anyCollapsed = m_playlistPanel->isAnyEpisodeGroupCollapsed();
        auto* expandAll = menu.addAction(QStringLiteral("展开全部剧集"));
        connect(expandAll, &QAction::triggered, this,
                [this] { m_playlistPanel->expandAllEpisodeGroups(); });
        auto* collapseAll = menu.addAction(QStringLiteral("收起全部剧集"));
        connect(collapseAll, &QAction::triggered, this,
                [this] { m_playlistPanel->collapseAllEpisodeGroups(); });
        expandAll->setEnabled(anyCollapsed);
        collapseAll->setEnabled(!anyCollapsed);
        menu.addSeparator();
    }
    auto* addFolder = menu.addAction(QStringLiteral("添加文件夹…"));
    connect(addFolder, &QAction::triggered, this, &MainWindow::openFolderDialog);
    auto* addUrl = menu.addAction(QStringLiteral("添加视频地址…"));
    connect(addUrl, &QAction::triggered, this, [this] { openUrlDialog(true); });
    auto* addMagnet = menu.addAction(QStringLiteral("添加磁力链接播放…"));
    connect(addMagnet, &QAction::triggered, this, &MainWindow::openMagnetDialog);
    auto* clear = menu.addAction(QStringLiteral("清空播放列表"));
    connect(clear, &QAction::triggered, this, [this] {
        if (m_engine.hasMedia())
            stopPlayback();
        m_playlistModel.clear();
        m_replayMedia.clear();
        updatePlaylistUi();
    });
    menu.exec(globalPos);
    restartHideTimer();
}

// ---------------------------------------------------------------------------
// 图片浏览
// ---------------------------------------------------------------------------

QStringList MainWindow::collectImageFiles(const QString& dir, bool recursive)
{
    QStringList images;
    const QDirIterator::IteratorFlags flags =
        recursive ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags;
    QDirIterator it(dir, PlaylistManager::imageFilters(), QDir::Files | QDir::Readable, flags);
    while (it.hasNext())
        images << it.next();
    images.sort(Qt::CaseInsensitive);
    return images;
}

void MainWindow::browseImages(const QStringList& files, int index)
{
    QStringList valid;
    for (const QString& file : files) {
        const QFileInfo info(file);
        if (!info.isFile() || !PlaylistManager::isImageFile(info.absoluteFilePath()))
            continue;
        const QString absolute = info.absoluteFilePath();
        if (!valid.contains(absolute))
            valid << absolute;
    }
    if (valid.isEmpty()) {
        showToast(QStringLiteral("没有可浏览的图片"));
        return;
    }

    int target = qBound(0, index, valid.size() - 1);
    // 单张图片：自动收集同目录其他图片，按文件名顺序连续浏览。
    if (valid.size() == 1) {
        const QString absolute = valid.first();
        const QStringList siblings =
            collectImageFiles(QFileInfo(absolute).absolutePath(), false);
        if (siblings.size() > 1 && siblings.contains(absolute)) {
            target = siblings.indexOf(absolute);
            valid = siblings;
        }
    }

    // 切到图片前停掉视频播放与后台下载 / 解压。
    if (m_engine.hasMedia()) {
        saveProgress();
        m_engine.stop();
    }
    if (m_torrent && m_torrent->isActive())
        m_torrent->stop();
    if (m_archive && m_archive->isActive())
        m_archive->stop();
    if (m_urlResolver)
        m_urlResolver->stopStream();
    m_streamingPlayback = false;
    m_streamCachePath.clear();
    m_streamCachePageUrl.clear();

    if (!m_imageMode) {
        if (m_settingsPanel)
            m_settingsPanel->hide();
        m_playlistVisibleBeforeImage = m_playlistVisible;
        m_imageMode = true;
        m_slideshowEnabled = false;
        m_emptyState->hide();
        if (m_adOverlay)
            m_adOverlay->hideAd();
        m_subtitleOverlay->hide();
        m_controlBar->hide();
        m_controlBar->setPlaying(false);
        m_video->clearFrame();
        m_playlistVisible = false;
        m_playlistPanel->hide();
        if (m_playlistHandle)
            m_playlistHandle->setVisible(false);
        m_playlistModel.setCurrentIndex(-1);
        m_currentMediaTitle.clear();
        m_replayMedia.clear();
        m_directPlayback = false;
        updatePlaylistUi();
        if (m_imageView) {
            m_imageView->show();
            m_imageView->raise();
        }
    }

    m_imageFiles = valid;
    m_slideshowEnabled = false;
    if (m_slideshowTimer)
        m_slideshowTimer->stop();
    positionOverlays();
    showImageAt(target);
    showImageToolBar();
    restartHideTimer();
}

bool MainWindow::showImageAt(int index)
{
    if (!m_imageMode || m_imageFiles.isEmpty() || !m_imageView)
        return false;
    const int count = m_imageFiles.size();
    index = ((index % count) + count) % count;
    const QString path = m_imageFiles.at(index);
    QString error;
    if (!m_imageView->loadFile(path, &error)) {
        showToast(QStringLiteral("无法打开图片：%1").arg(QFileInfo(path).fileName()));
        return false;
    }
    m_imageIndex = index;
    m_replayMedia.clear();
    updateImageInfo();
    const QString name = QFileInfo(path).fileName();
    const QString title = count > 1 ? QStringLiteral("%1 (%2/%3)").arg(name).arg(index + 1).arg(count)
                                    : name;
    m_titleBar->setTitle(title);
    setWindowTitle(QStringLiteral("%1 — MatrixPlayer").arg(title));
    m_imageView->setSlideshowActive(m_slideshowEnabled && count > 1);
    if (m_slideshowEnabled && m_slideshowTimer)
        m_slideshowTimer->start();
    updateImageToolBar();
    m_imageView->raise();
    if (m_imageToolBar && m_imageToolBar->isVisible())
        m_imageToolBar->raise();
    return true;
}

void MainWindow::updateImageInfo()
{
    if (!m_imageView || m_imageIndex < 0 || m_imageIndex >= m_imageFiles.size())
        return;
    const QSize size = m_imageView->sourceSize();
    const QString name = QFileInfo(m_imageFiles.at(m_imageIndex)).fileName();
    m_imageView->setInfoText(QStringLiteral("%1 · %2×%3 · %4 / %5")
                                 .arg(name)
                                 .arg(size.width())
                                 .arg(size.height())
                                 .arg(m_imageIndex + 1)
                                 .arg(m_imageFiles.size()));
}

void MainWindow::stepImage(int delta)
{
    if (!m_imageMode || m_imageFiles.size() < 2)
        return;
    const int count = m_imageFiles.size();
    int cur = m_imageIndex;
    // 坏图 / 损坏文件自动跳过，最多试一圈。
    for (int attempt = 0; attempt < count; ++attempt) {
        cur = ((cur + delta) % count + count) % count;
        if (showImageAt(cur))
            return;
    }
}

void MainWindow::toggleImageSlideshow()
{
    if (!m_imageMode)
        return;
    if (m_imageFiles.size() < 2) {
        showToast(QStringLiteral("至少两张图片才能幻灯片播放"));
        return;
    }
    m_slideshowEnabled = !m_slideshowEnabled;
    if (m_slideshowTimer) {
        if (m_slideshowEnabled)
            m_slideshowTimer->start();
        else
            m_slideshowTimer->stop();
    }
    if (m_imageView)
        m_imageView->setSlideshowActive(m_slideshowEnabled);
    updateImageToolBar();
    showToast(m_slideshowEnabled ? QStringLiteral("幻灯片播放（空格暂停）")
                                 : QStringLiteral("已暂停幻灯片"));
}

void MainWindow::updateImageToolBar()
{
    if (!m_imageToolBar)
        return;
    const bool multiple = m_imageFiles.size() > 1;
    m_imageToolBar->setHasMultiple(multiple);
    m_imageToolBar->setSlideshowActive(m_slideshowEnabled && multiple);
    if (m_imageView)
        m_imageToolBar->setZoom(m_imageView->scale(), m_imageView->fitMode());
}

void MainWindow::showImageToolBar()
{
    if (!m_imageMode || !m_imageToolBar)
        return;
    // 工具栏浮现时把信息条抬到上方，避免重叠。
    if (m_imageView)
        m_imageView->setInfoBottomMargin(ImageToolBarHeight + 22);
    if (!m_imageToolBar->isVisible())
        m_imageToolBar->show();
    m_imageToolBar->raise();
    updateImageToolBar();
}

void MainWindow::hideImageToolBar()
{
    if (!m_imageToolBar || !m_imageToolBar->isVisible())
        return;
    // 鼠标停在工具栏上时不收起，方便连续操作。
    if (m_imageToolBar->underMouse())
        return;
    m_imageToolBar->hide();
    if (m_imageView)
        m_imageView->setInfoBottomMargin(18);
}

void MainWindow::leaveImageMode(bool restoreUi)
{
    if (!m_imageMode)
        return;
    m_imageMode = false;
    m_slideshowEnabled = false;
    if (m_slideshowTimer)
        m_slideshowTimer->stop();
    m_imageFiles.clear();
    m_imageIndex = -1;
    if (m_imageView) {
        m_imageView->clear();
        m_imageView->hide();
        m_imageView->setInfoBottomMargin(18);
    }
    if (m_imageToolBar)
        m_imageToolBar->hide();
    m_playlistVisible = m_playlistVisibleBeforeImage;
    m_subtitleOverlay->show();
    if (restoreUi) {
        m_emptyState->show();
        m_emptyState->raise();
        m_titleBar->setTitle(QStringLiteral("MatrixPlayer"));
        setWindowTitle(QStringLiteral("MatrixPlayer"));
        positionOverlays();
        showControls();
        restartHideTimer();
        showToast(QStringLiteral("已退出图片浏览"));
    } else {
        positionOverlays();
    }
}

void MainWindow::showImageContextMenu(const QPoint& globalPos)
{
    m_hideTimer->stop();
    QMenu menu(this);
    Theme::prepareMenu(menu);
    const bool multiple = m_imageFiles.size() > 1;

    auto* previous = menu.addAction(QStringLiteral("上一张"));
    previous->setEnabled(multiple);
    previous->setShortcut(QKeySequence(Qt::Key_Left));
    connect(previous, &QAction::triggered, this, [this] { stepImage(-1); });
    auto* next = menu.addAction(QStringLiteral("下一张"));
    next->setEnabled(multiple);
    next->setShortcut(QKeySequence(Qt::Key_Right));
    connect(next, &QAction::triggered, this, [this] { stepImage(1); });
    auto* slideshow = menu.addAction(m_slideshowEnabled ? QStringLiteral("暂停幻灯片")
                                                         : QStringLiteral("幻灯片播放"));
    slideshow->setEnabled(multiple);
    slideshow->setShortcut(QKeySequence(Qt::Key_Space));
    connect(slideshow, &QAction::triggered, this, &MainWindow::toggleImageSlideshow);
    menu.addSeparator();

    auto* fit = menu.addAction(QStringLiteral("适应窗口"));
    fit->setShortcut(QKeySequence(Qt::Key_0));
    connect(fit, &QAction::triggered, this, [this] {
        if (m_imageView)
            m_imageView->setFitMode();
    });
    auto* actual = menu.addAction(QStringLiteral("实际大小 (1:1)"));
    actual->setShortcut(QKeySequence(Qt::Key_1));
    connect(actual, &QAction::triggered, this, [this] {
        if (m_imageView)
            m_imageView->setActualScale();
    });
    auto* zoomIn = menu.addAction(QStringLiteral("放大"));
    zoomIn->setShortcut(QKeySequence(Qt::Key_Plus));
    connect(zoomIn, &QAction::triggered, this, [this] {
        if (m_imageView)
            m_imageView->zoomStep(1);
    });
    auto* zoomOut = menu.addAction(QStringLiteral("缩小"));
    zoomOut->setShortcut(QKeySequence(Qt::Key_Minus));
    connect(zoomOut, &QAction::triggered, this, [this] {
        if (m_imageView)
            m_imageView->zoomStep(-1);
    });
    auto* rotate = menu.addAction(QStringLiteral("顺时针旋转 90°"));
    rotate->setShortcut(QKeySequence(Qt::Key_R));
    connect(rotate, &QAction::triggered, this, [this] {
        if (m_imageView)
            m_imageView->rotateClockwise();
    });
    menu.addSeparator();

    auto* openImage = menu.addAction(QStringLiteral("浏览图片…"));
    connect(openImage, &QAction::triggered, this, &MainWindow::openImageDialog);
    auto* open = menu.addAction(QStringLiteral("打开文件…"));
    connect(open, &QAction::triggered, this, &MainWindow::openFileDialog);
    auto* fullscreen = menu.addAction(isFullscreenState() ? QStringLiteral("退出全屏")
                                                          : QStringLiteral("全屏"));
    fullscreen->setShortcut(QKeySequence(Qt::Key_F));
    connect(fullscreen, &QAction::triggered, this, &MainWindow::toggleFullscreen);
    menu.addSeparator();
    auto* exitImage = menu.addAction(QStringLiteral("退出图片浏览"));
    exitImage->setShortcut(QKeySequence(Qt::Key_Escape));
    connect(exitImage, &QAction::triggered, this, [this] { leaveImageMode(true); });
    menu.exec(globalPos);
}

void MainWindow::showVideoContextMenu(const QPoint& globalPos)
{
    if (m_imageMode) {
        showImageContextMenu(globalPos);
        return;
    }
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
        Theme::prepareMenu(*audioMenu);
        populateAudioMenu(audioMenu);
        auto* subtitleMenu = menu.addMenu(QStringLiteral("字幕"));
        Theme::prepareMenu(*subtitleMenu);
        populateSubtitleMenu(subtitleMenu);
        auto* qualityMenu = menu.addMenu(QStringLiteral("清晰度"));
        Theme::prepareMenu(*qualityMenu);
        populateQualityMenu(qualityMenu);

        auto* screenshot = menu.addAction(QStringLiteral("截取当前画面"));
        connect(screenshot, &QAction::triggered, this, &MainWindow::takeScreenshot);
        auto* download = menu.addAction(QStringLiteral("下载本视频…"));
        download->setShortcut(QKeySequence(QStringLiteral("Ctrl+D")));
        connect(download, &QAction::triggered, this, &MainWindow::downloadCurrentMedia);
        auto* playbackSettings = menu.addAction(QStringLiteral("播放设置…"));
        connect(playbackSettings, &QAction::triggered, this, &MainWindow::showSettingsPanel);
        auto* pictureSettings = menu.addAction(QStringLiteral("画面调节…"));
        connect(pictureSettings, &QAction::triggered, this,
                [this] { openSettingsPanel(SettingsPanel::Section::Picture); });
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
    auto* openImage = menu.addAction(QStringLiteral("浏览图片…"));
    connect(openImage, &QAction::triggered, this, &MainWindow::openImageDialog);
    auto* openFolder = menu.addAction(QStringLiteral("打开文件夹…"));
    connect(openFolder, &QAction::triggered, this, &MainWindow::openFolderDialog);
    auto* openUrl = menu.addAction(QStringLiteral("打开网络链接…"));
    connect(openUrl, &QAction::triggered, this, &MainWindow::openUrlDialog);
    auto* subtitleSettings = menu.addAction(QStringLiteral("字幕显示设置…"));
    connect(subtitleSettings, &QAction::triggered, this,
            [this] { openSettingsPanel(SettingsPanel::Section::Subtitle); });
    // 无边框模式没有播放列表面板，入口（按钮 / 快捷键 / 菜单）一并隐藏。
    if (!m_immersiveMode) {
        auto* playlist = menu.addAction(QStringLiteral("播放列表"));
        connect(playlist, &QAction::triggered, this, &MainWindow::togglePlaylist);
    }
    // 快捷键挂在窗口上（Ctrl+Shift+M），这里只写提示文字：
    // 再给菜单项注册一次的话，菜单打开时按快捷键会被两边各触发一次，等于没切换。
    auto* borderless = menu.addAction(m_immersiveMode ? QStringLiteral("退出无边框模式\tCtrl+Shift+M")
                                                      : QStringLiteral("无边框模式\tCtrl+Shift+M"));
    connect(borderless, &QAction::triggered, this, &MainWindow::toggleImmersiveMode);
    auto* fullscreen = menu.addAction(isFullscreenState() ? QStringLiteral("退出全屏")
                                                    : QStringLiteral("全屏"));
    connect(fullscreen, &QAction::triggered, this, &MainWindow::toggleFullscreen);

    menu.addSeparator();
    auto* shortcutsAction = menu.addAction(QStringLiteral("快捷键一览"));
    connect(shortcutsAction, &QAction::triggered, this, &MainWindow::showShortcutHelp);

    auto* languageMenu = menu.addMenu(QStringLiteral("语言 / Language"));
    Theme::prepareMenu(*languageMenu);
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
    openSettingsPanel(SettingsPanel::Section::Playback);
}

void MainWindow::openSettingsPanel(SettingsPanel::Section section)
{
    m_hideTimer->stop();
    m_settingsPanel->showSection(QCursor::pos(), section, settingsPanelState());
}

SettingsPanel::State MainWindow::settingsPanelState() const
{
    SettingsPanel::State state;
    state.hardwareDecoding = m_engine.hardwareDecoding();
    state.lowMemory = m_engine.lowMemoryMode();
    state.showIntro = m_showIntro;
    state.themeId = Theme::currentThemeId();
    state.customThemeColor = Theme::customAccent();
    state.brightness = m_engine.brightness();
    state.contrast = m_engine.contrast();
    state.saturation = m_engine.saturation();
    state.subtitleFontScale = m_subtitleOverlay->fontScale();
    state.subtitleColor = m_subtitleOverlay->textColor();
    state.subtitleColorOverride = m_subtitleOverlay->colorOverride();
    state.subtitlePosition = m_subtitleOverlay->positionMode();
    state.subtitleOffset = m_subtitleOverlay->verticalOffset();
    state.subtitleEnabled = m_subtitleOverlay->isEnabled();
    state.subtitleOutlineScale = m_subtitleOverlay->outlineScale();
    state.subtitleOutlineOverride = m_subtitleOverlay->outlineOverride();
    state.borderlessMode = m_immersiveMode;
    state.windowOpacity = qRound(windowOpacity() * 100.0);
    return state;
}

void MainWindow::setUiTheme(const QString& id, bool announce)
{
    QString appliedId = id;
    QColor customColor;
    if (id == QLatin1String("custom")) {
        customColor = QColor(QSettings()
                                 .value(QStringLiteral("ui/customAccent"))
                                 .toString());
        if (!customColor.isValid()) {
            // 配置缺失时回退到默认主题，避免界面处于未定义配色。
            appliedId = Theme::paletteId(Theme::Palette::Violet);
            Theme::setCustomAccent(QColor());
            Theme::setPalette(Theme::Palette::Violet);
        } else {
            Theme::setCustomAccent(customColor);
        }
    } else {
        Theme::setCustomAccent(QColor());
        Theme::setPalette(Theme::paletteFromId(id));
        appliedId = Theme::paletteId(Theme::currentPalette());
    }
    Theme::apply(*qApp);
    if (m_emptyState)
        m_emptyState->refreshTheme();
    if (m_playlistPanel)
        m_playlistPanel->refreshTheme();
    if (m_settingsPanel)
        m_settingsPanel->refreshTheme();
    if (m_controlBar)
        m_controlBar->refreshTheme();
    for (QWidget* widget : QApplication::allWidgets())
        widget->update();
    QSettings().setValue(QStringLiteral("ui/accentTheme"), appliedId);
    updateWindowRounding();
    if (announce) {
        showToast(appliedId == QLatin1String("custom")
                      ? QStringLiteral("已应用自定义主题色：%1").arg(Theme::accent().name())
                      : QStringLiteral("已切换主题：%1")
                            .arg(Theme::paletteName(Theme::currentPalette())));
    }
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

    // 直接播放（m3u8 等不进列表的媒体）播完就停在最后一帧，不跳列表下一集。
    if (m_directPlayback) {
        // 直接播放的剧集不算「列表项」，但同一分集组里还有下一集就接着按顺序放。
        if (!m_directEpisodeUrl.isEmpty() &&
            m_playlistModel.loopMode() == PlaylistManager::LoopMode::SingleLoop) {
            m_engine.seek(0);
            m_engine.play();
            return;
        }
        if (playAdjacentEpisode(true) == EpisodeStep::Moved)
            return;
        const QImage lastFrame = m_engine.currentFrame();
        const double lastAspect = m_engine.currentAspect();
        stopPlaybackInternal(true);
        if (!lastFrame.isNull()) {
            m_emptyState->hide();
            m_video->setFrame(lastFrame, lastAspect);
            if (m_wallpaperWindow && m_wallpaperWindow->render())
                m_wallpaperWindow->render()->setFrame(lastFrame, lastAspect);
        }
        showToast(QStringLiteral("播放结束"));
        return;
    }

    const int current = m_playlistModel.currentIndex();
    const int next = m_playlistModel.nextIndex(true);

    if (m_playlistModel.loopMode() == PlaylistManager::LoopMode::SingleLoop) {
        m_engine.seek(0);
        m_engine.play();
        return;
    }
    // 正在播的是分集组里的一集：先按剧集顺序推进，最后一集再回到播放列表。
    if (playAdjacentEpisode(true) == EpisodeStep::Moved)
        return;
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
    stopPlaybackInternal(true);
    if (!lastFrame.isNull()) {
        m_emptyState->hide();
        m_video->setFrame(lastFrame, lastAspect);
        if (m_wallpaperWindow && m_wallpaperWindow->render())
            m_wallpaperWindow->render()->setFrame(lastFrame, lastAspect);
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
    if (m_imageMode) {
        // 图片模式不显示播放控制栏，改用浮动图片工具栏；全屏时标题栏随鼠标浮现，光标恢复。
        showImageToolBar();
        if (isFullscreenState() && !m_immersiveMode) {
            m_titleBar->show();
            m_titleBar->raise();
        }
        unsetCursor();
        return;
    }
    const bool fullscreen = isFullscreenState();
    const bool wasHidden =
        !m_controlBar->isVisible() || (fullscreen && !m_titleBar->isVisible());
    // 沉浸式无边框模式隐藏标题栏后不再浮现它，只显示悬浮控制栏。
    if (fullscreen && !m_immersiveMode) {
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

    if (m_imageMode) {
        hideImageToolBar();
        if (isFullscreenState() || m_immersiveMode) {
            m_titleBar->hide();
            setCursor(Qt::BlankCursor);
        }
        return;
    }

    // 沉浸式模式与全屏一样：隐藏控制栏与光标，只留画面。标题栏本就隐藏。
    if (isFullscreenState() || m_immersiveMode) {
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
    // 沉浸式模式与全屏一样常驻隐藏计时：只要没有交互就隐藏控制栏。
    // 图片模式同样静止后收起浮动工具栏。
    if (m_imageMode || isFullscreenState() || m_immersiveMode ||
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
    const bool fullscreen = isFullscreenState();
    // 沉浸式无边框模式与全屏一样：视频铺满整窗，隐藏播放列表。
    const bool immersive = m_immersiveMode;
    const bool playlistShown =
        m_playlistVisible && !m_playlistCollapsed && !fullscreen && !immersive && !m_imageMode;
    // 窗口变窄时按可用空间收敛面板宽度，避免把视频区挤没。
    const int playlistWidth = playlistShown ? clampPlaylistWidth(m_playlistWidth)
                                            : m_playlistWidth;
    const QSize adSize = m_adOverlay ? m_adOverlay->size() : QSize();

    // 窗口缩放动画每帧都会触发 m_body 的 Resize，eventFilter 与显式调用还可能
    // 在同一帧重复调用本函数。几何与各覆盖层状态都没变时直接跳过，避免十几次
    // setGeometry / raise 造成子控件重排与 QOpenGLWidget 重复分配默认 FBO。
    const QList<int> key{
        area.x(), area.y(), area.width(), area.height(),
        playlistWidth, int(playlistShown), int(m_playlistVisible),
        int(m_playlistCollapsed), int(fullscreen), int(m_handleHoverShown),
        int(m_miniMode), int(m_immersiveMode), int(m_imageMode),
        adSize.width(), adSize.height()};
    if (key == m_lastOverlayKey) {
        schedulePlaylistResizeCursorUpdate();
        return;
    }
    m_lastOverlayKey = key;

    // 覆盖式布局：视频区域铺满到窗口底部，控制栏透明浮在视频之上。
    QRect videoArea(0, 0, area.width(), area.height());
    if (m_playlistVisible && !fullscreen)
        videoArea.setWidth(area.width() - playlistWidth);

    m_video->setGeometry(videoArea);
    if (m_imageView)
        m_imageView->setGeometry(videoArea);
    m_emptyState->setGeometry(videoArea);
    m_subtitleOverlay->setGeometry(videoArea);

    // 广告卡片固定在画面右下角、控制栏上方，窗口缩放时跟随视频区域。
    if (m_adOverlay) {
        constexpr int adMargin = 16;
        const int adWidth = m_adOverlay->width();
        const int adHeight = m_adOverlay->height();
        const int adX = qMax(adMargin, videoArea.width() - adWidth - adMargin);
        const int adY = qMax(adMargin, videoArea.height() - ControlBarHeight - adHeight - adMargin);
        m_adOverlay->setGeometry(adX, adY, adWidth, adHeight);
    }
    // 提示条跟随视频区域居中，播放列表展开时不会偏到窗口右侧。
    m_toast->setAnchorRect(QRect(0, 0, videoArea.width(), area.height()));

    m_playlistPanel->setVisible(playlistShown);
    if (playlistShown) {
        m_playlistPanel->setGeometry(area.width() - playlistWidth, 0, playlistWidth,
                                     area.height());
        m_playlistPanel->show();
    }

    // 分隔条压在面板左边界上（一半在视频区、一半在面板内）。
    if (m_playlistGrip) {
        m_playlistGrip->setVisible(playlistShown);
        if (playlistShown) {
            constexpr int gripWidth = 7;
            m_playlistGrip->setGeometry(area.width() - playlistWidth - gripWidth / 2, 0,
                                        gripWidth, area.height());
        }
    }

    if (fullscreen)
        m_titleBar->setGeometry(0, 0, area.width(), 52);

    const int overlayWidth = playlistShown ? area.width() - playlistWidth : area.width();
    m_controlBar->setGeometry(0, area.height() - ControlBarHeight, overlayWidth,
                              ControlBarHeight);

    // 图片浮动工具栏：画面底部居中，窗口 / 播放列表布局变化时跟随。
    if (m_imageToolBar) {
        if (m_imageMode) {
            const int barWidth = m_imageToolBar->sizeHint().width();
            const int barX = videoArea.x() + qMax(0, (videoArea.width() - barWidth) / 2);
            const int barY =
                videoArea.y() + qMax(0, videoArea.height() - ImageToolBarHeight - 18);
            m_imageToolBar->setGeometry(barX, barY, barWidth, ImageToolBarHeight);
        } else if (m_imageToolBar->isVisible()) {
            m_imageToolBar->hide();
        }
    }

    // 几何动画期间 Z 序、手柄显隐、光标状态都不会变，每帧重复 raise() 与
    // 状态刷新只会挤占这一帧的预算；动画结束后 finishWindowAnimation 会再
    // 触发一次完整布局把这些补回来。
    const bool animating = m_windowTransition || m_windowAnimTimer;
    if (!animating) {
        if (playlistShown)
            m_playlistPanel->raise();
        if (fullscreen && m_titleBar->isVisible())
            m_titleBar->raise();
        m_controlBar->raise();
        // 图片画布压在视频渲染之上，图片浏览时独占画面。
        if (m_imageView && m_imageView->isVisible())
            m_imageView->raise();
        if (m_imageToolBar && m_imageToolBar->isVisible())
            m_imageToolBar->raise();
        // 字幕位于控制栏之上，避免半透明工具栏遮挡字幕。
        m_subtitleOverlay->raise();
        if (m_adOverlay && m_adOverlay->isVisible())
            m_adOverlay->raise();
    }

    if (m_playlistHandle) {
        // 展开时手柄右边缘紧贴面板左边界；折叠时贴窗口右侧内缘。均垂直居中。
        const int handleWidth = m_playlistHandle->width();
        const int handleX = m_playlistCollapsed
            ? area.width() - handleWidth
            : area.width() - playlistWidth - handleWidth;
        m_playlistHandle->setGeometry(handleX,
                                      (area.height() - m_playlistHandle->height()) / 2,
                                      handleWidth, m_playlistHandle->height());
        if (!animating)
            updatePlaylistHandle();
    }
    // 沉浸式模式下标题栏已隐藏，退出按钮浮在画面右上角。
    if (m_immersiveExitButton) {
        if (m_immersiveMode) {
            constexpr int immersiveMargin = 10;
            const int exitWidth = m_immersiveExitButton->width();
            const int exitHeight = m_immersiveExitButton->height();
            m_immersiveExitButton->setGeometry(videoArea.width() - exitWidth - immersiveMargin,
                                              immersiveMargin, exitWidth, exitHeight);
            m_immersiveExitButton->show();
            if (!animating)
                m_immersiveExitButton->raise();
        } else {
            m_immersiveExitButton->hide();
        }
    }
    // 分隔条与折叠手柄必须压在面板之上，否则面板会挡住拖动区域。
    if (!animating) {
        if (m_playlistGrip && m_playlistGrip->isVisible())
            m_playlistGrip->raise();
        if (m_playlistHandle && m_playlistHandle->isVisible())
            m_playlistHandle->raise();
        m_toast->raise();
    }
    // 折叠 / 隐藏 / 全屏 / 几何变化后，分隔条可能已不在鼠标下方，立即还原光标。
    // 动画期间函数内部会直接返回，不产生额外开销。
    updatePlaylistResizeCursor();
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    // ---------------------------------------------------------------------
    // 全局过滤器（qApp->installEventFilter）会收到应用内所有控件的所有事件。
    // 窗口缩放动画期间 Paint / UpdateRequest / Move / LayoutRequest / Child*
    // / 各子控件 Resize 会成百上千地涌进来，逐个跑完整拖窗与调宽判定很费。
    // 这里只放行真正用到的输入类事件和 m_body 的 Resize。
    // ---------------------------------------------------------------------
    const QEvent::Type type = event->type();
    const bool inputEvent =
        type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease
        || type == QEvent::MouseButtonDblClick || type == QEvent::MouseMove
        || type == QEvent::Enter || type == QEvent::Leave
        || type == QEvent::HoverMove || type == QEvent::WindowActivate
        || type == QEvent::WindowDeactivate || type == QEvent::Wheel
        || type == QEvent::KeyPress;
    const bool bodyResize = watched == m_body && type == QEvent::Resize;
    if (!inputEvent && !bodyResize)
        return QMainWindow::eventFilter(watched, event);

    // HoverMove 是高频事件，只参与分隔条光标反馈，合并后直接放行。
    if (type == QEvent::HoverMove) {
        schedulePlaylistResizeCursorUpdate();
        return QMainWindow::eventFilter(watched, event);
    }

    // ---------------------------------------------------------------------
    // 分隔条光标：Enter / Leave 不依赖 mouseTracking，鼠标进出任何子控件都会
    // 投递，因此用它来驱动光标重算，避免移出调宽区域后左右箭头一直不还原。
    // 同类事件在同一轮事件循环里往往成批出现，合并成一次重算。
    // ---------------------------------------------------------------------
    switch (type) {
    case QEvent::Enter:
    case QEvent::Leave:
    case QEvent::WindowActivate:
    case QEvent::WindowDeactivate:
        schedulePlaylistResizeCursorUpdate();
        break;
    default:
        break;
    }

    // 拖到窗口外松手、或窗口失焦时，MouseButtonRelease 可能不会落到本窗口；
    // 兜底结束调宽，避免 m_playlistResizing 与光标一起卡死。
    if (m_playlistResizing &&
        (event->type() == QEvent::WindowDeactivate ||
         (event->type() == QEvent::MouseButtonRelease &&
          static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton))) {
        const bool release = event->type() == QEvent::MouseButtonRelease;
        endPlaylistResize(true);
        if (release) {
            event->accept();
            return true;
        }
    }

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
    // 播放列表拖动调宽：在面板左边界附近按下即进入调宽，优先于窗口拖动。
    // ---------------------------------------------------------------------
    if (m_body && m_playlistVisible && !m_playlistCollapsed && !isFullscreenState()) {
        auto* widget = qobject_cast<QWidget*>(watched);
        const bool ownWindow = widget && widget->window() == this;
        const bool mouseEvent = event->type() == QEvent::MouseButtonPress
            || event->type() == QEvent::MouseButtonDblClick
            || event->type() == QEvent::MouseMove
            || event->type() == QEvent::MouseButtonRelease;
        if (ownWindow && mouseEvent) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            const QPoint local = m_body->mapFromGlobal(mouse->globalPosition().toPoint());
            const int edge = m_body->width() - clampPlaylistWidth(m_playlistWidth);
            const bool nearEdge = qAbs(local.x() - edge) <= 4;
            auto* grip = static_cast<PlaylistResizeGrip*>(m_playlistGrip);

            if (event->type() == QEvent::MouseButtonPress
                && mouse->button() == Qt::LeftButton && nearEdge) {
                m_playlistResizing = true;
                m_resizeStartGlobalX = mouse->globalPosition().x();
                m_resizeStartWidth = m_playlistWidth;
                if (grip)
                    grip->setActive(true);
                m_body->setCursor(Qt::SplitHCursor);
                m_playlistResizeCursorActive = true;
                event->accept();
                return true;
            }
            if (m_playlistResizing && event->type() == QEvent::MouseMove) {
                const int delta = m_resizeStartGlobalX - mouse->globalPosition().x();
                const int target = clampPlaylistWidth(m_resizeStartWidth + delta);
                if (target != m_playlistWidth) {
                    if (m_playlistAnim) {
                        m_playlistAnim->stop();
                        m_playlistAnim->deleteLater();
                        m_playlistAnim = nullptr;
                    }
                    m_playlistWidth = target;
                    m_playlistPreferredWidth = target;
                    positionOverlays();
                }
                event->accept();
                return true;
            }
            // 松开左键由 eventFilter 开头的兜底统一处理（窗口外松手也能结束）。
            if (event->type() == QEvent::MouseButtonDblClick && nearEdge) {
                // 双击边界恢复默认宽度。
                if (m_playlistAnim) {
                    m_playlistAnim->stop();
                    m_playlistAnim->deleteLater();
                    m_playlistAnim = nullptr;
                }
                m_playlistPreferredWidth = PlaylistWidth;
                m_playlistWidth = clampPlaylistWidth(PlaylistWidth);
                positionOverlays();
                finishPlaylistResize();
                event->accept();
                return true;
            }
            if (event->type() == QEvent::MouseMove && !m_playlistResizing)
                updatePlaylistResizeCursor();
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
            // 分隔条要自己处理拖动，不能被当成「拖动窗口」的区域。
            const bool onPlaylistGrip = widget == m_playlistGrip;
            // 图片画布自己的拖动是平移放大后的图片，不是移动窗口。
            const bool onImageView =
                m_imageView && (widget == m_imageView || m_imageView->isAncestorOf(widget));
            // 图片浮动工具栏上的点击 / 拖动用于按钮操作，不拖窗口。
            const bool onImageToolBar =
                m_imageToolBar
                && (widget == m_imageToolBar || m_imageToolBar->isAncestorOf(widget));
            const bool interactive = qobject_cast<QAbstractButton*>(widget)
                || qobject_cast<QSlider*>(widget) || qobject_cast<QLineEdit*>(widget)
                || onImageView || onImageToolBar;
            dragZone = !inControlBar && !inPlaylist && !onPlaylistGrip && !interactive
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
                    // 先取快照再切状态：过渡期间的 resize 不能覆盖普通几何。
                    const QRect normalBefore = restoreTargetGeometry();
                    m_windowTransition = true;
#ifdef Q_OS_WIN
                    if (nativeMaximized)
                        ShowWindow(reinterpret_cast<HWND>(winId()), SW_RESTORE);
#endif
                    showNormal();
                    m_windowTransition = false;
                    applyWindowState(WindowState::Normal);
                    QRect target = normalBefore;
                    if (target.width() < 320 || target.height() < 240) {
                        if (available.isValid()) {
                            const QSize size(1280, 780);
                            target = QRect(QPoint(cursor.x() - int(relX * size.width()),
                                                  cursor.y() - int(relY * size.height())),
                                           size);
                        } else {
                            target = QRect(0, 0, 1280, 780);
                        }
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
                const Qt::CursorShape shape = cursorForEdges(edges);
                if (shape != m_edgeCursor) {
                    m_edgeCursor = shape;
                    setCursor(shape);
                }
            }
            if (m_controlBar && !m_controlBar->isVisible())
                showControls();
            restartHideTimer();
            break;
        case QEvent::Enter:
            if (watched == m_controlBar || watched == m_titleBar
                || watched == m_imageToolBar)
                m_hideTimer->stop();
            break;
        case QEvent::Leave:
            if (watched == m_controlBar || watched == m_titleBar
                || watched == m_imageToolBar)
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
    QStringList images;
    QString torrent;
    QString archive;
    for (const QUrl& url : event->mimeData()->urls()) {
        if (!url.isLocalFile())
            continue;
        const QFileInfo info(url.toLocalFile());
        if (info.isDir())
            directories << info.absoluteFilePath();
        else if (info.isFile() && info.suffix().compare(QStringLiteral("torrent"),
                                                       Qt::CaseInsensitive) == 0)
            torrent = info.absoluteFilePath();
        else if (info.isFile() && PlaylistManager::isArchiveFile(info.absoluteFilePath()))
            archive = info.absoluteFilePath();
        else if (info.isFile() && PlaylistManager::isImageFile(info.absoluteFilePath()))
            images << info.absoluteFilePath();
        else if (info.isFile() && PlaylistManager::isVideoFile(info.absoluteFilePath()))
            files << info.absoluteFilePath();
    }

    // 拖入种子文件：直接开播。
    if (!torrent.isEmpty()) {
        playTorrent(torrent);
        event->acceptProposedAction();
        return;
    }

    // 拖入压缩包：先展开包内音视频列表。
    if (!archive.isEmpty()) {
        playArchive(archive);
        event->acceptProposedAction();
        return;
    }

    // 只拖入图片：进入图片浏览（不加入视频列表）。
    if (!images.isEmpty() && files.isEmpty() && directories.isEmpty()) {
        browseImages(images, 0);
        event->acceptProposedAction();
        return;
    }

    const int before = m_playlistModel.count();
    for (const QString& directory : directories)
        m_playlistModel.scanDirectory(directory);
    updatePlaylistUi();

    // 只拖入含图片的目录：目录里没有音视频时直接开始浏览图片。
    if (files.isEmpty() && m_playlistModel.count() == before && !directories.isEmpty()) {
        QStringList dirImages;
        for (const QString& directory : directories)
            dirImages << collectImageFiles(directory, true);
        if (!dirImages.isEmpty()) {
            browseImages(dirImages, 0);
            event->acceptProposedAction();
            return;
        }
    }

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
    // 全屏期间与状态切换过渡期间忽略，避免污染进入全屏前记录的状态。
    if (isFullscreenState() || m_windowTransition)
        return;

    const bool qtMaximized = isMaximized() || windowState().testFlag(Qt::WindowMaximized);
    if (qtMaximized || isNativeMaximized()) {
        if (m_windowState != WindowState::Maximized)
            applyWindowState(WindowState::Maximized);
    } else if (m_windowState == WindowState::Maximized) {
        // Qt 和系统都说不是最大化了。全屏 → 最大化的过渡里 Qt 标志会短暂丢失，
        // 这时窗口仍占满可用区域，不能当成用户还原；只有几何真的变小才算还原。
        const QRect available = screen() ? screen()->availableGeometry() : QRect();
        const bool stillFullSize = available.isValid()
            && geometry().width() >= available.width() - 4
            && geometry().height() >= available.height() - 4;
        if (!stillFullSize)
            applyWindowState(WindowState::Normal);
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
    const QColor edgeColor = Theme::background().darker(125);
    const DWORD borderNone = (DWORD(edgeColor.blue()) << 16) | (DWORD(edgeColor.green()) << 8) |
                             DWORD(edgeColor.red()); // 窗口描边跟随窗口底色（COLORREF）
    DwmSetWindowAttribute(hwnd, 34, &borderNone, sizeof(borderNone));
#endif
}
