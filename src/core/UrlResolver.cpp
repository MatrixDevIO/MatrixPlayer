#include "core/UrlResolver.h"

#include "core/StreamServer.h"

#include "core/PlaylistManager.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTimer>
#include <QUrlQuery>

namespace {

const QSet<QString>& mediaExtensions()
{
    static const QSet<QString> extensions = [] {
        QSet<QString> set;
        for (const QString& filter : PlaylistManager::videoFilters())
            set.insert(filter.mid(2));
        set.insert(QStringLiteral("m3u8"));
        set.insert(QStringLiteral("m3u"));
        return set;
    }();
    return extensions;
}

QString urlExtension(const QUrl& url)
{
    return QFileInfo(url.path()).suffix().toLower();
}

QString decodeHtml(QString text)
{
    text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    text.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    text.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    text.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    text.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&#x27;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    return text.simplified();
}

QHash<QString, QString> parseMeta(const QString& html)
{
    static const QRegularExpression tagRe(QStringLiteral("<meta\\b[^>]*>"),
                                         QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression attrRe(
        QStringLiteral("([A-Za-z_:][-A-Za-z0-9_:.]*)\\s*=\\s*(\"([^\"]*)\"|'([^']*)'|([^\\s>]+))"));

    QHash<QString, QString> result;
    auto tags = tagRe.globalMatch(html);
    while (tags.hasNext()) {
        const QString tag = tags.next().captured(0);
        QHash<QString, QString> attrs;
        auto attributes = attrRe.globalMatch(tag);
        while (attributes.hasNext()) {
            const auto match = attributes.next();
            QString value = match.captured(3);
            if (value.isNull())
                value = match.captured(4);
            if (value.isNull())
                value = match.captured(5);
            attrs.insert(match.captured(1).toLower(), value);
        }
        QString key = attrs.value(QStringLiteral("property"));
        if (key.isEmpty())
            key = attrs.value(QStringLiteral("name"));
        if (!key.isEmpty() && attrs.contains(QStringLiteral("content")))
            result.insert(key.toLower(), decodeHtml(attrs.value(QStringLiteral("content"))));
    }
    return result;
}

QString extractTitle(const QString& html)
{
    static const QRegularExpression titleRe(
        QStringLiteral("<title[^>]*>(.*?)</title>"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    const auto match = titleRe.match(html);
    return match.hasMatch() ? decodeHtml(match.captured(1)) : QString();
}

bool looksRestricted(const QString& text)
{
    static const QStringList markers = {
        QStringLiteral("会员专享"),   QStringLiteral("付费观看"),   QStringLiteral("购买后观看"),
        QStringLiteral("登录后观看"), QStringLiteral("登录观看"),   QStringLiteral("需登录"),
        QStringLiteral("仅限会员"),   QStringLiteral("订阅后"),     QStringLiteral("vip"),
        QStringLiteral("premium"),    QStringLiteral("paywall"),    QStringLiteral("drm"),
        QStringLiteral("encrypted"),  QStringLiteral("login required"),
        QStringLiteral("sign in to"), QStringLiteral("subscribe to watch"),
    };
    const QString lower = text.toLower();
    for (const QString& marker : markers) {
        if (lower.contains(marker))
            return true;
    }
    return false;
}

QString hostFallback(const QUrl& url)
{
    return url.host().isEmpty() ? url.toString() : url.host();
}

bool looksLikeLoginUrl(const QUrl& url)
{
    const QString path = url.path().toLower();
    return path.contains(QStringLiteral("login")) ||
           path.contains(QStringLiteral("signin")) ||
           path.contains(QStringLiteral("sign_in")) ||
           path.contains(QStringLiteral("passport"));
}

bool isYouTubeHost(const QString& host)
{
    static const QSet<QString> hosts = {
        QStringLiteral("youtube.com"),
        QStringLiteral("www.youtube.com"),
        QStringLiteral("m.youtube.com"),
        QStringLiteral("music.youtube.com"),
        QStringLiteral("www.youtube-nocookie.com"),
        QStringLiteral("youtu.be"),
        QStringLiteral("www.youtu.be"),
    };
    return hosts.contains(host.toLower());
}

// 只取单个视频 ID；播放列表 / 频道 / 搜索页等不作为“直接播放”入口。
QString youTubeVideoId(const QUrl& url)
{
    const QString host = url.host().toLower();
    const QString path = url.path();
    static const QRegularExpression shortLink(QStringLiteral("^/([A-Za-z0-9_-]{11})/?$"));
    static const QRegularExpression videoPath(
        QStringLiteral("^/(shorts|live|embed|v)/([A-Za-z0-9_-]{11})/?$"));

    if (host == QStringLiteral("youtu.be") || host == QStringLiteral("www.youtu.be")) {
        const auto match = shortLink.match(path);
        return match.hasMatch() ? match.captured(1) : QString();
    }
    if (path.compare(QStringLiteral("/watch"), Qt::CaseInsensitive) == 0) {
        const QUrlQuery query(url.query());
        const QString id = query.queryItemValue(QStringLiteral("v"), QUrl::FullyDecoded);
        static const QRegularExpression validId(QStringLiteral("^[A-Za-z0-9_-]{11}$"));
        return validId.match(id).hasMatch() ? id : QString();
    }
    const auto match = videoPath.match(path);
    return match.hasMatch() ? match.captured(2) : QString();
}

bool isBilibiliHost(const QString& host)
{
    static const QSet<QString> hosts = {
        QStringLiteral("bilibili.com"),
        QStringLiteral("www.bilibili.com"),
        QStringLiteral("m.bilibili.com"),
        QStringLiteral("b23.tv"),
        QStringLiteral("www.b23.tv"),
        QStringLiteral("bili2233.cn"),
        QStringLiteral("bili22.cn"),
    };
    return hosts.contains(host.toLower());
}

// 只接受普通投稿视频（BV / av 号）。番剧、直播、专栏、空间等不作为直接播放入口。
// b23.tv 短链本身不含视频号，返回空，解析时交给 yt-dlp 跟随跳转。
QString bilibiliVideoId(const QUrl& url)
{
    const QString host = url.host().toLower();
    if (host == QStringLiteral("b23.tv") || host == QStringLiteral("www.b23.tv")
        || host.endsWith(QStringLiteral("bili2233.cn"))
        || host.endsWith(QStringLiteral("bili22.cn"))) {
        static const QRegularExpression shortPath(
            QStringLiteral("^/(BV[0-9A-Za-z]{10})/?$"));
        const auto match = shortPath.match(url.path());
        return match.hasMatch() ? match.captured(1) : QString();
    }

    static const QRegularExpression videoPath(
        QStringLiteral("^/video/(BV[0-9A-Za-z]{10}|av\\d+)/?$"),
        QRegularExpression::CaseInsensitiveOption);
    const auto match = videoPath.match(url.path());
    if (!match.hasMatch())
        return QString();
    const QString id = match.captured(1);
    if (id.startsWith(QStringLiteral("av"), Qt::CaseInsensitive))
        return QStringLiteral("av") + id.mid(2);
    return id;
}

bool isIQiyiHost(const QString& host)
{
    static const QSet<QString> hosts = {
        QStringLiteral("iqiyi.com"),     QStringLiteral("www.iqiyi.com"),
        QStringLiteral("m.iqiyi.com"),   QStringLiteral("iq.com"),
        QStringLiteral("www.iq.com"),    QStringLiteral("m.iq.com"),
    };
    return hosts.contains(host.toLower());
}

// 爱奇艺：v_xxx.html（单集）、a_xxx.html（专辑）、iq.com/play/xxx-xxx.html（国际版）。
bool isIQiyiVideoPath(const QString& path)
{
    static const QRegularExpression singleRe(
        QStringLiteral("^/v_[0-9A-Za-z]+\\.html$"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression albumRe(
        QStringLiteral("^/a_[0-9A-Za-z]+\\.html$"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression playRe(
        QStringLiteral("^/play/[0-9A-Za-z-]+\\.html$"),
        QRegularExpression::CaseInsensitiveOption);
    return singleRe.match(path).hasMatch() || albumRe.match(path).hasMatch() ||
           playRe.match(path).hasMatch();
}

bool isTencentHost(const QString& host)
{
    static const QSet<QString> hosts = {
        QStringLiteral("v.qq.com"),      QStringLiteral("www.v.qq.com"),
        QStringLiteral("m.v.qq.com"),    QStringLiteral("film.qq.com"),
    };
    return hosts.contains(host.toLower());
}

// 腾讯视频：/x/cover/<cid>[/<vid>].html（专辑 / 单集）、/x/page/<vid>.html、
// 移动端 /x/m/cover/... 与 /x/m/play?cid=&vid=。
bool isTencentVideoPath(const QString& path)
{
    static const QRegularExpression coverRe(
        QStringLiteral("^/x/(?:m/)?cover/[0-9A-Za-z]+(?:/[0-9A-Za-z]+)?\\.html$"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression pageRe(
        QStringLiteral("^/x/(?:m/)?page/[0-9A-Za-z]+\\.html$"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression playRe(QStringLiteral("^/x/m/play/?$"),
                                           QRegularExpression::CaseInsensitiveOption);
    return coverRe.match(path).hasMatch() || pageRe.match(path).hasMatch() ||
           playRe.match(path).hasMatch();
}

bool isYoukuHost(const QString& host)
{
    static const QSet<QString> hosts = {
        QStringLiteral("youku.com"),     QStringLiteral("www.youku.com"),
        QStringLiteral("v.youku.com"),   QStringLiteral("m.youku.com"),
    };
    return hosts.contains(host.toLower());
}

// 优酷：/v_show/id_xxx.html、/v_nextstage/id_xxx.html、/v_play/... 。
bool isYoukuVideoPath(const QString& path)
{
    static const QRegularExpression showRe(
        QStringLiteral("^/v_(?:show|nextstage)/id_[0-9A-Za-z=]+\\.html$"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression playRe(
        QStringLiteral("^/v_play/[0-9A-Za-z=_]+\\.html$"),
        QRegularExpression::CaseInsensitiveOption);
    return showRe.match(path).hasMatch() || playRe.match(path).hasMatch();
}

// 腾讯专辑页只带 cid（/x/cover/<cid>.html），单集页形如 /x/cover/<cid>/<vid>.html
// 或 /x/page/<vid>.html。专辑页里没有剧集编号，需要额外抓一次页面。
bool isTencentAlbumUrl(const QString& pageUrl)
{
    const QUrl url(pageUrl);
    if (!isTencentHost(url.host()))
        return false;
    static const QRegularExpression albumRe(
        QStringLiteral("^/x/(?:m/)?cover/[0-9A-Za-z]+\\.html$"),
        QRegularExpression::CaseInsensitiveOption);
    return albumRe.match(url.path()).hasMatch();
}

// 新版腾讯专辑页把当前播放的单集编号写在页面数据里（"vid":"xxxx"），
// 首页取到的就是第一集；VIP 剧集也会返回一个可解析的单集编号。
QString tencentVidFromHtml(const QString& html)
{
    static const QRegularExpression vidRe(
        QStringLiteral("\"(?:vid|videoId)\"\\s*:\\s*\"([0-9A-Za-z]{8,16})\""));
    const auto match = vidRe.match(html);
    return match.hasMatch() ? match.captured(1) : QString();
}

// 专辑页地址 → cid：/x/cover/<cid>.html。
QString tencentAlbumId(const QString& pageUrl)
{
    static const QRegularExpression albumRe(
        QStringLiteral("^/x/(?:m/)?cover/([0-9A-Za-z]+)\\.html$"),
        QRegularExpression::CaseInsensitiveOption);
    const auto match = albumRe.match(QUrl(pageUrl).path());
    return match.hasMatch() ? match.captured(1) : QString();
}

// 页面标题形如“【腾讯视频】尚公主”或“两京十五日_第01集_腾讯视频”，
// 去掉平台前缀 / 后缀当兜底标题。
QString tencentPageTitle(const QString& html)
{
    static const QRegularExpression suffixRe(
        QStringLiteral("\\s*[-_|]\\s*(?:腾讯视频|在线观看|高清[^\\n]*)$"));
    QString title = extractTitle(html);
    title.remove(suffixRe);
    title.remove(QStringLiteral("【腾讯视频】"));
    title.remove(QStringLiteral("腾讯视频"));
    return title.trimmed();
}

// 国内平台页面链接统一去掉分享追踪参数，保留业务参数（如腾讯的 cid / vid）。
QString cleanSiteUrl(const QUrl& url)
{
    static const QStringList tracking = {
        QStringLiteral("spm"),          QStringLiteral("from"),
        QStringLiteral("from_source"),  QStringLiteral("share_source"),
        QStringLiteral("share_medium"), QStringLiteral("share_plat"),
        QStringLiteral("share_tag"),    QStringLiteral("share_session_id"),
        QStringLiteral("share_from"),   QStringLiteral("utm_source"),
        QStringLiteral("utm_medium"),   QStringLiteral("utm_campaign"),
        QStringLiteral("ptag"),         QStringLiteral("vfm"),
        QStringLiteral("s"),            QStringLiteral("scm"),
    };

    QUrl cleaned(url);
    cleaned.setFragment(QString());
    QUrlQuery query(cleaned);
    for (const QString& key : tracking)
        query.removeAllQueryItems(key);
    cleaned.setQuery(query);
    return cleaned.toString(QUrl::FullyEncoded);
}

// 缓存文件 / 元数据使用的 id：YouTube 用 11 位视频号，B 站用 BV / av 号。
QString siteCacheId(const QUrl& url)
{
    if (isYouTubeHost(url.host()))
        return youTubeVideoId(url);
    if (isBilibiliHost(url.host())) {
        QString id = bilibiliVideoId(url);
        // 多 P 视频同属一个 BV 号，缓存键必须带上 P，否则各集会互相覆盖。
        if (!id.isEmpty()) {
            const QString part = QUrlQuery(url.query()).queryItemValue(QStringLiteral("p"));
            static const QRegularExpression digitsRe(QStringLiteral("^\\d{1,3}$"));
            if (digitsRe.match(part).hasMatch() && part != QStringLiteral("1"))
                id += QStringLiteral("_p") + part;
        }
        return id;
    }

    const bool domestic = isIQiyiHost(url.host()) || isTencentHost(url.host()) ||
                          isYoukuHost(url.host());
    if (domestic) {
        // 取路径最后一段（v_xxx / vid / id_xxx），清掉扩展名与不安全字符，
        // 这些平台的内容编号在站内唯一，可以直接作为缓存文件名。
        QString key = QFileInfo(url.path()).baseName();
        static const QRegularExpression unsafeChars(QStringLiteral("[^0-9A-Za-z._-]"));
        key.remove(unsafeChars);
        return key;
    }
    return QString();
}

// YouTube 的 googlevideo 直链可以交给 FFmpeg 直连；
// B 站与国内平台的音视频流都带 Referer / UA 防盗链，必须由 yt-dlp 下载合并。
bool siteNeedsDownload(const QString& pageUrl)
{
    return !isYouTubeHost(QUrl(pageUrl).host());
}

// --flat-playlist 返回的分集条目：优先使用完整网页地址，只有编号时按站点拼回页面。
QString episodeEntryUrl(const QString& pageUrl, const QJsonObject& entry)
{
    QString url = entry.value(QStringLiteral("webpage_url")).toString().trimmed();
    if (url.isEmpty())
        url = entry.value(QStringLiteral("url")).toString().trimmed();
    if (url.startsWith(QStringLiteral("http"), Qt::CaseInsensitive))
        return url;

    const QString id = entry.value(QStringLiteral("id")).toString().trimmed();
    const QString host = QUrl(pageUrl).host().toLower();
    if (isYouTubeHost(host)) {
        const QString key = !id.isEmpty() ? id : url;
        return key.isEmpty() ? QString()
                             : QStringLiteral("https://www.youtube.com/watch?v=%1").arg(key);
    }
    if (isBilibiliHost(host)) {
        const QString key = url.startsWith(QStringLiteral("BV")) ||
                                    url.startsWith(QStringLiteral("av"))
                                ? url
                                : id;
        return key.isEmpty() ? QString()
                             : QStringLiteral("https://www.bilibili.com/video/%1").arg(key);
    }
    if (isTencentHost(host) && !id.isEmpty())
        return QStringLiteral("https://v.qq.com/x/page/%1.html").arg(id);
    if (isIQiyiHost(host) && !id.isEmpty())
        return QStringLiteral("https://www.iqiyi.com/%1.html").arg(id);
    if (isYoukuHost(host) && !id.isEmpty())
        return QStringLiteral("https://v.youku.com/v_show/id_%1.html").arg(id);
    return QString();
}

QString findYtDlpExecutable()
{
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList names = {
#ifdef Q_OS_WIN
        QStringLiteral("yt-dlp.exe"),
#endif
        QStringLiteral("yt-dlp"),
    };
    for (const QString& name : names) {
        const QFileInfo file(appDir + QLatin1Char('/') + name);
        if (file.isFile() && file.isExecutable())
            return file.absoluteFilePath();
    }
    return QStandardPaths::findExecutable(QStringLiteral("yt-dlp"));
}

QString findFfmpegExecutable()
{
#ifdef Q_OS_WIN
    const QString bundled = QCoreApplication::applicationDirPath() +
                            QStringLiteral("/ffmpeg.exe");
    if (QFileInfo::exists(bundled))
        return bundled;
#endif
    return QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
}

// 会员 / 登录后才能看的内容，yt-dlp 必须带上浏览器 Cookie 才解析得出来。
// 用户在程序目录放一份 cookies.txt（Netscape 格式）就启用，不放则保持匿名访问。
QString findCookiesFile()
{
    const QFileInfo file(QCoreApplication::applicationDirPath() +
                         QStringLiteral("/cookies.txt"));
    if (!file.isFile() || file.size() < 32)
        return QString();
    QFile probe(file.absoluteFilePath());
    if (!probe.open(QIODevice::ReadOnly))
        return QString();
    const QByteArray head = probe.read(4096);
    probe.close();
    // Netscape 格式必然是 tab 分隔；格式不对宁可不传，免得所有站点一起解析失败。
    if (!head.contains('\t'))
        return QString();
    return file.absoluteFilePath();
}

void appendCookieArgs(QStringList* args)
{
    const QString cookies = findCookiesFile();
    if (cookies.isEmpty())
        return;
    args->append(QStringLiteral("--cookies"));
    args->append(cookies);
}

bool ensureWritableDirectory(const QString& path)
{
    if (path.isEmpty() || !QDir().mkpath(path))
        return false;
    QFile probe(path + QStringLiteral("/.write-test"));
    if (!probe.open(QIODevice::WriteOnly))
        return false;
    probe.close();
    probe.remove();
    return true;
}

// yt-dlp 是 PyInstaller 单文件程序，每次启动都要往 TEMP 解压约 30MB。
// 系统盘写满时解压会失败（PYI-524 / Failed to extract entry），所以：
//   1. 临时目录剩余空间 >= 10GB 时继续用系统临时目录；
//   2. 否则挑剩余空间最大的可写卷，在其根目录下建 MatrixPlayerCache；
//   3. 可用 MATRIXPLAYER_CACHE_DIR 环境变量强制指定。
QString youTubeScratchRoot()
{
    const QString overrideDir = qEnvironmentVariable("MATRIXPLAYER_CACHE_DIR").trimmed();
    if (!overrideDir.isEmpty() && ensureWritableDirectory(overrideDir))
        return QDir::cleanPath(overrideDir);

    const QString temp = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    const QStorageInfo tempInfo(temp);
    constexpr qint64 kMinFreeBytes = 10LL * 1024 * 1024 * 1024; // 10 GB
    if (tempInfo.isValid() && tempInfo.bytesAvailable() >= kMinFreeBytes)
        return temp;

    QStorageInfo best;
    qint64 bestFree = 0;
    for (const QStorageInfo& volume : QStorageInfo::mountedVolumes()) {
        if (!volume.isValid() || !volume.isReady() || volume.isReadOnly())
            continue;
        if (volume.bytesAvailable() <= bestFree)
            continue;
        if (tempInfo.isValid() && volume.rootPath() == tempInfo.rootPath())
            continue;
        best = volume;
        bestFree = volume.bytesAvailable();
    }

    if (best.isValid()) {
        const QString dir = best.rootPath() + QStringLiteral("MatrixPlayerCache");
        if (ensureWritableDirectory(dir))
            return QDir::cleanPath(dir);
    }
    return temp;
}

// 无合流格式的视频需要下载后合并；缓存定期清理，避免无限增长。
// 目录名沿用 YouTube（历史上只支持该站点），B 站缓存也复用同一目录。
QString siteCacheDir()
{
    const QString dir = youTubeScratchRoot() + QStringLiteral("/YouTube");
    QDir().mkpath(dir);

    const QDateTime now = QDateTime::currentDateTime();
    QDirIterator it(dir, QDir::Files);
    while (it.hasNext()) {
        const QFileInfo info(it.next());
        if (info.lastModified().isValid() && info.lastModified().daysTo(now) > 7)
            QFile::remove(info.absoluteFilePath());
    }
    return dir;
}

QString siteProcessTempDir()
{
    const QString dir = youTubeScratchRoot() + QStringLiteral("/yt-dlp-temp");
    QDir().mkpath(dir);
    return dir;
}

void prepareSiteProcess(QProcess* process)
{
    const QString tempDir = QDir::toNativeSeparators(siteProcessTempDir());
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("TEMP"), tempDir);
    env.insert(QStringLiteral("TMP"), tempDir);
    process->setProcessEnvironment(env);
}

// yt-dlp 是 PyInstaller 单文件程序，会再启动一个子进程；只 kill 父进程
// 可能留下子进程继续下载，所以先按进程树结束。
void terminateSiteProcess(QProcess* process)
{
    if (!process || process->state() == QProcess::NotRunning)
        return;
#ifdef Q_OS_WIN
    const qint64 pid = process->processId();
    if (pid > 0) {
        QProcess killer;
        killer.setProcessChannelMode(QProcess::MergedChannels);
        killer.start(QStringLiteral("taskkill"),
                     QStringList{QStringLiteral("/T"), QStringLiteral("/F"),
                                 QStringLiteral("/PID"), QString::number(pid)});
        if (killer.waitForStarted(300))
            killer.waitForFinished(1500);
    }
#endif
    if (process->state() != QProcess::NotRunning) {
        process->kill();
        process->waitForFinished(500);
    }
}

// 无合流格式时要整段下载。默认限制到 480p，避免 4K 视频动辄上 GB；
// 用户可在播放器里切换清晰度（0 = 自动 480p，-1 = 最高画质）。
QString siteFormatSelector(int maxHeight)
{
    if (maxHeight < 0)
        return QStringLiteral("bv*+ba/b");
    int height = maxHeight > 0 ? maxHeight : 480;
    height = qBound(144, height, 2160);
    return QStringLiteral("bv*[height<=%1][ext=mp4][vcodec^=avc1]+ba[ext=m4a]/"
                          "bv*[height<=%1]+ba/b[height<=%1]/b")
        .arg(height);
}

// 把“自动”换算成实际下载高度，便于和缓存里的画质比较。
int effectiveSiteHeight(int maxHeight)
{
    if (maxHeight < 0)
        return 2160;
    return qBound(144, maxHeight > 0 ? maxHeight : 480, 2160);
}

// 读取缓存目录里记录的标题与画质（旧缓存没有画质字段时按 480p 处理）。
void readSiteCacheMeta(const QString& cacheDir, const QString& videoId, QString* title,
                       int* height, bool* complete = nullptr)
{
    if (title)
        title->clear();
    if (height)
        *height = 0;
    if (complete)
        *complete = false;
    QFile metaFile(cacheDir + QLatin1Char('/') + videoId + QStringLiteral(".json"));
    if (!metaFile.open(QIODevice::ReadOnly))
        return;
    const QJsonObject object = QJsonDocument::fromJson(metaFile.readAll()).object();
    if (title) {
        const QString value = object.value(QStringLiteral("title")).toString().trimmed();
        if (!value.isEmpty())
            *title = value;
    }
    if (height)
        *height = object.value(QStringLiteral("height")).toInt(0);
    if (complete)
        *complete = object.value(QStringLiteral("complete")).toBool(false);
}

// yt-dlp 的 --dump-single-json 包含全部格式。这里只挑“音视频合流”的格式，
// 这样 FFmpeg 仍只需打开一个 URL，现有解码 / 音量 / 倍速链路无需改动。
QString pickStreamUrl(const QJsonArray& formats, int maxHeight)
{
    const int heightLimit = maxHeight > 0 ? qBound(144, maxHeight, 2160) : 0;
    QJsonObject best;
    int bestScore = -1;
    for (const QJsonValue& value : formats) {
        if (!value.isObject())
            continue;
        const QJsonObject format = value.toObject();
        const QString url = format.value(QStringLiteral("url")).toString();
        if (!url.startsWith(QStringLiteral("http"), Qt::CaseInsensitive))
            continue;

        const QString video = format.value(QStringLiteral("vcodec")).toString();
        const QString audio = format.value(QStringLiteral("acodec")).toString();
        const bool hasVideo = !video.isEmpty() && video != QStringLiteral("none");
        const bool hasAudio = !audio.isEmpty() && audio != QStringLiteral("none");
        if (!hasVideo || !hasAudio)
            continue;

        const int height = format.value(QStringLiteral("height")).toInt();
        if (heightLimit > 0 && height > heightLimit)
            continue;

        int score = height * 1000 + static_cast<int>(format.value(QStringLiteral("fps")).toDouble());
        if (format.value(QStringLiteral("ext")).toString() == QStringLiteral("mp4"))
            score += 100000;
        if (score > bestScore) {
            bestScore = score;
            best = format;
        }
    }
    return best.value(QStringLiteral("url")).toString();
}

// 腾讯视频等平台的放映格式是“音视频合流”的 HLS，yt-dlp 解析不出 vcodec/acodec，
// 所以 pickStreamUrl 会把它全部跳过。这类地址可以交给 FFmpeg 直连播放：
// 不需要下载合并，秒开并且能拖动。
QString pickHlsUrl(const QJsonArray& formats, int maxHeight)
{
    const int heightLimit = maxHeight > 0 ? qBound(144, maxHeight, 2160) : 0;
    QString best;
    int bestHeight = -1;
    QString fallback;
    int fallbackHeight = 99999;
    for (const QJsonValue& value : formats) {
        if (!value.isObject())
            continue;
        const QJsonObject format = value.toObject();
        const QString url = format.value(QStringLiteral("url")).toString();
        if (!url.startsWith(QStringLiteral("http"), Qt::CaseInsensitive))
            continue;

        const QString protocol = format.value(QStringLiteral("protocol")).toString();
        const bool hls = protocol.contains(QStringLiteral("m3u8"), Qt::CaseInsensitive) ||
                         url.contains(QStringLiteral(".m3u8"), Qt::CaseInsensitive) ||
                         format.value(QStringLiteral("ext")).toString() == QStringLiteral("m3u8");
        if (!hls)
            continue;

        // 部分格式不带 height，按 360p 保守参与比较。
        int height = format.value(QStringLiteral("height")).toInt();
        if (height <= 0)
            height = 360;

        if (heightLimit > 0 && height > heightLimit) {
            // 记下超出限制的最低画质，没有合适档位时兜底用它。
            if (height < fallbackHeight) {
                fallbackHeight = height;
                fallback = url;
            }
            continue;
        }
        if (height > bestHeight) {
            bestHeight = height;
            best = url;
        }
    }
    return !best.isEmpty() ? best : fallback;
}

bool looksRestrictedError(const QString& message)
{
    static const QStringList markers = {
        QStringLiteral("sign in"),          QStringLiteral("login"),
        QStringLiteral("private video"),    QStringLiteral("video unavailable"),
        QStringLiteral("members-only"),     QStringLiteral("premium"),
        QStringLiteral("subscribe"),        QStringLiteral("captcha"),
        QStringLiteral("bot"),              QStringLiteral("age-restricted"),
        QStringLiteral("age confirmation"), QStringLiteral("not available in"),
        QStringLiteral("requires authentication"),
        QStringLiteral("drm"),              QStringLiteral("会员"),
        QStringLiteral("付费"),             QStringLiteral("购买"),
        QStringLiteral("登录"),             QStringLiteral("版权"),
        QStringLiteral("vip"),              QStringLiteral("需要订阅"),
    };
    const QString lower = message.toLower();
    for (const QString& marker : markers) {
        if (lower.contains(marker))
            return true;
    }
    return false;
}

QString shortErrorMessage(const QString& message, int exitCode)
{
    const QStringList lines = message.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    QString detail = lines.isEmpty() ? QString() : lines.last().trimmed();
    if (detail.contains(QStringLiteral("PYI-")) ||
        detail.contains(QStringLiteral("Failed to extract")) ||
        detail.contains(QStringLiteral("decompression resulted"))) {
        return QStringLiteral("yt-dlp 解压失败：临时目录空间不足或被安全软件拦截");
    }
    if (detail.size() > 160)
        detail = detail.left(160) + QStringLiteral("…");
    if (detail.isEmpty())
        return QStringLiteral("视频解析失败（退出码 %1）").arg(exitCode);
    return QStringLiteral("视频解析失败：%1").arg(detail);
}

// 解析失败（还没拿到播放地址）时的说明。
QString siteFailureMessage(const QString& pageUrl)
{
    const QString host = QUrl(pageUrl).host().toLower();
    if (host.endsWith(QStringLiteral("iqiyi.com")) || host.endsWith(QStringLiteral("iq.com"))) {
        return QStringLiteral("爱奇艺暂时无法直接播放：官网播放页已改为动态渲染，"
                              "拿不到播放地址。请先在爱奇艺网页或客户端观看。");
    }
    if (host.endsWith(QStringLiteral("youku.com"))) {
        return QStringLiteral("优酷暂时无法直接播放：平台要求账号鉴权，"
                              "匿名请求会被拒绝。请先在优酷网页或客户端观看。");
    }
    if (host.endsWith(QStringLiteral("qq.com"))) {
        return QStringLiteral("腾讯视频没有返回可播放的地址："
                              "该视频可能需要会员、已下架或仅限客户端观看。");
    }
    return QString();
}

// 明确拿到“需要会员 / 登录”这类结果时的说明。统一以“该内容需在原平台观看”开头，
// 播放页据此把这些内容标红；后面再补一句具体原因，用户才知道该怎么办。
QString restrictedNotice(const QString& pageUrl)
{
    const QString host = QUrl(pageUrl).host().toLower();
    if (host.endsWith(QStringLiteral("qq.com"))) {
        return QStringLiteral("该内容需在原平台观看：这是腾讯视频的会员 / 付费剧集，"
                              "第三方播放器拿不到会员线路，请登录腾讯视频观看；"
                              "免费剧集可以直接播放。");
    }
    if (host.endsWith(QStringLiteral("iqiyi.com")) || host.endsWith(QStringLiteral("iq.com"))) {
        return QStringLiteral("该内容需在原平台观看：爱奇艺已限制第三方解析，"
                              "播放地址只能从官方页面获取。");
    }
    if (host.endsWith(QStringLiteral("youku.com"))) {
        return QStringLiteral("该内容需在原平台观看：优酷要求账号鉴权，"
                              "匿名请求会被拒绝。");
    }
    return QStringLiteral("该内容需在原平台观看");
}

QNetworkRequest makeRequest(const QUrl& url)
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
                                     "MatrixPlayer/1.0.1"));
    request.setRawHeader("Accept",
                         "text/html,application/xhtml+xml,application/vnd.apple.mpegurl,"
                         "video/*,*/*;q=0.8");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(12000);
    return request;
}

} // namespace

UrlResolver::UrlResolver(QObject* parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
    , m_streamServer(new StreamServer(this))
{
}

UrlResolver::~UrlResolver()
{
    cancel();
    stopStream();
    if (m_titleProcess) {
        QProcess* process = m_titleProcess;
        m_titleProcess = nullptr;
        process->disconnect(this);
        terminateSiteProcess(process);
        process->deleteLater();
    }
    if (m_episodeProcess) {
        QProcess* process = m_episodeProcess;
        m_episodeProcess = nullptr;
        process->disconnect(this);
        terminateSiteProcess(process);
        process->deleteLater();
    }
}

QString UrlResolver::normalizedUrl(const QString& text)
{
    QString trimmed = text.trimmed();
    if (trimmed.size() >= 2 &&
        ((trimmed.startsWith(QLatin1Char('<')) && trimmed.endsWith(QLatin1Char('>'))) ||
         (trimmed.startsWith(QLatin1Char('"')) && trimmed.endsWith(QLatin1Char('"'))))) {
        trimmed = trimmed.mid(1, trimmed.size() - 2).trimmed();
    }
    if (trimmed.isEmpty())
        return QString();

    QUrl url(trimmed);
    if (!url.isValid() || url.scheme().isEmpty()) {
        if (trimmed.contains(QLatin1Char(' ')) || !trimmed.contains(QLatin1Char('.')))
            return QString();
        url = QUrl(QStringLiteral("https://") + trimmed);
    }
    if (!url.isValid() || url.host().isEmpty())
        return QString();

    const QString scheme = url.scheme().toLower();
    if (scheme != QStringLiteral("http") && scheme != QStringLiteral("https") &&
        scheme != QStringLiteral("rtsp") && scheme != QStringLiteral("rtsps") &&
        scheme != QStringLiteral("rtmp") && scheme != QStringLiteral("mms"))
        return QString();
    return url.toString();
}

QString UrlResolver::youTubePageUrl(const QString& text)
{
    const QString normalized = normalizedUrl(text);
    if (normalized.isEmpty())
        return QString();
    const QUrl url(normalized);
    if (!isYouTubeHost(url.host()))
        return QString();
    const QString id = youTubeVideoId(url);
    if (id.isEmpty())
        return QString();
    return QStringLiteral("https://www.youtube.com/watch?v=%1").arg(id);
}

bool UrlResolver::isYouTubeUrl(const QString& text)
{
    return !youTubePageUrl(text).isEmpty();
}

QString UrlResolver::bilibiliPageUrl(const QString& text)
{
    const QString normalized = normalizedUrl(text);
    if (normalized.isEmpty())
        return QString();
    const QUrl url(normalized);
    if (!isBilibiliHost(url.host()))
        return QString();

    const QString id = bilibiliVideoId(url);
    if (id.isEmpty()) {
        // b23.tv 短链：保留原样，解析播放时由 yt-dlp 跟随 302 跳转。
        const QString host = url.host().toLower();
        if (host == QStringLiteral("b23.tv") || host == QStringLiteral("www.b23.tv")
            || host.endsWith(QStringLiteral("bili2233.cn"))
            || host.endsWith(QStringLiteral("bili22.cn")))
            return normalized;
        return QString();
    }

    QString page = QStringLiteral("https://www.bilibili.com/video/") + id;
    // 多 P 视频保留分 P，避免第 2 P 播放成第 1 P。
    const QUrlQuery query(url.query());
    const QString part = query.queryItemValue(QStringLiteral("p"));
    static const QRegularExpression digitsRe(QStringLiteral("^\\d{1,3}$"));
    if (digitsRe.match(part).hasMatch() && part != QStringLiteral("1"))
        page += QStringLiteral("?p=") + part;
    return page;
}

bool UrlResolver::isBilibiliUrl(const QString& text)
{
    return !bilibiliPageUrl(text).isEmpty();
}

QString UrlResolver::iqiyiPageUrl(const QString& text)
{
    const QString normalized = normalizedUrl(text);
    if (normalized.isEmpty())
        return QString();
    const QUrl url(normalized);
    if (!isIQiyiHost(url.host()) || !isIQiyiVideoPath(url.path()))
        return QString();

    QString host = url.host().toLower();
    if (host.startsWith(QStringLiteral("m.")))
        host = host.mid(2);
    if (host.startsWith(QStringLiteral("www.")))
        host = host.mid(4);
    // 国际版 iq.com 的播放页路径形如 /play/xxx-xxx.html，需要保留 iq.com。
    const QString base = host.endsWith(QStringLiteral("iq.com"))
                             ? QStringLiteral("https://www.iq.com")
                             : QStringLiteral("https://www.iqiyi.com");
    QUrl cleaned(base + url.path());
    return cleanSiteUrl(cleaned);
}

bool UrlResolver::isIQiyiUrl(const QString& text)
{
    return !iqiyiPageUrl(text).isEmpty();
}

QString UrlResolver::tencentPageUrl(const QString& text)
{
    const QString normalized = normalizedUrl(text);
    if (normalized.isEmpty())
        return QString();
    const QUrl url(normalized);
    if (!isTencentHost(url.host()))
        return QString();

    const QString path = url.path();
    if (!isTencentVideoPath(path))
        return QString();

    QString resolvedPath = path;
    if (path.compare(QStringLiteral("/x/m/play"), Qt::CaseInsensitive) == 0 ||
        path.compare(QStringLiteral("/x/m/play/"), Qt::CaseInsensitive) == 0) {
        // 移动端播放页把剧集与单集编号放在查询参数里，转成桌面版路径。
        const QUrlQuery query(url.query());
        const QString cid = query.queryItemValue(QStringLiteral("cid"));
        const QString vid = query.queryItemValue(QStringLiteral("vid"));
        if (!cid.isEmpty() && !vid.isEmpty())
            resolvedPath = QStringLiteral("/x/cover/%1/%2.html").arg(cid, vid);
        else if (!cid.isEmpty())
            resolvedPath = QStringLiteral("/x/cover/%1.html").arg(cid);
        else if (!vid.isEmpty())
            resolvedPath = QStringLiteral("/x/page/%1.html").arg(vid);
        else
            return QString();
    } else if (path.startsWith(QStringLiteral("/x/m/page/"), Qt::CaseInsensitive)) {
        resolvedPath = QStringLiteral("/x/page/") + path.mid(11);
    }
    return cleanSiteUrl(QUrl(QStringLiteral("https://v.qq.com") + resolvedPath));
}

bool UrlResolver::isTencentUrl(const QString& text)
{
    return !tencentPageUrl(text).isEmpty();
}

QString UrlResolver::youkuPageUrl(const QString& text)
{
    const QString normalized = normalizedUrl(text);
    if (normalized.isEmpty())
        return QString();
    const QUrl url(normalized);
    if (!isYoukuHost(url.host()) || !isYoukuVideoPath(url.path()))
        return QString();
    // 统一到桌面版 /v_show/ 路径，剧集与单集都走同一个页面。
    QString path = url.path();
    path.replace(QStringLiteral("/v_nextstage/"), QStringLiteral("/v_show/"),
                 Qt::CaseInsensitive);
    return cleanSiteUrl(QUrl(QStringLiteral("https://v.youku.com") + path));
}

bool UrlResolver::isYoukuUrl(const QString& text)
{
    return !youkuPageUrl(text).isEmpty();
}

bool UrlResolver::isSupportedSiteUrl(const QString& text)
{
    return !sitePageUrl(text).isEmpty();
}

QString UrlResolver::sitePageUrl(const QString& text)
{
    if (isYouTubeUrl(text))
        return youTubePageUrl(text);
    if (isBilibiliUrl(text))
        return bilibiliPageUrl(text);
    if (isIQiyiUrl(text))
        return iqiyiPageUrl(text);
    if (isTencentUrl(text))
        return tencentPageUrl(text);
    if (isYoukuUrl(text))
        return youkuPageUrl(text);
    return QString();
}

QString UrlResolver::siteName(const QString& text)
{
    if (isYouTubeUrl(text))
        return QStringLiteral("YouTube");
    if (isBilibiliUrl(text))
        return QStringLiteral("B站");
    if (isIQiyiUrl(text))
        return QStringLiteral("爱奇艺");
    if (isTencentUrl(text))
        return QStringLiteral("腾讯视频");
    if (isYoukuUrl(text))
        return QStringLiteral("优酷");
    return QString();
}

UrlResolver::Kind UrlResolver::classify(const QString& text)
{
    const QString normalized = normalizedUrl(text);
    if (normalized.isEmpty())
        return Kind::Invalid;
    if (youTubePageUrl(normalized) != QString())
        return Kind::YouTube;
    if (bilibiliPageUrl(normalized) != QString())
        return Kind::Bilibili;
    if (iqiyiPageUrl(normalized) != QString())
        return Kind::IQiyi;
    if (tencentPageUrl(normalized) != QString())
        return Kind::Tencent;
    if (youkuPageUrl(normalized) != QString())
        return Kind::Youku;

    const QUrl url(normalized);
    const QString scheme = url.scheme().toLower();
    if (scheme != QStringLiteral("http") && scheme != QStringLiteral("https"))
        return Kind::DirectMedia; // rtsp / rtmp 等交给 FFmpeg

    const QString extension = urlExtension(url);
    if (extension == QStringLiteral("m3u8") || extension == QStringLiteral("m3u"))
        return Kind::Hls;
    if (mediaExtensions().contains(extension))
        return Kind::DirectMedia;
    return Kind::Page;
}

bool UrlResolver::isClipboardCandidate(const QString& text)
{
    const Kind kind = classify(text);
    if (kind == Kind::Page || kind == Kind::Invalid)
        return false;
    const QUrl url(normalizedUrl(text));
    if (url.scheme().compare(QStringLiteral("rtsp"), Qt::CaseInsensitive) == 0 ||
        url.scheme().compare(QStringLiteral("rtmp"), Qt::CaseInsensitive) == 0 ||
        url.scheme().compare(QStringLiteral("mms"), Qt::CaseInsensitive) == 0)
        return false;
    return url.scheme().compare(QStringLiteral("http"), Qt::CaseInsensitive) == 0 ||
           url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0;
}

void UrlResolver::fetchPage(const QString& text)
{
    cancel();
    // 换一个视频来播放了，上一次的边下边播没有继续的必要。
    stopStream();
    m_preview = PagePreview{};
    m_html.clear();
    // 腾讯专辑页的临时状态只对本次请求有效。
    m_tencentAlbumUrl.clear();
    m_tencentAlbumTitle.clear();
    m_tencentOriginalUrl.clear();

    const QString normalized = normalizedUrl(text);
    if (normalized.isEmpty()) {
        emit failed(QStringLiteral("无法识别的链接"));
        return;
    }

    const QString pageUrl = sitePageUrl(normalized);
    if (!pageUrl.isEmpty()) {
        resolveSite(pageUrl);
        return;
    }

    m_preview.requestedUrl = normalized;
    m_preview.finalUrl = normalized;

    QNetworkReply* reply = m_network->get(makeRequest(QUrl(normalized)));
    m_pageReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply] { handlePageReply(reply); });
}

void UrlResolver::cancel()
{
    if (m_pageReply) {
        m_pageReply->disconnect(this);
        m_pageReply->abort();
        m_pageReply->deleteLater();
        m_pageReply = nullptr;
    }
    if (m_coverReply) {
        m_coverReply->disconnect(this);
        m_coverReply->abort();
        m_coverReply->deleteLater();
        m_coverReply = nullptr;
    }
    if (m_tencentReply) {
        m_tencentReply->disconnect(this);
        m_tencentReply->abort();
        m_tencentReply->deleteLater();
        m_tencentReply = nullptr;
    }
    if (m_siteTimer) {
        m_siteTimer->stop();
        m_siteTimer->deleteLater();
        m_siteTimer = nullptr;
    }
    if (m_siteProcess) {
        QProcess* process = m_siteProcess;
        m_siteProcess = nullptr;
        process->disconnect(this);
        terminateSiteProcess(process);
        process->deleteLater();
    }
    // 保留 .part 文件，下次播放同一视频时 yt-dlp 可以断点续传。
    m_sitePageUrl.clear();
    m_siteVideoId.clear();
    m_siteDownloadPath.clear();
    m_lastDownloadPercent = -1;
    m_siteDownloading = false;
    m_siteTimedOut = false;
}

// 边下边播任务独立于解析流程：解析下一个链接时不必连带杀掉正在播放的流，
// 只有切换视频（fetchPage / playIndex）时才主动停掉，避免白占带宽。
void UrlResolver::stopStream()
{
    if (m_streamTimer) {
        m_streamTimer->stop();
        m_streamTimer->deleteLater();
        m_streamTimer = nullptr;
    }
    if (m_streamProcess) {
        QProcess* process = m_streamProcess;
        m_streamProcess = nullptr;
        process->disconnect(this);
        terminateSiteProcess(process);
        process->deleteLater();
    }
    if (m_streamServer)
        m_streamServer->abort();

    // 没下完的部分没有播放价值，直接删掉，避免下次误判为完整缓存。
    if (!m_streamPath.isEmpty() && QFileInfo::exists(m_streamPath))
        QFile::remove(m_streamPath);

    m_streamPartPath.clear();
    m_streamPath.clear();
    m_streamErrorBuffer.clear();
    m_streamPageUrl.clear();
    m_streamTitle.clear();
    m_streamDurationMs = 0;
    m_streamBytes = 0;
    m_streamTotalBytes = 0;
    m_streamLastReportedMb = -1;
    m_streamReadyEmitted = false;
}

void UrlResolver::setMaxHeight(int height)
{
    m_maxHeight = height;
}

// 分集探测：--flat-playlist 只取列表结构（不解析每集格式），几秒内返回。
// 单集视频同样会返回一条记录，调用方据此直接进入播放解析。
void UrlResolver::fetchEpisodes(const QString& text)
{
    const QString pageUrl = sitePageUrl(text);
    if (pageUrl.isEmpty()) {
        emit episodesReady(QString(), QString(), QList<Episode>{});
        return;
    }

    // 腾讯专辑页已经列不出剧集（yt-dlp 的 vqq:series 拿不到条目），
    // 直接进单集解析，省掉一次必然失败的探测。
    if (isTencentAlbumUrl(pageUrl)) {
        emit episodesReady(pageUrl, QString(), QList<Episode>{});
        return;
    }

    if (m_episodeProcess) {
        QProcess* previous = m_episodeProcess;
        m_episodeProcess = nullptr;
        previous->disconnect(this);
        terminateSiteProcess(previous);
        previous->deleteLater();
    }
    if (m_episodeTimer) {
        m_episodeTimer->stop();
        m_episodeTimer->deleteLater();
        m_episodeTimer = nullptr;
    }

    const QString program = findYtDlpExecutable();
    if (program.isEmpty()) {
        emit episodesReady(pageUrl, QString(), QList<Episode>{});
        return;
    }

    m_episodePageUrl = pageUrl;
    m_episodeTimedOut = false;

    auto* process = new QProcess(this);
    m_episodeProcess = process;
    process->setProcessChannelMode(QProcess::SeparateChannels);
    prepareSiteProcess(process);

    connect(process, &QProcess::errorOccurred, this,
            [this, process](QProcess::ProcessError error) {
                if (process != m_episodeProcess || error != QProcess::FailedToStart)
                    return;
                m_episodeProcess = nullptr;
                if (m_episodeTimer) {
                    m_episodeTimer->stop();
                    m_episodeTimer->deleteLater();
                    m_episodeTimer = nullptr;
                }
                const QString pageUrl = m_episodePageUrl;
                m_episodePageUrl.clear();
                process->deleteLater();
                emit episodesReady(pageUrl, QString(), QList<Episode>{});
            });
    connect(process, &QProcess::finished, this,
            [this, process](int, QProcess::ExitStatus) {
                if (process == m_episodeProcess)
                    handleEpisodesFinished(process);
            });

    m_episodeTimer = new QTimer(this);
    m_episodeTimer->setSingleShot(true);
    connect(m_episodeTimer, &QTimer::timeout, this, [this] {
        if (!m_episodeProcess)
            return;
        m_episodeTimedOut = true;
        terminateSiteProcess(m_episodeProcess);
    });
    m_episodeTimer->start(25000);

    QStringList episodeArgs{
        QStringLiteral("--flat-playlist"),
        QStringLiteral("--dump-single-json"),
        QStringLiteral("--no-warnings"),
        QStringLiteral("--socket-timeout"), QStringLiteral("15"),
        QStringLiteral("--retries"), QStringLiteral("1"),
        pageUrl,
    };
    appendCookieArgs(&episodeArgs);
    process->start(program, episodeArgs);
}

void UrlResolver::handleEpisodesFinished(QProcess* process)
{
    m_episodeProcess = nullptr;
    if (m_episodeTimer) {
        m_episodeTimer->stop();
        m_episodeTimer->deleteLater();
        m_episodeTimer = nullptr;
    }

    const QByteArray output = process->readAllStandardOutput();
    const QString pageUrl = m_episodePageUrl;
    const bool timedOut = m_episodeTimedOut;
    const bool ok = !timedOut && process->exitStatus() == QProcess::NormalExit &&
                    process->exitCode() == 0;
    m_episodePageUrl.clear();
    m_episodeTimedOut = false;
    process->deleteLater();

    QList<Episode> episodes;
    QString title;
    if (ok) {
        const QJsonObject info = QJsonDocument::fromJson(output).object();
        title = info.value(QStringLiteral("title")).toString().trimmed();
        const QJsonArray entries = info.value(QStringLiteral("entries")).toArray();
        if (!entries.isEmpty()) {
            int number = 0;
            for (const QJsonValue& value : entries) {
                if (number >= 500)
                    break;
                if (!value.isObject())
                    continue;
                const QJsonObject entry = value.toObject();
                // 多层播放列表（如合集里的分集）展开一层。
                if (entry.contains(QStringLiteral("entries"))) {
                    for (const QJsonValue& nested :
                         entry.value(QStringLiteral("entries")).toArray()) {
                        if (number >= 500)
                            break;
                        if (!nested.isObject())
                            continue;
                        const QJsonObject item = nested.toObject();
                        const QString url = episodeEntryUrl(pageUrl, item);
                        if (url.isEmpty())
                            continue;
                        Episode episode;
                        episode.number = ++number;
                        episode.title = item.value(QStringLiteral("title")).toString().trimmed();
                        episode.url = url;
                        episodes.append(episode);
                    }
                    continue;
                }
                const QString url = episodeEntryUrl(pageUrl, entry);
                if (url.isEmpty())
                    continue;
                Episode episode;
                episode.number = ++number;
                episode.title = entry.value(QStringLiteral("title")).toString().trimmed();
                episode.url = url;
                episodes.append(episode);
            }
        }
        if (episodes.isEmpty()) {
            Episode episode;
            episode.number = 1;
            episode.title = info.value(QStringLiteral("title")).toString().trimmed();
            episode.url = pageUrl;
            episodes.append(episode);
        }
    }
    emit episodesReady(pageUrl, title, episodes);
}

void UrlResolver::fetchSiteTitle(const QString& text)
{
    const QString pageUrl = sitePageUrl(text);
    if (pageUrl.isEmpty())
        return;

    // 缓存里已经记录过标题就直接用，避免每次都启动 yt-dlp。
    const QString videoId = siteCacheId(QUrl(pageUrl));
    if (!videoId.isEmpty()) {
        QString title;
        readSiteCacheMeta(siteCacheDir(), videoId, &title, nullptr);
        if (!title.isEmpty()) {
            emit siteTitleReady(pageUrl, title);
            return;
        }
    }

    if (m_titleQueue.contains(pageUrl))
        return;
    if (m_titleProcess && m_titlePageUrl == pageUrl)
        return;
    m_titleQueue.append(pageUrl);
    startNextTitleFetch();
}

void UrlResolver::startNextTitleFetch()
{
    if (m_titleProcess || m_titleQueue.isEmpty())
        return;

    const QString program = findYtDlpExecutable();
    if (program.isEmpty()) {
        m_titleQueue.clear();
        return; // 真正播放时会给出缺少依赖的提示
    }

    const QString pageUrl = m_titleQueue.takeFirst();
    m_titlePageUrl = pageUrl;
    m_titleTimedOut = false;

    auto* process = new QProcess(this);
    m_titleProcess = process;
    process->setProcessChannelMode(QProcess::SeparateChannels);
    prepareSiteProcess(process);

    connect(process, &QProcess::errorOccurred, this,
            [this, process](QProcess::ProcessError error) {
                if (process != m_titleProcess || error != QProcess::FailedToStart)
                    return;
                m_titleProcess = nullptr;
                if (m_titleTimer) {
                    m_titleTimer->stop();
                    m_titleTimer->deleteLater();
                    m_titleTimer = nullptr;
                }
                m_titlePageUrl.clear();
                process->deleteLater();
                startNextTitleFetch();
            });
    connect(process, &QProcess::finished, this,
            [this, process](int, QProcess::ExitStatus) {
                if (process == m_titleProcess)
                    handleTitleProcessFinished(process);
            });

    m_titleTimer = new QTimer(this);
    m_titleTimer->setSingleShot(true);
    connect(m_titleTimer, &QTimer::timeout, this, [this] {
        if (!m_titleProcess)
            return;
        m_titleTimedOut = true;
        terminateSiteProcess(m_titleProcess);
    });
    m_titleTimer->start(45000);

    QStringList titleArgs{
        QStringLiteral("--no-playlist"),
        QStringLiteral("--skip-download"),
        QStringLiteral("--dump-single-json"),
        QStringLiteral("--no-warnings"),
        QStringLiteral("--socket-timeout"), QStringLiteral("15"),
        QStringLiteral("--retries"), QStringLiteral("1"),
        pageUrl,
    };
    appendCookieArgs(&titleArgs);
    process->start(program, titleArgs);
}

void UrlResolver::handleTitleProcessFinished(QProcess* process)
{
    m_titleProcess = nullptr;
    if (m_titleTimer) {
        m_titleTimer->stop();
        m_titleTimer->deleteLater();
        m_titleTimer = nullptr;
    }

    const QByteArray output = process->readAllStandardOutput();
    const QString pageUrl = m_titlePageUrl;
    const bool timedOut = m_titleTimedOut;
    const bool ok = !timedOut && process->exitStatus() == QProcess::NormalExit &&
                    process->exitCode() == 0;
    m_titlePageUrl.clear();
    m_titleTimedOut = false;
    process->deleteLater();

    if (ok) {
        const QJsonObject info = QJsonDocument::fromJson(output).object();
        const QString title = info.value(QStringLiteral("title")).toString().trimmed();
        if (!title.isEmpty()) {
            // 顺手写入缓存元数据，后续添加 / 离线播放可直接显示标题。
            const QString videoId = siteCacheId(QUrl(pageUrl));
            if (!videoId.isEmpty()) {
                const QString metaPath =
                    siteCacheDir() + QLatin1Char('/') + videoId + QStringLiteral(".json");
                QJsonObject meta;
                QFile existing(metaPath);
                if (existing.open(QIODevice::ReadOnly)) {
                    meta = QJsonDocument::fromJson(existing.readAll()).object();
                    existing.close();
                }
                meta.insert(QStringLiteral("title"), title);
                QFile metaFile(metaPath);
                if (metaFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
                    metaFile.write(QJsonDocument(meta).toJson(QJsonDocument::Compact));
            }
            emit siteTitleReady(pageUrl, title);
        }
    }
    startNextTitleFetch();
}

void UrlResolver::resolveSite(const QString& pageUrl)
{
    cancel();
    m_preview = PagePreview{};
    m_html.clear();
    m_preview.requestedUrl = pageUrl;
    m_preview.finalUrl = pageUrl;
    m_sitePageUrl = pageUrl;

    // 腾讯专辑页只有 cid，yt-dlp 的 vqq:series 已经解析不出条目：
    // 先抓一次页面取出第一集的 vid，再按单集 /x/page/<vid>.html 解析。
    if (isTencentAlbumUrl(pageUrl)) {
        resolveTencentAlbum(pageUrl);
        return;
    }

    // 已合并过的视频直接播放本地缓存，即使原站点暂时不可达也能看。
    const QString cachedId = siteCacheId(QUrl(pageUrl));
    if (!cachedId.isEmpty()) {
        const QString cacheDir = siteCacheDir();
        const QString cachedFile =
            cacheDir + QLatin1Char('/') + cachedId + QStringLiteral(".mkv");
        if (QFileInfo::exists(cachedFile) && QFileInfo(cachedFile).size() > 0) {
            QString title;
            int cachedHeight = 0;
            bool complete = false;
            readSiteCacheMeta(cacheDir, cachedId, &title, &cachedHeight, &complete);
            if (cachedHeight <= 0)
                cachedHeight = 480; // 旧缓存没有画质记录，按默认画质处理
            // 只有下载完整的文件才能直接播放；上次中断留下的半成品要重下。
            // 请求的画质不高于缓存时才复用；要更高画质就重新下载并覆盖。
            if (complete && effectiveSiteHeight(m_maxHeight) <= cachedHeight) {
                if (title.isEmpty())
                    title = QStringLiteral("%1 视频").arg(siteName(pageUrl));
                m_preview.title = title;
                m_preview.finalUrl = cachedFile;
                m_preview.isMedia = true;
                m_sitePageUrl.clear();
                finish();
                return;
            }
        }
    }

    const QString program = findYtDlpExecutable();
    if (program.isEmpty()) {
        m_sitePageUrl.clear();
        emit failed(QStringLiteral("未找到 yt-dlp，请确认安装包完整"));
        return;
    }

    m_siteTimedOut = false;
    auto* process = new QProcess(this);
    m_siteProcess = process;
    process->setProcessChannelMode(QProcess::SeparateChannels);
    prepareSiteProcess(process);

    connect(process, &QProcess::errorOccurred, this,
            [this, process](QProcess::ProcessError error) {
                if (process != m_siteProcess || error != QProcess::FailedToStart)
                    return;
                m_siteProcess = nullptr;
                if (m_siteTimer) {
                    m_siteTimer->stop();
                    m_siteTimer->deleteLater();
                    m_siteTimer = nullptr;
                }
                m_sitePageUrl.clear();
                m_siteVideoId.clear();
                m_siteDownloadPath.clear();
                m_siteDownloading = false;
                process->deleteLater();
                emit failed(QStringLiteral("无法启动 yt-dlp，请检查安装包"));
            });
    connect(process, &QProcess::finished, this,
            [this, process](int, QProcess::ExitStatus) {
                if (process == m_siteProcess)
                    handleSiteInfoFinished(process);
            });

    m_siteTimer = new QTimer(this);
    m_siteTimer->setSingleShot(true);
    connect(m_siteTimer, &QTimer::timeout, this, [this] {
        if (!m_siteProcess)
            return;
        m_siteTimedOut = true;
        terminateSiteProcess(m_siteProcess);
    });
    m_siteTimer->start(30000);

    // 只解析视频信息，不下载文件、不展开播放列表；有 cookies.txt 时带上，
    // 会员 / 需登录的内容才解析得出来。
    QStringList infoArgs{
        QStringLiteral("--no-playlist"),
        QStringLiteral("--skip-download"),
        QStringLiteral("--dump-single-json"),
        QStringLiteral("--no-warnings"),
        QStringLiteral("--socket-timeout"), QStringLiteral("15"),
        QStringLiteral("--retries"), QStringLiteral("1"),
        pageUrl,
    };
    appendCookieArgs(&infoArgs);
    process->start(program, infoArgs);
}

// 腾讯专辑页只带 cid，正文里只有广告位的 vid，取不到剧集。移动端播放页
// （/x/m/play?cid=xxx）会直接给出第一集的 vid 和剧名，比桌面页可靠得多。
void UrlResolver::resolveTencentAlbum(const QString& pageUrl)
{
    const QString cid = tencentAlbumId(pageUrl);
    if (cid.isEmpty()) {
        m_sitePageUrl.clear();
        emit failed(QStringLiteral("无法识别腾讯视频的剧集编号，请粘贴具体一集的链接"));
        return;
    }

    m_tencentAlbumUrl = pageUrl;
    m_tencentAlbumTitle.clear();
    emit statusMessage(QStringLiteral("正在读取腾讯视频剧集…"));

    const QString mobileUrl =
        QStringLiteral("https://m.v.qq.com/x/m/play?cid=%1").arg(cid);
    QNetworkReply* reply = m_network->get(makeRequest(QUrl(mobileUrl)));
    m_tencentReply = reply;
    connect(reply, &QNetworkReply::finished, this,
            [this, reply] { handleTencentPageReply(reply); });
}

void UrlResolver::handleTencentPageReply(QNetworkReply* reply)
{
    if (reply != m_tencentReply) {
        reply->deleteLater();
        return;
    }
    m_tencentReply = nullptr;

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool ok = reply->error() == QNetworkReply::NoError && status < 400;
    const QByteArray data = reply->readAll();
    reply->deleteLater();

    const QString albumUrl = m_tencentAlbumUrl;
    m_tencentAlbumUrl.clear();

    if (!ok || data.isEmpty()) {
        m_sitePageUrl.clear();
        emit failed(QStringLiteral("腾讯视频页面读取失败，请稍后重试"));
        return;
    }

    const QString html = QString::fromUtf8(data);
    const QString vid = tencentVidFromHtml(html);
    if (vid.isEmpty()) {
        m_sitePageUrl.clear();
        emit failed(QStringLiteral("没能从腾讯视频页面取到剧集编号，"
                                   "请在客户端或网页里选好具体一集后粘贴单集链接"));
        return;
    }

    // 页面标题留作兜底（yt-dlp 只能给出 “xxx video #vid” 这类占位标题）。
    m_tencentAlbumTitle = tencentPageTitle(html);
    m_tencentOriginalUrl = albumUrl;
    resolveSite(QStringLiteral("https://v.qq.com/x/page/%1.html").arg(vid));
}

void UrlResolver::handleSiteInfoFinished(QProcess* process)
{
    m_siteProcess = nullptr;
    if (m_siteTimer) {
        m_siteTimer->stop();
        m_siteTimer->deleteLater();
        m_siteTimer = nullptr;
    }

    const QByteArray output = process->readAllStandardOutput();
    const QString errorText = QString::fromLocal8Bit(process->readAllStandardError()).trimmed();
    const int exitCode = process->exitCode();
    const bool crashed = process->exitStatus() != QProcess::NormalExit;
    const bool timedOut = m_siteTimedOut;
    const QString pageUrl = m_sitePageUrl;
    m_siteTimedOut = false;
    process->deleteLater();

    if (timedOut) {
        m_sitePageUrl.clear();
        emit failed(QStringLiteral("%1 视频解析超时，请稍后重试").arg(siteName(pageUrl)));
        return;
    }
    if (crashed || exitCode != 0) {
        m_sitePageUrl.clear();
        if (looksRestrictedError(errorText)) {
            m_preview.restricted = true;
            m_preview.title = QStringLiteral("%1 视频").arg(siteName(pageUrl));
            m_preview.notice = restrictedNotice(pageUrl);
            m_preview.finalUrl = pageUrl;
            finish();
        } else {
            // 国内平台各有各的拦截方式，优先给出站点相关的说明。
            const QString friendly = siteFailureMessage(pageUrl);
            emit failed(friendly.isEmpty() ? shortErrorMessage(errorText, exitCode) : friendly);
        }
        return;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(output, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        m_sitePageUrl.clear();
        emit failed(QStringLiteral("%1 视频信息解析失败").arg(siteName(pageUrl)));
        return;
    }

    const QJsonObject info = document.object();
    m_preview.title = info.value(QStringLiteral("title")).toString().trimmed();
    const qint64 durationMs =
        qRound(info.value(QStringLiteral("duration")).toDouble() * 1000.0);
    const bool tencent = isTencentHost(QUrl(pageUrl).host());

    // yt-dlp 的新版腾讯单集解析拿不到标题与简介，只会给出 “xxx video #vid”，
    // 专辑页里抓到的页面标题更准确，这里用它替换占位标题。
    if (tencent && !m_tencentAlbumTitle.isEmpty() &&
        (m_preview.title.isEmpty() ||
         m_preview.title.contains(QStringLiteral("video #")))) {
        m_preview.title = m_tencentAlbumTitle;
    }
    if (m_preview.title.isEmpty())
        m_preview.title = QStringLiteral("%1 视频").arg(siteName(pageUrl));

    // 专辑页只是中转：请求地址还原成专辑链接，播放列表里的标题映射才不会错位。
    if (!m_tencentOriginalUrl.isEmpty()) {
        m_preview.requestedUrl = m_tencentOriginalUrl;
        m_tencentOriginalUrl.clear();
    }

    // 空播放列表（页面里连一条剧集都没有）不要继续走下载，直接给出说明。
    if (info.value(QStringLiteral("_type")).toString() == QStringLiteral("playlist") &&
        info.value(QStringLiteral("entries")).toArray().isEmpty() &&
        info.value(QStringLiteral("formats")).toArray().isEmpty()) {
        m_sitePageUrl.clear();
        emit failed(QStringLiteral("%1 没有返回可播放的剧集，"
                                   "请选好具体一集后粘贴单集链接")
                        .arg(siteName(pageUrl)));
        return;
    }

    // B 站的音视频流带 Referer 防盗链，必须下载合并；腾讯的 HLS 是音视频合流，
    // 可以直接交给 FFmpeg 播放（秒开、可拖动，省掉整段下载）。
    const bool forceDownload = siteNeedsDownload(pageUrl);
    if (!forceDownload) {
        const QString streamUrl =
            pickStreamUrl(info.value(QStringLiteral("formats")).toArray(), m_maxHeight);
        if (!streamUrl.isEmpty()) {
            m_sitePageUrl.clear();
            m_preview.finalUrl = streamUrl;
            m_preview.isMedia = true;
            finish();
            return;
        }
    } else if (tencent) {
        const QString hlsUrl =
            pickHlsUrl(info.value(QStringLiteral("formats")).toArray(), m_maxHeight);
        if (!hlsUrl.isEmpty()) {
            m_sitePageUrl.clear();
            m_preview.finalUrl = hlsUrl;
            m_preview.isMedia = true;
            m_preview.durationMs = durationMs;
            finish();
            return;
        }
    }

    // 只有分离的音视频流（DASH）：下载后合并到本地缓存再播放。
    // 短链（b23.tv）拿不到视频号，这里用解析结果里的 id 兜底。
    QString videoId = siteCacheId(QUrl(pageUrl));
    if (videoId.isEmpty()) {
        videoId = info.value(QStringLiteral("id")).toString().trimmed();
        static const QRegularExpression unsafeChars(QStringLiteral("[^0-9A-Za-z._-]"));
        videoId.remove(unsafeChars);
    }
    if (videoId.isEmpty()) {
        m_sitePageUrl.clear();
        emit failed(QStringLiteral("无法获取视频编号，请在原平台观看"));
        return;
    }
    startSiteStream(pageUrl, videoId, durationMs);
}

// 边下边播：yt-dlp 用「下载 + 合并后写到标准输出」的方式工作，
// 我们一边把数据落盘成缓存文件，一边通过本地 HTTP 交给 FFmpeg。
// 缓冲到 1.5MB 左右就开播，不再等整段下载 / 合并完成。
void UrlResolver::startSiteStream(const QString& pageUrl, const QString& videoId,
                                  qint64 durationMs)
{
    const QString program = findYtDlpExecutable();
    const QString ffmpeg = findFfmpegExecutable();
    if (program.isEmpty() || ffmpeg.isEmpty()) {
        m_sitePageUrl.clear();
        emit failed(QStringLiteral("缺少 yt-dlp 或 ffmpeg，无法解析视频；请检查安装包完整"));
        return;
    }

    const QString cacheDir = siteCacheDir();
    const QString path = cacheDir + QLatin1Char('/') + videoId + QStringLiteral(".mkv");
    const QDir().mkpath(cacheDir);

    // 覆盖旧缓存前先把元数据标成未完成，避免中断后被当成可复用缓存。
    QJsonObject meta;
    meta.insert(QStringLiteral("title"), m_preview.title);
    meta.insert(QStringLiteral("height"), effectiveSiteHeight(m_maxHeight));
    meta.insert(QStringLiteral("duration"), durationMs);
    meta.insert(QStringLiteral("complete"), false);
    QFile metaFile(cacheDir + QLatin1Char('/') + videoId + QStringLiteral(".json"));
    if (metaFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
        metaFile.write(QJsonDocument(meta).toJson(QJsonDocument::Compact));

    if (QFileInfo::exists(path))
        QFile::remove(path);

    const QString streamUrl = m_streamServer->begin(path);
    if (streamUrl.isEmpty()) {
        m_sitePageUrl.clear();
        emit failed(QStringLiteral("无法启动本地播放服务，请检查系统端口占用"));
        return;
    }

    m_streamPageUrl = pageUrl;
    m_streamTitle = m_preview.title;
    m_streamDurationMs = durationMs;
    m_streamBytes = 0;
    m_streamReadyEmitted = false;
    m_streamLastReportedMb = -1;
    m_streamPath = path;

    emit statusMessage(QStringLiteral("正在缓冲 %1 视频，稍后自动开始播放…")
                           .arg(siteName(pageUrl)));

    auto* process = new QProcess(this);
    m_streamProcess = process;
    process->setProcessChannelMode(QProcess::SeparateChannels);
    prepareSiteProcess(process);

    connect(process, &QProcess::readyReadStandardOutput, this, [this, process] {
        if (process == m_streamProcess)
            handleStreamData();
    });
    connect(process, &QProcess::readyReadStandardError, this, [this, process] {
        if (process != m_streamProcess)
            return;
        // 只用于识别“需要会员 / 登录”这类错误，正常输出直接丢弃。
        m_streamErrorBuffer += QString::fromLocal8Bit(process->readAllStandardError());
        if (m_streamErrorBuffer.size() > 8192)
            m_streamErrorBuffer = m_streamErrorBuffer.right(8192);
    });

    connect(process, &QProcess::errorOccurred, this,
            [this, process](QProcess::ProcessError error) {
                if (process != m_streamProcess || error != QProcess::FailedToStart)
                    return;
                handleStreamFinished(process);
            });
    connect(process, &QProcess::finished, this,
            [this, process](int, QProcess::ExitStatus) {
                if (process == m_streamProcess)
                    handleStreamFinished(process);
            });

    m_streamTimer = new QTimer(this);
    m_streamTimer->setSingleShot(true);
    connect(m_streamTimer, &QTimer::timeout, this, [this] {
        if (!m_streamProcess)
            return;
        m_siteTimedOut = true;
        terminateSiteProcess(m_streamProcess);
    });
    m_streamTimer->start(30 * 60 * 1000);

    m_streamErrorBuffer.clear();

    QStringList streamArgs{
        QStringLiteral("--no-playlist"),
        QStringLiteral("--no-warnings"),
        QStringLiteral("--socket-timeout"), QStringLiteral("15"),
        QStringLiteral("--retries"), QStringLiteral("1"),
        QStringLiteral("--format"), siteFormatSelector(m_maxHeight),
        QStringLiteral("--merge-output-format"),
        QStringLiteral("mkv"),
        QStringLiteral("--ffmpeg-location"), ffmpeg,
        // 输出到管道：yt-dlp 会边下载边把合并结果写到 stdout。
        QStringLiteral("--output"), QStringLiteral("-"),
        pageUrl,
    };
    appendCookieArgs(&streamArgs);
    process->start(program, streamArgs);
}

void UrlResolver::handleStreamData()
{
    if (!m_streamProcess)
        return;
    const QByteArray data = m_streamProcess->readAllStandardOutput();
    if (data.isEmpty())
        return;

    m_streamServer->append(data);
    m_streamBytes += data.size();

    const int megabytes = static_cast<int>(m_streamBytes / (1024 * 1024));
    if (megabytes != m_streamLastReportedMb) {
        m_streamLastReportedMb = megabytes;
        emit streamBuffered(m_streamBytes, -1);
    }
    emitStreamReadyIfNeeded();
}

void UrlResolver::emitStreamReadyIfNeeded()
{
    if (m_streamReadyEmitted)
        return;
    // 1.5MB 足够解复用器读出容器头与关键帧，同时把开播等待压到几秒。
    constexpr qint64 kStartBytes = 1536 * 1024;
    if (m_streamBytes < kStartBytes)
        return;

    m_streamReadyEmitted = true;
    m_preview.requestedUrl = m_streamPageUrl;
    m_preview.title = m_streamTitle;
    m_preview.finalUrl = m_streamServer->url();
    m_preview.isMedia = true;
    m_preview.streaming = true;
    m_preview.durationMs = m_streamDurationMs;
    m_sitePageUrl.clear();
    finish();
}

void UrlResolver::handleStreamFinished(QProcess* process)
{
    if (process != m_streamProcess) {
        process->deleteLater();
        return;
    }
    m_streamProcess = nullptr;
    if (m_streamTimer) {
        m_streamTimer->stop();
        m_streamTimer->deleteLater();
        m_streamTimer = nullptr;
    }

    // 进程退出前可能还有最后一小段数据没读。
    const QByteArray tail = process->readAllStandardOutput();
    if (!tail.isEmpty()) {
        m_streamServer->append(tail);
        m_streamBytes += tail.size();
    }
    m_streamErrorBuffer += QString::fromLocal8Bit(process->readAllStandardError());

    const int exitCode = process->exitCode();
    const bool crashed = process->exitStatus() != QProcess::NormalExit;
    const bool timedOut = m_siteTimedOut;
    const QString path = m_streamPath;
    const QString pageUrl = m_streamPageUrl;
    process->deleteLater();
    m_siteTimedOut = false;

    const bool ok = !timedOut && !crashed && exitCode == 0 &&
                    QFileInfo::exists(path) && QFileInfo(path).size() > 0;

    if (ok) {
        // 视频很短、总大小不到阈值时，也要把已经下完的内容播出来。
        if (!m_streamReadyEmitted && m_streamBytes > 0) {
            m_streamReadyEmitted = true;
            m_preview.requestedUrl = pageUrl;
            m_preview.title = m_streamTitle;
            m_preview.finalUrl = m_streamServer->url();
            m_preview.isMedia = true;
            m_preview.streaming = true;
            m_preview.durationMs = m_streamDurationMs;
            m_sitePageUrl.clear();
            finish();
        }
        m_streamServer->end();

        // 下载完整，把元数据标记为可复用缓存。
        QJsonObject meta;
        const QString metaPath = QFileInfo(path).absolutePath() + QLatin1Char('/') +
                                 QFileInfo(path).completeBaseName() + QStringLiteral(".json");
        QFile existing(metaPath);
        if (existing.open(QIODevice::ReadOnly)) {
            meta = QJsonDocument::fromJson(existing.readAll()).object();
            existing.close();
        }
        meta.insert(QStringLiteral("title"), m_streamTitle);
        meta.insert(QStringLiteral("height"), effectiveSiteHeight(m_maxHeight));
        meta.insert(QStringLiteral("duration"), m_streamDurationMs);
        meta.insert(QStringLiteral("complete"), true);
        QFile metaFile(metaPath);
        if (metaFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
            metaFile.write(QJsonDocument(meta).toJson(QJsonDocument::Compact));

        emit streamFinished(pageUrl, path, true);
        emit statusMessage(QStringLiteral("缓冲完成，可以拖动进度条了"));
    } else {
        m_streamServer->abort();
        if (!m_streamReadyEmitted) {
            if (timedOut)
                emit failed(QStringLiteral("视频缓冲超时，请在原平台观看或稍后重试"));
            else if (looksRestrictedError(m_streamErrorBuffer))
                emit failed(QStringLiteral("该内容需在原平台观看"));
            else
                emit failed(shortErrorMessage(m_streamErrorBuffer, exitCode));
        } else {
            emit streamFinished(pageUrl, QString(), false);
            emit statusMessage(timedOut ? QStringLiteral("缓冲超时，播放可能中断")
                                        : QStringLiteral("网络中断，缓冲已停止"));
        }
    }

    m_streamPageUrl.clear();
    m_streamTitle.clear();
    m_streamPath.clear();
    m_streamErrorBuffer.clear();
}

void UrlResolver::handlePageReply(QNetworkReply* reply)
{
    if (reply != m_pageReply) {
        reply->deleteLater();
        return;
    }
    m_pageReply = nullptr;

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QUrl finalUrl = reply->url();
    if (!finalUrl.toString().isEmpty())
        m_preview.finalUrl = finalUrl.toString();

    if (status == 401 || status == 403) {
        m_preview.restricted = true;
        m_preview.title = hostFallback(finalUrl);
        m_preview.notice = QStringLiteral("该内容需在原平台观看");
        reply->deleteLater();
        finish();
        return;
    }

    if (reply->error() != QNetworkReply::NoError && status == 0) {
        const QString error = reply->errorString();
        reply->deleteLater();
        emit failed(QStringLiteral("无法读取该链接：%1").arg(error));
        return;
    }

    const QByteArray contentType =
        reply->header(QNetworkRequest::ContentTypeHeader).toByteArray().toLower();
    if (contentType.contains("mpegurl") || contentType.startsWith("video/") ||
        contentType.startsWith("audio/")) {
        // 响应头本身就是公开音视频流，直接播放；不解析页面内容。
        m_preview.isMedia = true;
        reply->deleteLater();
        finish();
        return;
    }

    m_html = reply->read(1024 * 1024);
    reply->deleteLater();

    const QString html = QString::fromUtf8(m_html);
    if (!contentType.contains("html") && html.trimmed().startsWith(QStringLiteral("#EXTM3U"))) {
        m_preview.isMedia = true;
        finish();
        return;
    }

    const QHash<QString, QString> meta = parseMeta(html);
    m_preview.title = meta.value(QStringLiteral("og:title")).trimmed();
    if (m_preview.title.isEmpty())
        m_preview.title = extractTitle(html);
    if (m_preview.title.isEmpty())
        m_preview.title = hostFallback(finalUrl);

    QString description = meta.value(QStringLiteral("og:description"));
    description += QLatin1Char(' ');
    description += meta.value(QStringLiteral("description"));
    m_preview.restricted = looksLikeLoginUrl(finalUrl) ||
                           looksRestricted(m_preview.title + QLatin1Char(' ') + description);
    m_preview.notice = m_preview.restricted ? QStringLiteral("该内容需在原平台观看")
                                            : QStringLiteral("这是分享页面，无法直接播放；"
                                                             "请在原平台观看");

    QString cover = meta.value(QStringLiteral("og:image")).trimmed();
    if (cover.isEmpty())
        cover = meta.value(QStringLiteral("twitter:image")).trimmed();
    if (cover.isEmpty())
        cover = meta.value(QStringLiteral("twitter:image:src")).trimmed();
    if (!cover.isEmpty()) {
        QUrl coverUrl(cover);
        if (coverUrl.isRelative())
            coverUrl = finalUrl.resolved(coverUrl);
        if (coverUrl.scheme().startsWith(QStringLiteral("http"))) {
            fetchCover(coverUrl);
            return;
        }
    }
    finish();
}

void UrlResolver::fetchCover(const QUrl& url)
{
    QNetworkReply* reply = m_network->get(makeRequest(url));
    m_coverReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        if (reply != m_coverReply) {
            reply->deleteLater();
            return;
        }
        m_coverReply = nullptr;
        if (reply->error() == QNetworkReply::NoError) {
            const QByteArray data = reply->read(5 * 1024 * 1024);
            const QImage image = QImage::fromData(data);
            if (!image.isNull())
                m_preview.cover = image;
        }
        reply->deleteLater();
        finish();
    });
}

void UrlResolver::finish()
{
    emit pageReady(m_preview);
    m_preview = PagePreview{};
    m_html.clear();
}
