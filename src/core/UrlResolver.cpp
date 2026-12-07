#include "core/UrlResolver.h"

#include "core/StreamServer.h"

#include "core/PlaylistManager.h"

#include <QCoreApplication>
#include <QCryptographicHash>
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
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTcpSocket>
#include <QTimer>
#include <QUrlQuery>

#include <algorithm>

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
    // 专辑页有两种写法：/x/cover/<cid>.html 和 /x/cover/<cid>/<vid>.html。
    static const QRegularExpression albumRe(
        QStringLiteral("^/x/(?:m/)?cover/[0-9A-Za-z]+(?:/[0-9A-Za-z]+)?\\.html$"),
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

// 从页面地址取单集编号：/x/page/<vid>.html、/x/cover/<cid>/<vid>.html、?vid=<vid>。
QString tencentVidFromUrl(const QString& url)
{
    const QUrl parsed(url);
    const QString path = parsed.path();
    static const QRegularExpression pageRe(
        QStringLiteral("^/x/(?:m/)?page/([0-9A-Za-z]+)\\.html$"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression coverRe(
        QStringLiteral("^/x/(?:m/)?cover/[0-9A-Za-z]+/([0-9A-Za-z]+)\\.html$"),
        QRegularExpression::CaseInsensitiveOption);
    auto match = pageRe.match(path);
    if (match.hasMatch())
        return match.captured(1);
    match = coverRe.match(path);
    if (match.hasMatch())
        return match.captured(1);
    const QString fromQuery = QUrlQuery(parsed).queryItemValue(QStringLiteral("vid"));
    return fromQuery;
}

// getinfo 的 defn：sd(270P) / hd(480P) / shd(720P) / fhd(1080P)。
QString tencentDefnForHeight(int maxHeight)
{
    if (maxHeight < 0)
        return QStringLiteral("fhd");
    if (maxHeight <= 0 || maxHeight <= 480)
        return QStringLiteral("hd");
    if (maxHeight <= 720)
        return QStringLiteral("shd");
    return QStringLiteral("fhd");
}

QStringList tencentEpisodeIdsFromHtml(const QString& html)
{
    QStringList ids;
    static const QRegularExpression listRe(
        QStringLiteral("\"video_ids\"\\s*:\\s*\\[([^\\]]*)\\]"));
    static const QRegularExpression idRe(QStringLiteral("\"([0-9A-Za-z]{8,16})\""));
    const auto listMatch = listRe.match(html);
    if (!listMatch.hasMatch())
        return ids;

    QSet<QString> seen;
    auto it = idRe.globalMatch(listMatch.captured(1));
    while (it.hasNext() && ids.size() < 500) {
        const QString id = it.next().captured(1);
        if (!seen.contains(id)) {
            seen.insert(id);
            ids.append(id);
        }
    }
    return ids;
}

// 专辑页里的 "episode_all":"24"：正片集数。video_ids 末尾常跟着彩蛋/预告，
// 按这个数字截断就能只留正片。
int tencentEpisodeTotalFromHtml(const QString& html)
{
    static const QRegularExpression totalRe(
        QStringLiteral("\"episode_all\"\\s*:\\s*\"?(\\d+)\"?"));
    const auto match = totalRe.match(html);
    return match.hasMatch() ? match.captured(1).toInt() : 0;
}

// 专辑页地址 → cid：/x/cover/<cid>.html。
QString tencentAlbumId(const QString& pageUrl)
{
    static const QRegularExpression albumRe(
        QStringLiteral("^/x/(?:m/)?cover/([0-9A-Za-z]+)(?:/[0-9A-Za-z]+)?\\.html$"),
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
        // 番剧 / 影视用 ep / ss 编号做缓存键，yt-dlp 的提取器支持这类页面。
        static const QRegularExpression bangumiPathRe(
            QStringLiteral("/bangumi/play/((?:ep|ss)\\d+)"));
        const auto bangumi = bangumiPathRe.match(url.path());
        if (bangumi.hasMatch())
            return bangumi.captured(1);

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

// B 站分集条目（以及多 P 视频的单集地址）都只带链接：
// 从中提取视频号（BV / av）或番剧编号（ss 季 / ep 集），供补标题时查询。
struct BilibiliEpisodeRef {
    enum class Kind { None, Video, Season, Episode };
    Kind kind = Kind::None;
    QString id;
};

BilibiliEpisodeRef bilibiliEpisodeRef(const QString& url)
{
    const QUrl parsed(url);
    if (!isBilibiliHost(parsed.host()))
        return {};

    static const QRegularExpression episodeRe(
        QStringLiteral("^/bangumi/play/ep(\\d+)(?:/.*)?$"));
    static const QRegularExpression seasonRe(
        QStringLiteral("^/bangumi/play/ss(\\d+)(?:/.*)?$"));
    const auto episode = episodeRe.match(parsed.path());
    if (episode.hasMatch())
        return {BilibiliEpisodeRef::Kind::Episode, episode.captured(1)};
    const auto season = seasonRe.match(parsed.path());
    if (season.hasMatch())
        return {BilibiliEpisodeRef::Kind::Season, season.captured(1)};

    const QString videoId = bilibiliVideoId(parsed);
    if (!videoId.isEmpty())
        return {BilibiliEpisodeRef::Kind::Video, videoId};
    return {};
}

// 多 P 地址的 ?p=N，缺省为第 1 P。
int bilibiliPartNumber(const QUrl& url)
{
    const QString part = QUrlQuery(url).queryItemValue(QStringLiteral("p"));
    static const QRegularExpression digitsRe(QStringLiteral("^\\d{1,4}$"));
    return digitsRe.match(part).hasMatch() ? part.toInt() : 1;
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
// 优先使用用户提供的 cookies.txt（程序目录或用户配置目录），
// 没有文件时 YouTube 可以选择直接读取本机浏览器的登录态。
bool isNetscapeCookieFile(const QString& path)
{
    const QFileInfo file(path);
    if (!file.isFile() || file.size() < 32)
        return false;
    QFile probe(path);
    if (!probe.open(QIODevice::ReadOnly))
        return false;
    const QByteArray head = probe.read(4096);
    probe.close();
    // Netscape 格式必然是 tab 分隔；格式不对宁可不传，免得所有站点一起解析失败。
    return head.contains('\t');
}

// 安装目录可能没有写权限，导入的 Cookies 统一放到用户配置目录。
QString writableCookiesFile()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dir.isEmpty())
        return QString();
    return dir + QStringLiteral("/cookies.txt");
}

QString browserCookiesSetting()
{
    return QSettings().value(QStringLiteral("cookies/browser")).toString().trimmed();
}

QString findCookiesFile()
{
    const QString fromEnv = qEnvironmentVariable("MATRIXPLAYER_COOKIES").trimmed();
    if (!fromEnv.isEmpty() && isNetscapeCookieFile(fromEnv))
        return fromEnv;
    // 应用内导入的文件放用户配置目录，优先于程序目录里的旧文件。
    const QString imported = writableCookiesFile();
    if (!imported.isEmpty() && isNetscapeCookieFile(imported))
        return imported;
    const QString bundled = QCoreApplication::applicationDirPath() +
                            QStringLiteral("/cookies.txt");
    if (isNetscapeCookieFile(bundled))
        return bundled;
    return QString();
}

void appendCookieArgs(QStringList* args, const QString& pageUrl)
{
    const QString cookies = findCookiesFile();
    if (!cookies.isEmpty()) {
        args->append(QStringLiteral("--cookies"));
        args->append(cookies);
        return;
    }
    // 浏览器登录态只用于 YouTube：其他平台匿名即可，而 Chrome / Edge 的
    // Cookie 库经常被浏览器占用，读取失败会连带把其他平台的解析拖垮。
    if (pageUrl.isEmpty() || !isYouTubeHost(QUrl(pageUrl).host().toLower()))
        return;
    const QString browser = browserCookiesSetting();
    if (browser.isEmpty())
        return;
    args->append(QStringLiteral("--cookies-from-browser"));
    args->append(browser);
}

// 从 cookies.txt 里挑出匹配目标主机的条目，拼成 Cookie 请求头。
// 腾讯 getinfo 对未登录请求只下发试看片段（preview 字段小于总时长，CDN 也只
// 提供前约 3 分 25 秒的数据），带登录态才会返回完整视频。yt-dlp 早就支持
// --cookies，但腾讯这条原生 getinfo 请求之前没带 Cookie，导致用户导入登录态后
// 仍然只能看试看片段。
QString cookieHeaderForHost(const QString& host)
{
    const QString path = findCookiesFile();
    if (path.isEmpty())
        return QString();

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QString();

    const QString hostLower = host.toLower();
    QStringList cookies;
    QSet<QString> names;
    while (!file.atEnd()) {
        QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.isEmpty())
            continue;
        // Netscape 格式里以 #HttpOnly_ 开头的是有效条目，其余 # 开头是注释。
        if (line.startsWith(QStringLiteral("#HttpOnly_")))
            line = line.mid(10);
        else if (line.startsWith(QLatin1Char('#')))
            continue;

        const QStringList fields = line.split(QLatin1Char('\t'));
        if (fields.size() < 7)
            continue;

        QString domain = fields[0].trimmed().toLower();
        if (domain.startsWith(QLatin1Char('.')))
            domain.remove(0, 1);
        if (domain.isEmpty())
            continue;
        if (hostLower != domain && !hostLower.endsWith(QStringLiteral(".") + domain))
            continue;

        const QString name = fields[5];
        if (name.isEmpty() || names.contains(name))
            continue;
        names.insert(name);
        cookies.append(name + QLatin1Char('=') + fields[6]);
    }
    return cookies.join(QStringLiteral("; "));
}

// yt-dlp 只认命令行参数与环境变量里的代理，不会读 Windows 的“系统代理”。
// 国内访问 YouTube 必须经代理，所以这里自己按「环境变量 → 系统代理 → 常见本地端口」
// 的顺序找一个真的连得上的代理，结果缓存十分钟，避免每次解析都探测一遍。
QString normalizeProxy(QString value)
{
    value = value.trimmed();
    if (value.isEmpty())
        return QString();
    if (!value.contains(QStringLiteral("://")))
        value.prepend(QStringLiteral("http://"));
    const QUrl url(value);
    if (!url.isValid() || url.host().isEmpty())
        return QString();
    return value;
}

bool proxyPortAlive(const QString& proxy)
{
    const QUrl url(proxy);
    if (url.host().isEmpty())
        return false;
    QTcpSocket socket;
    socket.connectToHost(url.host(), static_cast<quint16>(url.port(8080)));
    const bool ok = socket.waitForConnected(250);
    socket.abort();
    return ok;
}

// 端口活着不代表能用：环境里可能残留一个“能连上但转发全 502”的代理。
// 这里直接对 www.youtube.com:443 发一次 CONNECT，只有返回 200 才算可用。
bool proxyReachesYouTube(const QString& proxy)
{
    const QUrl url(proxy);
    if (url.host().isEmpty() || !proxyPortAlive(proxy))
        return false;
    QTcpSocket socket;
    socket.connectToHost(url.host(), static_cast<quint16>(url.port(8080)));
    if (!socket.waitForConnected(400))
        return false;
    socket.write(QByteArrayLiteral("CONNECT www.youtube.com:443 HTTP/1.1\r\n"
                                   "Host: www.youtube.com:443\r\n"
                                   "Proxy-Connection: keep-alive\r\n\r\n"));
    const bool replied = socket.waitForReadyRead(1500);
    const QByteArray status = replied ? socket.readLine(160) : QByteArray();
    socket.abort();
    return status.contains(" 200");
}

// Windows「Internet 选项 → 局域网设置」里的代理地址，Clash / v2rayN 开启
// “系统代理”时就写在这里，可能是 "127.0.0.1:7890"，也可能是
// "http=127.0.0.1:7890;https=127.0.0.1:7890" 这种按协议分列的形式。
QString systemProxyFromRegistry()
{
#ifdef Q_OS_WIN
    QSettings inet(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\"
                                  "CurrentVersion\\Internet Settings"),
                   QSettings::NativeFormat);
    if (inet.value(QStringLiteral("ProxyEnable")).toInt() != 1)
        return QString();
    const QString server = inet.value(QStringLiteral("ProxyServer")).toString().trimmed();
    if (server.isEmpty())
        return QString();
    if (!server.contains(QLatin1Char('=')))
        return normalizeProxy(server);
    for (const QString& part : server.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const int eq = part.indexOf(QLatin1Char('='));
        if (eq <= 0)
            continue;
        const QString scheme = part.left(eq).trimmed().toLower();
        if (scheme == QStringLiteral("https") || scheme == QStringLiteral("http"))
            return normalizeProxy(part.mid(eq + 1));
    }
#endif
    return QString();
}

// 代理探测会同步等待端口 / CONNECT 响应，必须在后台或已知缓存下使用；
// 结果放成文件级缓存，供下载等不应阻塞 UI 的入口复用。
QString g_cachedProxy;
QDateTime g_proxyCheckedAt;

QString detectOutboundProxy()
{
    const QDateTime now = QDateTime::currentDateTime();
    if (g_proxyCheckedAt.isValid()) {
        // 成功的结果缓存十分钟；没找到时代理可能是刚关 / 刚开，一分钟后就重试。
        const int ttl = g_cachedProxy.isEmpty() ? 60 : 600;
        if (g_proxyCheckedAt.secsTo(now) < ttl)
            return g_cachedProxy;
    }

    QStringList candidates;
    const auto add = [&candidates](const QString& value) {
        const QString proxy = normalizeProxy(value);
        if (!proxy.isEmpty() && !candidates.contains(proxy))
            candidates.append(proxy);
    };

    for (const char* key : {"https_proxy", "HTTPS_PROXY", "http_proxy", "HTTP_PROXY",
                            "all_proxy", "ALL_PROXY"})
        add(qEnvironmentVariable(key));
    add(systemProxyFromRegistry());
    // 常见客户端默认端口，未开“系统代理”时也能用上。
    for (int port : {7890, 7897, 10809, 10808, 1080, 8889, 8080})
        add(QStringLiteral("http://127.0.0.1:%1").arg(port));

    g_cachedProxy.clear();
    for (const QString& proxy : candidates) {
        if (proxyReachesYouTube(proxy)) {
            g_cachedProxy = proxy;
            break;
        }
    }
    g_proxyCheckedAt = now;
    return g_cachedProxy;
}

// 只读取探测缓存，不发起任何同步网络请求；下载这种不能卡 UI 的路径用它。
QString cachedOutboundProxy()
{
    if (!g_proxyCheckedAt.isValid())
        return QString();
    const int ttl = g_cachedProxy.isEmpty() ? 60 : 600;
    if (g_proxyCheckedAt.secsTo(QDateTime::currentDateTime()) >= ttl)
        return QString();
    return g_cachedProxy;
}

// 需要境外网络的站点才走代理，其余一律直连。
QStringList proxyArgsFor(const QString& pageUrl)
{
    if (!isYouTubeHost(QUrl(pageUrl).host()))
        return {};
    const QString proxy = detectOutboundProxy();
    if (proxy.isEmpty())
        return {};
    return {QStringLiteral("--proxy"), proxy};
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

    // 选目录会遍历磁盘卷，断开的网络盘可能让这一步卡住；
    // 同一进程内结果固定，缓存下来避免每次下载都重复枚举。
    static QString cachedRoot;
    if (!cachedRoot.isEmpty() && QDir(cachedRoot).exists())
        return cachedRoot;

    const QString temp = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    const QStorageInfo tempInfo(temp);
    constexpr qint64 kMinFreeBytes = 10LL * 1024 * 1024 * 1024; // 10 GB
    if (tempInfo.isValid() && tempInfo.bytesAvailable() >= kMinFreeBytes) {
        cachedRoot = temp;
        return cachedRoot;
    }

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
        if (ensureWritableDirectory(dir)) {
            cachedRoot = QDir::cleanPath(dir);
            return cachedRoot;
        }
    }
    cachedRoot = temp;
    return cachedRoot;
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
    // 丢掉外部注入的代理变量：继承到失效的代理会让所有站点都解析失败，
    // 需要代理的站点由 proxyArgsFor() 显式传 --proxy。
    for (const char* key : {"http_proxy", "https_proxy", "all_proxy",
                            "HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY"})
        env.remove(QString::fromLatin1(key));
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

// 2026 年起 YouTube 不再给出 https 的“音视频合流”格式（18 号 360p 已下线），
// --dump-single-json 里只剩分流：视频流（vcodec 有值、acodec 为 none）与纯音频流。
// pickStreamUrl 因此永远返回空，只能退回“整段下载后再合并”，开播要等很久。
// 这里分别挑一条最好的视频 / 音频，由 ffmpeg 双输入 remux 成 mkv 管道播放。
struct SplitStreams {
    QString video;
    QString audio;
};

SplitStreams pickSplitStreams(const QJsonArray& formats, int maxHeight)
{
    const int heightLimit = maxHeight > 0 ? qBound(144, maxHeight, 2160) : 0;
    SplitStreams result;
    int bestVideoScore = -1;
    int bestAudioScore = -1;
    for (const QJsonValue& value : formats) {
        if (!value.isObject())
            continue;
        const QJsonObject format = value.toObject();
        const QString url = format.value(QStringLiteral("url")).toString();
        if (!url.startsWith(QStringLiteral("http"), Qt::CaseInsensitive))
            continue;
        // HLS 的 “video only” 是独立分片清单，remux 时拿不到音轨，只认 https 单文件流。
        const QString protocol = format.value(QStringLiteral("protocol")).toString();
        if (protocol.contains(QStringLiteral("m3u8"), Qt::CaseInsensitive))
            continue;

        const QString video = format.value(QStringLiteral("vcodec")).toString();
        const QString audio = format.value(QStringLiteral("acodec")).toString();
        const bool hasVideo = !video.isEmpty() && video != QStringLiteral("none");
        const bool hasAudio = !audio.isEmpty() && audio != QStringLiteral("none");
        const QString ext = format.value(QStringLiteral("ext")).toString();
        const int height = format.value(QStringLiteral("height")).toInt();

        if (hasVideo && !hasAudio) {
            if (heightLimit > 0 && height > heightLimit)
                continue;
            // 同画质优先 mp4 / avc1：硬解与 remux 都更稳；av1 留给软解会吃满 CPU。
            int score = qMax(height, 1) * 100;
            if (ext == QStringLiteral("mp4"))
                score += 30;
            if (video.startsWith(QStringLiteral("avc1")))
                score += 60;
            score += qMin(24, static_cast<int>(format.value(QStringLiteral("fps")).toDouble()));
            if (score > bestVideoScore) {
                bestVideoScore = score;
                result.video = url;
            }
        } else if (hasAudio && !hasVideo) {
            // 音频只看码率，m4a（aac）优先，opus 次之：mkv 里两者都能放。
            int score = static_cast<int>(
                format.value(QStringLiteral("abr")).toDouble() * 10.0);
            if (ext == QStringLiteral("m4a"))
                score += 50;
            if (score > bestAudioScore) {
                bestAudioScore = score;
                result.audio = url;
            }
        }
    }
    return result;
}

// 腾讯视频等平台的放映格式是“音视频合流”的 HLS，yt-dlp 解析不出 vcodec/acodec，
// 所以 pickStreamUrl 会把它全部跳过。这类地址可以交给 FFmpeg 直连播放：
// 不需要下载合并，秒开并且能拖动。
//
// 同一份清单会被腾讯挂到好几个 CDN 域名上（omexts.tc.qq.com / *.v.smtcdns.com /
// apd-vlive.apdcdn.tc.qq.com），不同网络的连通性差别极大：有的域名在其他网络
// 里几乎不发数据，直连就会卡到超时。所以这里返回“同画质的全部候选”，由调用方
// 探测挑最快的一个，而不是固定取第一个。
QStringList pickHlsUrls(const QJsonArray& formats, int maxHeight)
{
    const int heightLimit = maxHeight > 0 ? qBound(144, maxHeight, 2160) : 0;
    struct Candidate {
        QString url;
        int height;
    };
    QVector<Candidate> candidates;
    QSet<QString> seen;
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
        if (!hls || seen.contains(url))
            continue;
        seen.insert(url);

        // 部分格式不带 height，按 360p 保守参与比较。
        int height = format.value(QStringLiteral("height")).toInt();
        if (height <= 0)
            height = 360;
        candidates.append({url, height});
    }
    if (candidates.isEmpty())
        return {};

    // 稳定排序：画质高的在前，同画质保持 yt-dlp 给出的顺序（第一个通常最快）。
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Candidate& a, const Candidate& b) {
                         return a.height > b.height;
                     });

    QStringList urls;
    if (heightLimit > 0) {
        for (const Candidate& candidate : candidates) {
            if (candidate.height <= heightLimit)
                urls.append(candidate.url);
        }
        if (!urls.isEmpty())
            return urls;
        // 全部超出限制时退回最低画质那一档，避免直接失败。
        const int lowest = candidates.last().height;
        for (const Candidate& candidate : std::as_const(candidates)) {
            if (candidate.height == lowest)
                urls.append(candidate.url);
        }
        return urls;
    }

    const int best = candidates.first().height;
    for (const Candidate& candidate : std::as_const(candidates)) {
        if (candidate.height == best)
            urls.append(candidate.url);
    }
    return urls;
}

// 浏览器 Cookie 库读不出来（Chrome/Edge 正在运行、DPAPI 解密失败等）。
// 这类错误要单独提示，否则用户会误以为还是平台登录限制。
bool looksCookieError(const QString& message)
{
    static const QStringList markers = {
        QStringLiteral("could not copy"),
        QStringLiteral("failed to decrypt"),
        QStringLiteral("dpapi"),
        QStringLiteral("cookie database"),
        QStringLiteral("moz_cookies"),
        QStringLiteral("cookies-from-browser"),
    };
    const QString lower = message.toLower();
    for (const QString& marker : markers) {
        if (lower.contains(marker))
            return true;
    }
    return false;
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
    if (isYouTubeHost(host)) {
        // YouTube 在国内无法直连，绝大多数“播不了”都是没走代理。
        return QStringLiteral("YouTube 解析失败：当前网络无法访问 YouTube。"
                              "请打开代理软件（Clash / v2rayN 等）后重试；"
                              "程序会自动探测本地代理端口，无需手动配置。");
    }
    if (host.endsWith(QStringLiteral("iqiyi.com")) || host.endsWith(QStringLiteral("iq.com"))) {
        return QStringLiteral("爱奇艺没有返回可播放的地址："
                              "该视频可能需要会员、已下架或仅限客户端观看。");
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
    // YouTube 的“Sign in to confirm you're not a bot”并不是会员限制，而是要求
    // 登录态校验：匿名解析被拒，但浏览器里登录后照常能看。这里给出可操作的说明，
    // 避免用户误以为只能在浏览器播放。
    if (isYouTubeHost(host)) {
        return QStringLiteral("该视频需要登录验证：YouTube 拒绝了匿名解析"
                              "（机器人检查）。可把浏览器导出的 cookies.txt 放到程序目录，"
                              "或更换代理节点后重试。");
    }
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
                                     "MatrixPlayer/1.0.4"));
    request.setRawHeader("Accept",
                         "text/html,application/xhtml+xml,application/vnd.apple.mpegurl,"
                         "video/*,*/*;q=0.8");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(12000);
    return request;
}

// ---------------------------------------------------------------------------
// 爱奇艺取流
//
// 现状（2026-12）：播放页是纯客户端渲染，普通 UA 拿到的 HTML 里没有播放数据，
// 所以 yt-dlp 报 “Can't find any video”；dash 接口又要求 vf / authKey 两个签名。
// 实测可行的路径是：
//   1) 用搜索引擎 UA 取服务端渲染页，从 Nuxt 压缩载荷里还原 tvid；
//   2) 自己算 vf / authKey 调 dash，响应里的 program.video[].m3u8 就是可播清单，
//      分片在 pcw-data.video.iqiyi.com 上，只认 Referer，不校验 Cookie。
// 会员 / 付费内容不会返回 m3u8，仍然只提示去原平台观看，不做任何绕过。
// ---------------------------------------------------------------------------

QString md5Hex(const QByteArray& data)
{
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Md5).toHex());
}

// 播放器给每个 vrs 请求追加的固定后缀：由常量表生成的 32 个字符，
// 与具体链接无关，原样照搬自 pcweb.wonder 里的 lN()。
QString iqiyiSalt(const QString& path)
{
    QString salted = path;
    for (int t = 0; t < 4; ++t) {
        for (int i = 0; i < 2; ++i) {
            for (int r = 0; r < 4; ++r) {
                int n = (70 * t + 677 * i + 21 * r + 87 * t * i * r + 59) % 30;
                n += n < 9 ? 48 : 88;
                salted.append(QChar(n));
            }
        }
    }
    return salted;
}

// 顶层逗号切分，跳过引号与转义，用于拆 Nuxt 载荷的实参表。
QStringList splitTopLevel(const QString& text)
{
    QStringList parts;
    QString current;
    QChar quote;
    bool escaped = false;
    for (const QChar ch : text) {
        if (escaped) {
            current.append(ch);
            escaped = false;
            continue;
        }
        if (ch == QLatin1Char('\\')) {
            current.append(ch);
            escaped = true;
            continue;
        }
        if (!quote.isNull()) {
            current.append(ch);
            if (ch == quote)
                quote = QChar();
            continue;
        }
        if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')) {
            quote = ch;
            current.append(ch);
            continue;
        }
        if (ch == QLatin1Char(',')) {
            parts.append(current.trimmed());
            current.clear();
            continue;
        }
        current.append(ch);
    }
    if (!current.trimmed().isEmpty())
        parts.append(current.trimmed());
    return parts;
}

// Nuxt 把页面数据压成 (function(a,b,…){…}(v1,v2,…))：字段值是变量名，
// 真正的数字在实参表里。这里还原 “变量名 → 实参” 的映射取值。
QString nuxtValue(const QString& html, const QString& key)
{
    static const QString marker = QStringLiteral("window.__NUXT__=(function(");
    const int start = html.indexOf(marker);
    if (start < 0)
        return QString();
    const int paramsStart = start + marker.size();
    const int paramsEnd = html.indexOf(QStringLiteral("){"), paramsStart);
    if (paramsEnd < 0)
        return QString();
    const QStringList params =
        html.mid(paramsStart, paramsEnd - paramsStart).split(QLatin1Char(','));
    const int argsOpen = html.lastIndexOf(QStringLiteral("}("));
    if (argsOpen < paramsEnd)
        return QString();
    const int argsClose = html.indexOf(QStringLiteral("))"), argsOpen);
    if (argsClose < 0)
        return QString();
    const QStringList args =
        splitTopLevel(html.mid(argsOpen + 2, argsClose - argsOpen - 2));

    const QRegularExpression ref(key + QStringLiteral(":([A-Za-z_$][A-Za-z0-9_$]*)"));
    const auto match = ref.match(html);
    if (!match.hasMatch())
        return QString();
    const QString token = match.captured(1);
    const int index = params.indexOf(token);
    if (index < 0 || index >= args.size())
        return QString();

    QString value = args.at(index).trimmed();
    if (value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"')))
        value = value.mid(1, value.size() - 2);
    if (value == QStringLiteral("void 0") || value == QStringLiteral("null"))
        return QString();
    return value;
}

// 播放页 <title> 形如 “《风生水起》电视剧第1集-全集高清…-爱奇艺”，取前两段做标题。
QString iqiyiPageTitle(const QString& html)
{
    static const QRegularExpression titleRe(
        QStringLiteral("<title[^>]*>([^<]*)</title>"), QRegularExpression::CaseInsensitiveOption);
    const auto match = titleRe.match(html);
    if (!match.hasMatch())
        return QString();
    QString title = match.captured(1).trimmed();
    title.remove(QStringLiteral("爱奇艺"));
    const int dash = title.indexOf(QLatin1Char('-'));
    if (dash > 0)
        title = title.left(dash);
    return title.trimmed();
}

// 专辑页没有 Nuxt 载荷，但埋点参数里 “aid=<albumId>” 反复出现，
// 出现次数最多的那个 aid 就是这个专辑自己的 id。
QString iqiyiAlbumIdFromHtml(const QString& html)
{
    static const QRegularExpression aidRe(QStringLiteral("aid=(\\d{10,})"));
    QHash<QString, int> counts;
    auto it = aidRe.globalMatch(html);
    while (it.hasNext()) {
        counts[it.next().captured(1)] += 1;
        if (counts.size() > 512)
            break;
    }
    QString best;
    int bestCount = 0;
    for (auto i = counts.cbegin(); i != counts.cend(); ++i) {
        if (i.value() > bestCount) {
            bestCount = i.value();
            best = i.key();
        }
    }
    return bestCount >= 3 ? best : QString();
}

// 专辑页（a_xxx.html）没有 Nuxt 载荷，只能从 JSON-LD 的 "episode":[{...}]
// 里按顺序拿到每一集的 /v_xxx.html 链接。
QStringList iqiyiEpisodeUrls(const QString& html)
{
    QStringList urls;
    QSet<QString> seen;

    static const QRegularExpression episodeRe(
        QStringLiteral("\"episode\"\\s*:\\s*\\[(.*?)\\]"),
        QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression linkRe(
        QStringLiteral("\"@id\"\\s*:\\s*\"[^\"]*?(/v_[0-9A-Za-z]+)\\.html"));

    QString block;
    const auto match = episodeRe.match(html);
    if (match.hasMatch()) {
        block = match.captured(1);
    } else {
        block = html; // 没有 JSON-LD 时退化为整页扫描
    }

    auto it = linkRe.globalMatch(block);
    while (it.hasNext()) {
        const QString path = it.next().captured(1);
        if (seen.contains(path))
            continue;
        seen.insert(path);
        urls.append(QStringLiteral("https://www.iqiyi.com") + path + QStringLiteral(".html"));
        if (urls.size() >= 500)
            break;
    }
    return urls;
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
    // 下载进程不跟随播放生命周期：退出时主动结束，避免 QProcess 析构时阻塞。
    if (m_saveProcess) {
        QProcess* process = m_saveProcess;
        m_saveProcess = nullptr;
        process->disconnect(this);
        terminateSiteProcess(process);
        process->deleteLater();
    }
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

    // 番剧 / 影视：/bangumi/play/ep123456（单集）或 ss123456（整季）。
    static const QRegularExpression bangumiRe(
        QStringLiteral("^/bangumi/play/((?:ep|ss)\\d+)/?$"));
    const auto bangumi = bangumiRe.match(url.path());
    if (bangumi.hasMatch())
        return QStringLiteral("https://www.bilibili.com/bangumi/play/") + bangumi.captured(1);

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
    // 分集列表里的链接自带 tvid：带上它可以省掉一次页面解析，
    // 直接进签名 dash；其他查询参数（埋点之类）仍然丢掉。
    const QString tvid = QUrlQuery(url).queryItemValue(QStringLiteral("tvid"));
    if (!tvid.isEmpty() && tvid.toLongLong() > 0) {
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("tvid"), tvid);
        cleaned.setQuery(query);
    }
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

// 检测本机装了哪些浏览器，供 YouTube 登录态导入使用。
QStringList UrlResolver::detectedCookieBrowsers()
{
    QStringList browsers;
    const QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
    if (!localAppData.isEmpty() &&
        QFileInfo(localAppData + QStringLiteral("/Google/Chrome/User Data")).isDir())
        browsers.append(QStringLiteral("chrome"));
    if (!localAppData.isEmpty() &&
        QFileInfo(localAppData + QStringLiteral("/Microsoft/Edge/User Data")).isDir())
        browsers.append(QStringLiteral("edge"));
    const QString roaming = qEnvironmentVariable("APPDATA");
    if (!roaming.isEmpty() &&
        QFileInfo(roaming + QStringLiteral("/Mozilla/Firefox/Profiles")).isDir())
        browsers.append(QStringLiteral("firefox"));
    return browsers;
}

QString UrlResolver::cookieBrowserLabel(const QString& browser)
{
    if (browser == QStringLiteral("chrome"))
        return QStringLiteral("Chrome");
    if (browser == QStringLiteral("edge"))
        return QStringLiteral("Edge");
    if (browser == QStringLiteral("firefox"))
        return QStringLiteral("Firefox");
    return browser;
}

// 记住用户选择的浏览器；之后的 YouTube 解析会自动带上它的登录态。
void UrlResolver::useBrowserCookies(const QString& browser)
{
    QSettings settings;
    if (browser.trimmed().isEmpty())
        settings.remove(QStringLiteral("cookies/browser"));
    else
        settings.setValue(QStringLiteral("cookies/browser"), browser.trimmed());
    settings.sync();
    // 之前的解析结果来自匿名请求，换登录态后作废。
    m_siteInfoCacheUrl.clear();
    m_siteInfoCache = QJsonObject();
    m_siteInfoCacheAtMs = 0;
}

// 导入用户手工导出的 cookies.txt，复制到可写的用户配置目录。
bool UrlResolver::importCookiesFile(const QString& sourcePath, QString* error)
{
    if (!isNetscapeCookieFile(sourcePath)) {
        if (error)
            *error = QStringLiteral("不是有效的 cookies.txt（需要 Netscape 格式）");
        return false;
    }
    const QString target = writableCookiesFile();
    if (target.isEmpty()) {
        if (error)
            *error = QStringLiteral("无法定位用户配置目录");
        return false;
    }
    if (QFileInfo(sourcePath).absoluteFilePath() != QFileInfo(target).absoluteFilePath()) {
        QDir().mkpath(QFileInfo(target).absolutePath());
        if (QFileInfo::exists(target))
            QFile::remove(target);
        if (!QFile::copy(sourcePath, target)) {
            if (error)
                *error = QStringLiteral("复制 Cookies 文件失败");
            return false;
        }
    }
    // 文件形式的 Cookies 优先，清掉浏览器登录态设置。
    QSettings().remove(QStringLiteral("cookies/browser"));
    m_siteInfoCacheUrl.clear();
    m_siteInfoCache = QJsonObject();
    m_siteInfoCacheAtMs = 0;
    return true;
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
    // 磁力链接交给 BT 引擎直接播放。
    if (text.trimmed().startsWith(QStringLiteral("magnet:"), Qt::CaseInsensitive))
        return true;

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
    m_mediaProxy.clear();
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
    if (m_tencentInfoReply) {
        m_tencentInfoReply->disconnect(this);
        m_tencentInfoReply->abort();
        m_tencentInfoReply->deleteLater();
        m_tencentInfoReply = nullptr;
    }
    if (m_iqiyiReply) {
        m_iqiyiReply->disconnect(this);
        m_iqiyiReply->abort();
        m_iqiyiReply->deleteLater();
        m_iqiyiReply = nullptr;
    }
    // 多源探测进行中被取消：断开所有探测请求，避免回调再走 finish()。
    if (m_mediaProbing) {
        m_mediaProbing = false;
        for (QNetworkReply* reply : std::as_const(m_mediaProbes)) {
            if (!reply)
                continue;
            reply->disconnect(this);
            reply->abort();
            reply->deleteLater();
        }
        m_mediaProbes.clear();
        m_mediaCandidates.clear();
        m_mediaProbesLeft = 0;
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
    if (!m_streamInfoPath.isEmpty() && QFileInfo::exists(m_streamInfoPath))
        QFile::remove(m_streamInfoPath);

    m_streamPartPath.clear();
    m_streamPath.clear();
    m_streamInfoPath.clear();
    m_streamVideoId.clear();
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

    // 上一次探测缓存的信息只服务于紧接着的播放解析，新的探测一律作废。
    m_siteInfoCacheUrl.clear();
    m_siteInfoCache = QJsonObject();
    m_siteInfoCacheAtMs = 0;

    // 新一次分集探测开始时，丢弃上一次还没回来的补标题请求。
    if (m_biliEpisodesReply) {
        m_biliEpisodesReply->disconnect(this);
        m_biliEpisodesReply->abort();
        m_biliEpisodesReply->deleteLater();
        m_biliEpisodesReply = nullptr;
    }
    m_biliEpisodesPageUrl.clear();
    m_biliEpisodesTitle.clear();
    m_biliEpisodes.clear();

    if (isTencentAlbumUrl(pageUrl)) {
        if (m_tencentEpisodesReply) {
            m_tencentEpisodesReply->abort();
            m_tencentEpisodesReply->deleteLater();
            m_tencentEpisodesReply = nullptr;
        }
        m_tencentEpisodesAlbumUrl = pageUrl;
        const QString cid = tencentAlbumId(pageUrl);
        const QString mobileUrl =
            QStringLiteral("https://m.v.qq.com/x/m/play?cid=%1").arg(cid);
        QNetworkReply* reply = m_network->get(makeRequest(QUrl(mobileUrl)));
        m_tencentEpisodesReply = reply;
        connect(reply, &QNetworkReply::finished, this,
                [this, reply] { handleTencentEpisodesReply(reply); });
        return;
    }

    // 爱奇艺先用服务端渲染页拿 albumId，再查专辑下的全部剧集。
    if (QUrl(pageUrl).host().toLower().endsWith(QStringLiteral("iqiyi.com"))) {
        // 带 tvid 的单集链接同样要能取到整部剧：查询参数对抓页面没有意义，去掉再抓。
        QString fetchUrl = pageUrl;
        const int queryPos = fetchUrl.indexOf(QLatin1Char('?'));
        if (queryPos > 0)
            fetchUrl.truncate(queryPos);
        m_iqiyiPageUrl = fetchUrl;
        m_iqiyiAlbumId.clear();
        m_iqiyiTitle.clear();
        m_iqiyiForEpisodes = true;
        QNetworkRequest request = makeRequest(QUrl(fetchUrl));
        request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Baiduspider"));
        QNetworkReply* reply = m_network->get(request);
        m_iqiyiReply = reply;
        connect(reply, &QNetworkReply::finished, this,
                [this, reply] { handleIQiyiPageReply(reply); });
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

    // 已知是单集的页面没有分集结构：直接回一条结果，省掉一次完整的
    // yt-dlp 提取（PyInstaller 每次启动都要先解压约 30MB，耗时以秒计）。
    // YouTube / 优酷 / 腾讯单集与 B 站番剧单集都属于这一类；
    // B 站普通视频仍要探测（可能是多 P），腾讯专辑页与爱奇艺已在上面单独处理。
    const auto emitSingleEpisode = [this, pageUrl] {
        Episode episode;
        episode.number = 1;
        episode.url = pageUrl;
        emit episodesReady(pageUrl, QString(), QList<Episode>{episode});
    };
    if (isYouTubeUrl(pageUrl) || isYoukuUrl(pageUrl) || isTencentUrl(pageUrl)) {
        emitSingleEpisode();
        return;
    }
    if (isBilibiliUrl(pageUrl)) {
        static const QRegularExpression bangumiEpisodeRe(
            QStringLiteral("^/bangumi/play/ep\\d+"));
        if (bangumiEpisodeRe.match(QUrl(pageUrl).path()).hasMatch()) {
            emitSingleEpisode();
            return;
        }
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
    appendCookieArgs(&episodeArgs, pageUrl);
    episodeArgs.append(proxyArgsFor(pageUrl));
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
        // 单视频（不是播放列表）的结果里已经带着完整格式列表，紧接着的播放解析
        // 可以直接复用，省掉一次同样的 yt-dlp 提取。
        if (entries.isEmpty() &&
            !info.value(QStringLiteral("formats")).toArray().isEmpty()) {
            m_siteInfoCacheUrl = pageUrl;
            m_siteInfoCache = info;
            m_siteInfoCacheAtMs = QDateTime::currentMSecsSinceEpoch();
        }
    }

    // B 站的分 P / 番剧条目在 --flat-playlist 结果里没有标题，
    // 先查公开接口补全，避免列表里出现一排空白行。
    if (!episodes.isEmpty() && isBilibiliUrl(pageUrl)) {
        bool hasTitle = false;
        for (const Episode& episode : std::as_const(episodes)) {
            if (!episode.title.trimmed().isEmpty()) {
                hasTitle = true;
                break;
            }
        }
        if (!hasTitle) {
            fetchBilibiliEpisodeTitles(pageUrl, title, episodes);
            return;
        }
    }

    emit episodesReady(pageUrl, title, episodes);
}

void UrlResolver::fetchBilibiliEpisodeTitles(const QString& pageUrl, const QString& title,
                                             const QList<Episode>& episodes)
{
    if (m_biliEpisodesReply) {
        m_biliEpisodesReply->disconnect(this);
        m_biliEpisodesReply->abort();
        m_biliEpisodesReply->deleteLater();
        m_biliEpisodesReply = nullptr;
    }

    // 页面本身（多 P / 番剧）就带编号；短链则从分集地址上取。
    BilibiliEpisodeRef ref = bilibiliEpisodeRef(pageUrl);
    if (ref.kind == BilibiliEpisodeRef::Kind::None && !episodes.isEmpty())
        ref = bilibiliEpisodeRef(episodes.first().url);
    if (ref.kind == BilibiliEpisodeRef::Kind::None) {
        emit episodesReady(pageUrl, title, episodes);
        return;
    }
    // 多 P 的标题按 ?p=N 对齐，只处理属于同一个视频的条目；
    // 合集里混着不同视频时保持 yt-dlp 的结果，避免张冠李戴。
    if (ref.kind == BilibiliEpisodeRef::Kind::Video) {
        for (const Episode& episode : std::as_const(episodes)) {
            const BilibiliEpisodeRef item = bilibiliEpisodeRef(episode.url);
            if (item.kind != ref.kind || item.id != ref.id) {
                emit episodesReady(pageUrl, title, episodes);
                return;
            }
        }
    }

    QString apiUrl;
    if (ref.kind == BilibiliEpisodeRef::Kind::Video) {
        apiUrl = ref.id.startsWith(QStringLiteral("av"))
                     ? QStringLiteral("https://api.bilibili.com/x/web-interface/view?aid=%1")
                           .arg(ref.id.mid(2))
                     : QStringLiteral("https://api.bilibili.com/x/web-interface/view?bvid=%1")
                           .arg(ref.id);
    } else if (ref.kind == BilibiliEpisodeRef::Kind::Season) {
        apiUrl = QStringLiteral("https://api.bilibili.com/pgc/view/web/season?season_id=%1")
                     .arg(ref.id);
    } else {
        // 单集链接同样返回整季，才能拿到同季每一集的名称。
        apiUrl = QStringLiteral("https://api.bilibili.com/pgc/view/web/season?ep_id=%1")
                     .arg(ref.id);
    }

    m_biliEpisodesPageUrl = pageUrl;
    m_biliEpisodesTitle = title;
    m_biliEpisodes = episodes;

    QNetworkRequest request = makeRequest(QUrl(apiUrl));
    request.setRawHeader("Accept", "application/json, text/plain, */*");
    request.setRawHeader("Referer", "https://www.bilibili.com/");
    QNetworkReply* reply = m_network->get(request);
    m_biliEpisodesReply = reply;
    connect(reply, &QNetworkReply::finished, this,
            [this, reply] { handleBilibiliEpisodeTitles(reply); });
}

void UrlResolver::handleBilibiliEpisodeTitles(QNetworkReply* reply)
{
    if (reply != m_biliEpisodesReply) {
        reply->deleteLater();
        return;
    }
    m_biliEpisodesReply = nullptr;

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool ok = reply->error() == QNetworkReply::NoError && status < 400;
    const QByteArray data = reply->readAll();
    reply->deleteLater();

    const QString pageUrl = m_biliEpisodesPageUrl;
    const QString title = m_biliEpisodesTitle;
    QList<Episode> episodes = m_biliEpisodes;
    m_biliEpisodesPageUrl.clear();
    m_biliEpisodesTitle.clear();
    m_biliEpisodes.clear();

    if (!ok || data.isEmpty()) {
        emit episodesReady(pageUrl, title, episodes);
        return;
    }

    const QJsonObject root = QJsonDocument::fromJson(data).object();
    // 普通投稿接口把数据放在 data，番剧接口放在 result。
    QJsonObject result = root.value(QStringLiteral("result")).toObject();
    if (result.isEmpty())
        result = root.value(QStringLiteral("data")).toObject();

    // 普通投稿：pages[].page 对应 ?p=N，名称为 part。
    QHash<int, QString> partNames;
    for (const QJsonValue& value : result.value(QStringLiteral("pages")).toArray()) {
        if (!value.isObject())
            continue;
        const QJsonObject page = value.toObject();
        const int number = page.value(QStringLiteral("page")).toInt();
        const QString part = page.value(QStringLiteral("part")).toString().trimmed();
        if (number > 0 && !part.isEmpty())
            partNames.insert(number, part);
    }

    // 番剧 / 影视：episodes[].id 对应 ep 编号，long_title 比 title（纯序号）更具体。
    QHash<QString, QString> episodeNames;
    QList<QString> orderedNames;
    for (const QJsonValue& value : result.value(QStringLiteral("episodes")).toArray()) {
        if (!value.isObject())
            continue;
        const QJsonObject item = value.toObject();
        QString name = item.value(QStringLiteral("long_title")).toString().trimmed();
        if (name.isEmpty())
            name = item.value(QStringLiteral("title")).toString().trimmed();
        if (name.isEmpty())
            continue;
        orderedNames.append(name);
        const qint64 id = item.value(QStringLiteral("id")).toVariant().toLongLong();
        if (id > 0)
            episodeNames.insert(QString::number(id), name);
    }

    int orderedIndex = 0;
    for (Episode& episode : episodes) {
        if (!episode.title.trimmed().isEmpty())
            continue;
        const BilibiliEpisodeRef ref = bilibiliEpisodeRef(episode.url);
        if (ref.kind == BilibiliEpisodeRef::Kind::Video) {
            const QString name = partNames.value(bilibiliPartNumber(QUrl(episode.url)));
            if (!name.isEmpty())
                episode.title = name;
        } else if (ref.kind == BilibiliEpisodeRef::Kind::Episode) {
            const QString name = episodeNames.value(ref.id);
            if (!name.isEmpty())
                episode.title = name;
        } else if (orderedIndex < orderedNames.size()) {
            // 地址里没有编号（极少数整季条目）：按接口返回顺序对齐。
            episode.title = orderedNames.at(orderedIndex);
        }
        ++orderedIndex;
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
    appendCookieArgs(&titleArgs, pageUrl);
    titleArgs.append(proxyArgsFor(pageUrl));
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

void UrlResolver::resolveIQiyi(const QString& pageUrl)
{
    m_iqiyiPageUrl = pageUrl;
    m_iqiyiTvId.clear();
    m_iqiyiAlbumId.clear();
    m_iqiyiTitle.clear();
    m_iqiyiDurationMs = 0;
    m_iqiyiForEpisodes = false;

    // 分集列表里点开的链接自带 tvid，省掉一次页面解析。
    const QUrlQuery query{QUrl(pageUrl)};
    const QString hint = query.queryItemValue(QStringLiteral("tvid"));
    if (!hint.isEmpty() && hint.toLongLong() > 0) {
        m_iqiyiTvId = hint;
        requestIQiyiDash();
        return;
    }

    emit statusMessage(QStringLiteral("正在解析爱奇艺视频…"));
    QNetworkRequest request = makeRequest(QUrl(pageUrl));
    // 普通 UA 只会拿到空壳页面；搜索引擎 UA 才返回带数据的服务端渲染版。
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Baiduspider"));
    QNetworkReply* reply = m_network->get(request);
    m_iqiyiReply = reply;
    connect(reply, &QNetworkReply::finished, this,
            [this, reply] { handleIQiyiPageReply(reply); });
}

void UrlResolver::handleIQiyiPageReply(QNetworkReply* reply)
{
    if (reply != m_iqiyiReply) {
        reply->deleteLater();
        return;
    }
    m_iqiyiReply = nullptr;
    const QString html = QString::fromUtf8(reply->readAll());
    const QNetworkReply::NetworkError error = reply->error();
    reply->deleteLater();

    if (error != QNetworkReply::NoError || html.isEmpty()) {
        emit failed(siteFailureMessage(m_iqiyiPageUrl));
        return;
    }

    m_iqiyiTvId = nuxtValue(html, QStringLiteral("tvId"));
    m_iqiyiAlbumId = nuxtValue(html, QStringLiteral("albumId"));
    if (m_iqiyiAlbumId.isEmpty())
        m_iqiyiAlbumId = iqiyiAlbumIdFromHtml(html);
    if (m_iqiyiTitle.isEmpty())
        m_iqiyiTitle = iqiyiPageTitle(html);

    // 分集探测：专辑页本身没有 tvid，但 JSON-LD 里按顺序列了每集链接。
    if (m_iqiyiForEpisodes) {
        m_iqiyiForEpisodes = false;
        if (!m_iqiyiAlbumId.isEmpty()) {
            fetchIQiyiEpisodes(m_iqiyiPageUrl);
            return;
        }
        QList<Episode> episodes;
        int number = 0;
        for (const QString& url : iqiyiEpisodeUrls(html)) {
            Episode episode;
            episode.number = ++number;
            episode.title = QStringLiteral("第 %1 集").arg(number);
            episode.url = url;
            episodes.append(episode);
            if (episodes.size() >= 500)
                break;
        }
        emit episodesReady(m_iqiyiPageUrl, m_iqiyiTitle, episodes);
        return;
    }

    if (m_iqiyiTvId.isEmpty()) {
        emit failed(siteFailureMessage(m_iqiyiPageUrl));
        return;
    }

    requestIQiyiDash();
}

void UrlResolver::requestIQiyiDash()
{
    const QString tm = QString::number(QDateTime::currentMSecsSinceEpoch());
    const QString kuid = md5Hex(QByteArray::number(QDateTime::currentMSecsSinceEpoch()) +
                                QByteArray::number(QRandomGenerator::global()->generate()));
    // authKey = md5(md5(uid) + tm + tvid)，游客 uid 为空。
    const QString authKey = md5Hex((md5Hex(QByteArray()) + tm + m_iqiyiTvId).toUtf8());
    const QString bop = QString::fromLatin1(QUrl::toPercentEncoding(
        QStringLiteral("{\"version\":\"10.0\",\"dfp\":\"\",\"b_ft1\":60}")));

    const auto enc = [](const QString& value) {
        return QString::fromLatin1(QUrl::toPercentEncoding(value));
    };
    QStringList parts;
    const auto add = [&parts, &enc](const char* key, const QString& value) {
        parts.append(QString::fromLatin1(key) + QLatin1Char('=') + enc(value));
    };
    add("tvid", m_iqiyiTvId);
    add("bid", QStringLiteral("500"));
    add("vid", QString());
    add("src", QStringLiteral("01010031010000000000"));
    add("vt", QStringLiteral("0"));
    add("rs", QStringLiteral("1"));
    add("uid", QString());
    add("ori", QStringLiteral("pcw"));
    add("ps", QStringLiteral("0"));
    add("k_uid", kuid);
    add("pt", QStringLiteral("0"));
    add("d", QStringLiteral("0"));
    add("s", QString());
    add("lid", QStringLiteral("undefined"));
    add("cf", QStringLiteral("0"));
    add("ct", QStringLiteral("0"));
    add("authKey", authKey);
    add("k_tag", QStringLiteral("1"));
    add("dfp", QString());
    add("locale", QStringLiteral("zh_cn"));
    add("up", QString());
    add("qd_v", QStringLiteral("a1"));
    add("tm", tm);
    add("ppt", QStringLiteral("0"));
    add("k_ft1", QStringLiteral("706436220846084"));
    add("k_ft4", QStringLiteral("1170017879597060"));
    add("k_ft5", QStringLiteral("17592337039361"));
    add("k_ft7", QStringLiteral("26422940794884"));
    add("k_ftx2", QStringLiteral("g"));
    const QString frameRate = QStringLiteral("120_120_120_120_120_120");
    add("fr_300", frameRate);
    add("fr_500", frameRate);
    add("fr_600", frameRate);
    add("fr_800", frameRate);
    add("bop", bop);
    add("sr", QStringLiteral("1"));
    add("ost", QStringLiteral("0"));

    const QString query = parts.join(QLatin1Char('&'));
    const QString vf = md5Hex(iqiyiSalt(QStringLiteral("/dash?") + query).toUtf8());

    const QUrl url(QStringLiteral("https://cache.video.iqiyi.com/dash?") + query +
                   QStringLiteral("&vf=") + vf);
    QNetworkRequest request = makeRequest(url);
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
                                     "AppleWebKit/537.36 (KHTML, like Gecko) "
                                     "Chrome/131.0.0.0 Safari/537.36"));
    request.setRawHeader("Referer", "https://www.iqiyi.com/");
    request.setRawHeader("Accept", "application/json, text/javascript");

    QNetworkReply* reply = m_network->get(request);
    m_iqiyiReply = reply;
    connect(reply, &QNetworkReply::finished, this,
            [this, reply] { handleIQiyiDashReply(reply); });
}

void UrlResolver::handleIQiyiDashReply(QNetworkReply* reply)
{
    if (reply != m_iqiyiReply) {
        reply->deleteLater();
        return;
    }
    m_iqiyiReply = nullptr;
    const QByteArray data = reply->readAll();
    const QNetworkReply::NetworkError error = reply->error();
    reply->deleteLater();

    if (error != QNetworkReply::NoError || data.isEmpty()) {
        emit failed(siteFailureMessage(m_iqiyiPageUrl));
        return;
    }

    const QJsonObject root = QJsonDocument::fromJson(data).object();
    const QJsonObject envelope = root.value(QStringLiteral("data")).toObject();
    const QJsonArray videos = envelope.value(QStringLiteral("program"))
                                  .toObject()
                                  .value(QStringLiteral("video"))
                                  .toArray();

    // 免费集只有一档带 m3u8；会员集这个字段是空的。
    QString playlist;
    qint64 durationMs = 0;
    for (const QJsonValue& value : videos) {
        const QJsonObject video = value.toObject();
        const QString candidate = video.value(QStringLiteral("m3u8")).toString();
        if (candidate.isEmpty())
            continue;
        playlist = candidate;
        durationMs = qRound64(video.value(QStringLiteral("duration")).toDouble() * 1000.0);
        break;
    }

    if (playlist.isEmpty()) {
        emit failed(QStringLiteral("爱奇艺没有返回可播放地址：该集可能需要会员、"
                                   "已下架或仅限客户端观看。"));
        return;
    }

    // 清单里的分片是绝对地址，存成本地文件交给 FFmpeg 的 HLS 解复用即可，
    // 这样进度条有总时长、也能拖动。
    const QString dir = siteCacheDir();
    const QString path = dir + QStringLiteral("/iqiyi_") + m_iqiyiTvId +
                         QStringLiteral(".m3u8");
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit failed(QStringLiteral("无法写入爱奇艺播放清单缓存。"));
        return;
    }
    file.write(playlist.toUtf8());
    file.close();

    m_preview.title = m_iqiyiTitle.isEmpty()
                          ? QStringLiteral("爱奇艺视频")
                          : m_iqiyiTitle;
    m_preview.durationMs = durationMs;
    m_preview.finalUrl = path;
    m_preview.isMedia = true;
    m_sitePageUrl.clear();
    finish();
}

void UrlResolver::fetchIQiyiEpisodes(const QString& pageUrl)
{
    if (m_iqiyiAlbumId.isEmpty()) {
        emit episodesReady(pageUrl, QString(), QList<Episode>{});
        return;
    }

    const QString url =
        QStringLiteral("https://pcw-api.iqiyi.com/albums/album/avlistinfo?aid=") +
        m_iqiyiAlbumId + QStringLiteral("&page=1&size=120");
    QNetworkRequest request = makeRequest(QUrl(url));
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
                                     "AppleWebKit/537.36 (KHTML, like Gecko) "
                                     "Chrome/131.0.0.0 Safari/537.36"));
    request.setRawHeader("Referer", "https://www.iqiyi.com/");

    QNetworkReply* reply = m_network->get(request);
    m_iqiyiReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, pageUrl] {
        if (reply != m_iqiyiReply) {
            reply->deleteLater();
            return;
        }
        m_iqiyiReply = nullptr;
        const QByteArray data = reply->readAll();
        const QNetworkReply::NetworkError error = reply->error();
        reply->deleteLater();

        QList<Episode> episodes;
        if (error == QNetworkReply::NoError) {
            const QJsonObject envelope =
                QJsonDocument::fromJson(data).object().value(QStringLiteral("data")).toObject();
            const QJsonArray list =
                envelope.value(QStringLiteral("epsodelist")).toArray();
            int number = 0;
            for (const QJsonValue& value : list) {
                const QJsonObject item = value.toObject();
                // 接口里的 tvId 是 JSON 数字，直接 toString() 会得到空串，整列都会被跳过。
                const QJsonValue tvValue = item.value(QStringLiteral("tvId"));
                const QString tvId =
                    tvValue.isDouble()
                        ? QString::number(tvValue.toVariant().toLongLong())
                        : tvValue.toString().trimmed();
                const QString vid = item.value(QStringLiteral("vid")).toString();
                const QString playUrl = item.value(QStringLiteral("playUrl")).toString();
                if (tvId.isEmpty() || (vid.isEmpty() && playUrl.isEmpty()))
                    continue;
                ++number;
                Episode episode;
                episode.number = number;
                episode.title = item.value(QStringLiteral("name")).toString().trimmed();
                if (episode.title.isEmpty())
                    episode.title = QStringLiteral("第 %1 集").arg(number);
                // tvid 直接带在链接上，点开时不必再解析一次页面。
                if (!playUrl.isEmpty()) {
                    episode.url = playUrl;
                    if (episode.url.startsWith(QStringLiteral("http://")))
                        episode.url.replace(0, 7, QStringLiteral("https://"));
                } else {
                    episode.url = QStringLiteral("https://www.iqiyi.com/v_") + vid +
                                  QStringLiteral(".html");
                }
                episode.url += QStringLiteral("?tvid=") + tvId;
                episodes.append(episode);
                if (episodes.size() >= 500)
                    break;
            }
        }
        emit episodesReady(pageUrl, m_iqiyiTitle, episodes);
    });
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
    // 带单集编号的 /x/cover/<cid>/<vid>.html 走下面的单集路径，避免永远播第一集。
    if (isTencentAlbumUrl(pageUrl) && tencentVidFromUrl(pageUrl).isEmpty()) {
        resolveTencentAlbum(pageUrl);
        return;
    }

    // 爱奇艺走独立的取流路径（页面 + 签名 dash），iq.com 国际站仍交给 yt-dlp。
    if (QUrl(pageUrl).host().toLower().endsWith(QStringLiteral("iqiyi.com"))) {
        resolveIQiyi(pageUrl);
        return;
    }

    // 腾讯单集：先走官方 getinfo 拿带 vkey 的地址。
    // yt-dlp 给出的是不带 vkey 的 m3u8，CDN 对这种请求限速到 1KB/s 以下，
    // 表现就是清单秒回、画面永远不出来；getinfo 的地址实测能跑满带宽。
    if (isTencentHost(QUrl(pageUrl).host()) && !m_tencentSkipInfo) {
        const QString vid = tencentVidFromUrl(pageUrl);
        if (!vid.isEmpty()) {
            resolveTencentStream(pageUrl, vid);
            return;
        }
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

    // 分集探测刚跑过同一条链接：结果里的格式列表仍然有效，直接进入播放决策，
    // 不再为同一份信息启动一次 yt-dlp。超过 20 秒的缓存视为过期（CDN 签名可能失效）。
    constexpr qint64 kInfoCacheTtlMs = 20000;
    if (!m_siteInfoCacheUrl.isEmpty() && m_siteInfoCacheUrl == pageUrl &&
        QDateTime::currentMSecsSinceEpoch() - m_siteInfoCacheAtMs < kInfoCacheTtlMs) {
        const QJsonObject cached = m_siteInfoCache;
        m_siteInfoCacheUrl.clear();
        m_siteInfoCache = QJsonObject();
        m_siteInfoCacheAtMs = 0;
        applySiteInfo(cached, pageUrl);
        return;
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
    appendCookieArgs(&infoArgs, pageUrl);
    infoArgs.append(proxyArgsFor(pageUrl));
    process->start(program, infoArgs);
}

// 腾讯单集取流：getinfo 返回 fn（文件名）、fvkey（播放凭证）和一组 CDN 目录，
// 拼成 "<cdn>/<fn>?vkey=<fvkey>" 就是浏览器实际播放的地址。它支持 Range，
// 交给 FFmpeg 直接播即可边下边看、可拖动，不需要下载合并。
void UrlResolver::resolveTencentStream(const QString& pageUrl, const QString& vid)
{
    m_tencentInfoPageUrl = pageUrl;
    m_tencentInfoVid = vid;
    m_tencentInfoDefn = tencentDefnForHeight(m_maxHeight);
    m_tencentInfoRetried = false;
    emit statusMessage(QStringLiteral("正在读取腾讯视频…"));
    requestTencentInfo(m_tencentInfoDefn);
}

void UrlResolver::requestTencentInfo(const QString& defn)
{
    const QString url =
        QStringLiteral("https://vv.video.qq.com/getinfo?vids=%1&platform=101001"
                       "&charge=0&otype=json&defn=%2&defnpayver=1")
            .arg(m_tencentInfoVid, defn);
    QNetworkRequest request = makeRequest(QUrl(url));
    // 不带登录态时 getinfo 只返回试看片段；用户导入过 cookies.txt 就带上，
    // 有观看权限（含会员 / 付费）的账号才能拿到完整视频。
    const QString cookie = cookieHeaderForHost(QStringLiteral("vv.video.qq.com"));
    if (!cookie.isEmpty())
        request.setRawHeader("Cookie", cookie.toUtf8());
    QNetworkReply* reply = m_network->get(request);
    m_tencentInfoReply = reply;
    connect(reply, &QNetworkReply::finished, this,
            [this, reply] { handleTencentInfoReply(reply); });
}

void UrlResolver::handleTencentInfoReply(QNetworkReply* reply)
{
    if (reply != m_tencentInfoReply) {
        reply->deleteLater();
        return;
    }
    m_tencentInfoReply = nullptr;

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool ok = reply->error() == QNetworkReply::NoError && status < 400;
    const QByteArray data = reply->readAll();
    reply->deleteLater();

    QStringList sources;
    QString title;
    qint64 durationMs = 0;
    int previewSeconds = 0;
    if (ok && !data.isEmpty()) {
        // 返回体是 "QZOutputJson={...};"，前面带一段赋值语句，末尾还会补一个分号。
        // 只截掉前缀不够：JSON 后面的 ";" 会让 fromJson 报 Extra data，整次解析失效，
        // 于是静默回落到 yt-dlp 那条被限速的 m3u8（表现就是画面永远不出来）。
        // 这里前后都裁到 JSON 本体再解析。
        const int eq = data.indexOf('=');
        QByteArray body = eq >= 0 ? data.mid(eq + 1) : data;
        const int firstBrace = body.indexOf('{');
        if (firstBrace > 0)
            body = body.mid(firstBrace);
        const int lastBrace = body.lastIndexOf('}');
        if (lastBrace >= 0)
            body.truncate(lastBrace + 1);

        QJsonParseError parseError{};
        const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
        if (parseError.error == QJsonParseError::NoError && document.isObject()) {
            const QJsonObject root = document.object();
            // preview 是可播放的秒数：完整可看时等于视频总时长（短视频就是这么返回的），
            // 未登录 / 无观看权限时会固定成 180 左右，CDN 也只提供前约 3 分 25 秒的数据。
            previewSeconds = root.value(QStringLiteral("preview")).toInt();
            const QJsonArray videos = root.value(QStringLiteral("vl")).toObject()
                                          .value(QStringLiteral("vi")).toArray();
            if (root.value(QStringLiteral("em")).toInt() == 0 && !videos.isEmpty()) {
                const QJsonObject video = videos.first().toObject();
                const QString fileName = video.value(QStringLiteral("fn")).toString();
                const QString vkey = video.value(QStringLiteral("fvkey")).toString();
                const int bitrate = video.value(QStringLiteral("br")).toInt();
                durationMs = video.value(QStringLiteral("totalduration")).toVariant().toLongLong();
                title = video.value(QStringLiteral("ti")).toString().trimmed();
                const QJsonArray hosts = video.value(QStringLiteral("ul")).toObject()
                                             .value(QStringLiteral("ui")).toArray();
                if (!fileName.isEmpty() && !vkey.isEmpty()) {
                    for (const QJsonValue& item : hosts) {
                        const QString base = item.toObject().value(QStringLiteral("url")).toString();
                        if (base.isEmpty())
                            continue;
                        sources.append(QStringLiteral("%1%2?vkey=%3&br=%4&platform=101001&fmt=mp4")
                                           .arg(base, fileName, vkey, QString::number(bitrate)));
                    }
                }
            }
        }
    }

    if (sources.isEmpty()) {
        // 目标画质拿不到（会员 / 付费 / 接口变动）：先降一档再试，仍失败就回落 yt-dlp。
        if (!m_tencentInfoRetried && m_tencentInfoDefn != QStringLiteral("hd")) {
            m_tencentInfoRetried = true;
            m_tencentInfoDefn = QStringLiteral("hd");
            requestTencentInfo(m_tencentInfoDefn);
            return;
        }
        m_tencentSkipInfo = true;
        resolveSite(m_tencentInfoPageUrl);
        m_tencentSkipInfo = false;
        return;
    }

    // 专辑页只是中转：请求地址还原成专辑链接，播放列表里的标题映射才不会错位；
    // 标题也优先用专辑页里的剧名，ti 只是当前这一集的集名。
    const bool fromAlbum = !m_tencentOriginalUrl.isEmpty();
    QString displayTitle = (fromAlbum && !m_tencentAlbumTitle.isEmpty()) ? m_tencentAlbumTitle
                                                                        : title;
    if (!displayTitle.isEmpty())
        m_preview.title = displayTitle;
    if (fromAlbum) {
        m_preview.requestedUrl = m_tencentOriginalUrl;
        m_tencentOriginalUrl.clear();
    }

    // 试看限制：preview 是可播放秒数，受限时固定为 180，而 CDN 实测给到约 205 秒。
    // 多留 30 秒余量，避免把 3 分钟出头、本来就能完整播放的短视频误判成试看。
    // 播放器继续播也只会在这个位置停住，用户会以为是播放器故障，这里直接说明原因，
    // 并提供导入 cookies.txt 后重试的入口。
    if (previewSeconds > 0 &&
        durationMs > static_cast<qint64>(previewSeconds) * 1000 + 30000) {
        m_sitePageUrl.clear();
        m_preview.restricted = true;
        m_preview.isMedia = false;
        m_preview.finalUrl = m_tencentInfoPageUrl;
        m_preview.durationMs = durationMs;
        if (findCookiesFile().isEmpty()) {
            m_preview.notice =
                QStringLiteral("该内容需在原平台观看：腾讯视频对未登录请求只提供约 3 分钟的"
                               "试看片段。请点「使用 Cookies 重试」导入登录腾讯视频后的 "
                               "cookies.txt，即可播放完整视频。");
        } else {
            m_preview.notice =
                QStringLiteral("该内容需在原平台观看：当前 Cookies 对应的腾讯视频账号"
                               "没有该内容的观看权限（会员 / 付费），请登录有权限的账号后"
                               "重新导出 cookies.txt。");
        }
        finish();
        return;
    }

    if (sources.size() == 1) {
        m_sitePageUrl.clear();
        m_preview.finalUrl = sources.first();
        m_preview.isMedia = true;
        m_preview.durationMs = durationMs;
        finish();
        return;
    }
    probeMediaSources(sources, durationMs);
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

void UrlResolver::handleTencentEpisodesReply(QNetworkReply* reply)
{
    if (reply != m_tencentEpisodesReply) {
        reply->deleteLater();
        return;
    }
    m_tencentEpisodesReply = nullptr;

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool ok = reply->error() == QNetworkReply::NoError && status < 400;
    const QByteArray data = reply->readAll();
    reply->deleteLater();

    const QString albumUrl = m_tencentEpisodesAlbumUrl;
    m_tencentEpisodesAlbumUrl.clear();
    QList<Episode> episodes;
    QString title;
    if (ok && !data.isEmpty()) {
        const QString html = QString::fromUtf8(data);
        title = tencentPageTitle(html);
        QStringList ids = tencentEpisodeIdsFromHtml(html);
        // video_ids 末尾常跟几集彩蛋/预告，按 episode_all 截断成正片。
        const int total = tencentEpisodeTotalFromHtml(html);
        if (total > 0 && ids.size() > total)
            ids = ids.mid(0, total);
        const QString cid = tencentAlbumId(albumUrl);
        int number = 0;
        for (const QString& id : ids) {
            Episode episode;
            episode.number = ++number;
            episode.title = QStringLiteral("第%1集").arg(number, 2, 10, QLatin1Char('0'));
            // 用 /x/cover/<cid>/<vid>.html 的写法：和用户粘贴的地址同构，
            // 播放器按地址回查分集时能直接命中。
            episode.url =
                cid.isEmpty()
                    ? QStringLiteral("https://v.qq.com/x/page/%1.html").arg(id)
                    : QStringLiteral("https://v.qq.com/x/cover/%1/%2.html").arg(cid, id);
            episodes.append(episode);
        }
    }
    emit episodesReady(albumUrl, title, episodes);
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
        // 浏览器 Cookie 读不出来时给出针对性的处理办法，别让用户以为是平台限制。
        if (looksCookieError(errorText)) {
            m_preview.restricted = true;
            m_preview.title = QStringLiteral("%1 视频").arg(siteName(pageUrl));
            m_preview.notice =
                QStringLiteral("读取浏览器 Cookies 失败：请完全退出 Chrome / Edge"
                               "（包括后台进程）后重试，或改用「导入 cookies.txt 文件」。");
            m_preview.finalUrl = pageUrl;
            finish();
            return;
        }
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

    applySiteInfo(document.object(), pageUrl);
}

// yt-dlp 的解析结果 → 播放地址。正常解析与分集探测缓存都走这里，
// 保证两条入口的行为完全一致。
void UrlResolver::applySiteInfo(const QJsonObject& info, const QString& pageUrl)
{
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
    const bool youtube = isYouTubeHost(QUrl(pageUrl).host());
    const QJsonArray formats = info.value(QStringLiteral("formats")).toArray();
    // 短链（b23.tv）拿不到视频号，这里用解析结果里的 id 兜底。
    QString videoId = siteCacheId(QUrl(pageUrl));
    if (videoId.isEmpty()) {
        videoId = info.value(QStringLiteral("id")).toString().trimmed();
        static const QRegularExpression unsafeChars(QStringLiteral("[^0-9A-Za-z._-]"));
        videoId.remove(unsafeChars);
    }

    if (!forceDownload) {
        // googlevideo 的地址带出口 IP 签名，FFmpeg 必须走解析时的同一个代理；
        // 连代理都没有时直连只会拿到 5xx，改走下载路径，才能给出可读的失败提示。
        const QString proxy = youtube ? detectOutboundProxy() : QString();
        if (!youtube || !proxy.isEmpty()) {
            const QString streamUrl = pickStreamUrl(formats, m_maxHeight);
            if (!streamUrl.isEmpty()) {
                m_mediaProxy = proxy;
                m_sitePageUrl.clear();
                m_preview.finalUrl = streamUrl;
                m_preview.isMedia = true;
                finish();
                return;
            }
        }
        // YouTube 现在只给分流（没有 https 合流格式）：用 ffmpeg 把视频流与音频流
        // remux 成 mkv 管道播放，仍然边收边播，不必等整段下载完成。
        // 画质按“自动 = 480p”换算，与下载路径的选择器保持一致。
        if (youtube && !videoId.isEmpty()) {
            const SplitStreams split =
                pickSplitStreams(formats, effectiveSiteHeight(m_maxHeight));
            if (!split.video.isEmpty() && !split.audio.isEmpty() &&
                !findFfmpegExecutable().isEmpty()) {
                m_mediaProxy = proxy;
                startYouTubeRemux(pageUrl, videoId, split.video, split.audio, durationMs);
                return;
            }
        }
    } else if (tencent) {
        const QStringList sources = pickHlsUrls(formats, m_maxHeight);
        if (sources.size() == 1) {
            m_sitePageUrl.clear();
            m_preview.finalUrl = sources.first();
            m_preview.isMedia = true;
            m_preview.durationMs = durationMs;
            finish();
            return;
        }
        if (sources.size() > 1) {
            // 同一画质有多个 CDN 源：先探测再决定，避免选中不通的域名。
            probeMediaSources(sources, durationMs);
            return;
        }
    }

    // 只有分离的音视频流（DASH）：下载后合并到本地缓存再播放。
    if (videoId.isEmpty()) {
        m_sitePageUrl.clear();
        emit failed(QStringLiteral("无法获取视频编号，请在原平台观看"));
        return;
    }
    startSiteStream(pageUrl, videoId, durationMs, info);
}

// 多 CDN 探测：并发对每个候选清单发一个 2KB 的 Range 请求，谁先回来用谁。
// 腾讯同一集会在 omexts / smtcdns / apdcdn 上各挂一份，某些网络里其中几个域名
// 几乎不发数据，固定取第一个就会一直卡在“正在打开”。
void UrlResolver::probeMediaSources(const QStringList& candidates, qint64 durationMs)
{
    m_mediaCandidates = candidates;
    m_mediaProbeDurationMs = durationMs;
    m_mediaBestUrl.clear();
    m_mediaBestMs = -1;
    m_mediaProbesLeft = candidates.size();
    m_mediaProbing = true;
    m_mediaProbes.clear();

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const QString& url : std::as_const(m_mediaCandidates)) {
        QNetworkRequest request{QUrl(url)};
        request.setHeader(QNetworkRequest::UserAgentHeader,
                          QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
                                         "AppleWebKit/537.36 (KHTML, like Gecko) "
                                         "Chrome/131.0.0.0 Safari/537.36"));
        request.setRawHeader("Referer", "https://v.qq.com/");
        request.setRawHeader("Origin", "https://v.qq.com");
        request.setRawHeader("Range", "bytes=0-2047");
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             QNetworkRequest::NoLessSafeRedirectPolicy);
        request.setTransferTimeout(4000);
        QNetworkReply* reply = m_network->get(request);
        m_mediaProbes.append(reply);
        connect(reply, &QNetworkReply::finished, this,
                [this, reply, url, now] { handleMediaProbeFinished(reply, url, now); });
    }
    // 兜底：探测最多占用 4.5 秒，到点就用已拿到的结果收尾。
    QTimer::singleShot(4500, this, [this] {
        if (m_mediaProbing)
            finishMediaProbe();
    });
}

void UrlResolver::handleMediaProbeFinished(QNetworkReply* reply, const QString& url,
                                         qint64 startedMs)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool ok = reply->error() == QNetworkReply::NoError && status < 400;
    m_mediaProbes.removeAll(reply);
    reply->deleteLater();
    if (!m_mediaProbing)
        return;

    if (ok) {
        // 谁先回来谁就是最快的，拿到第一个成功结果立刻收尾；
        // 不必等其余候选（其中一个域名卡住时，之前要白等最多 4.5 秒）。
        m_mediaBestMs = QDateTime::currentMSecsSinceEpoch() - startedMs;
        m_mediaBestUrl = url;
        finishMediaProbe();
        return;
    }
    if (--m_mediaProbesLeft <= 0)
        finishMediaProbe();
}

void UrlResolver::finishMediaProbe()
{
    if (!m_mediaProbing)
        return;
    m_mediaProbing = false;
    for (QNetworkReply* reply : std::as_const(m_mediaProbes)) {
        if (!reply)
            continue;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    m_mediaProbes.clear();
    m_mediaProbesLeft = 0;

    // 全部探测失败时仍用第一个候选，让播放器那边给出具体错误。
    const QString chosen = !m_mediaBestUrl.isEmpty() ? m_mediaBestUrl : m_mediaCandidates.value(0);
    m_mediaCandidates.clear();
    if (chosen.isEmpty()) {
        m_sitePageUrl.clear();
        emit failed(QStringLiteral("腾讯视频没有给出可播放的地址，请稍后重试"));
        return;
    }
    m_sitePageUrl.clear();
    m_preview.finalUrl = chosen;
    m_preview.isMedia = true;
    m_preview.durationMs = m_mediaProbeDurationMs;
    finish();
}

// 边下边播：yt-dlp 用「下载 + 合并后写到标准输出」的方式工作，
// 我们一边把数据落盘成缓存文件，一边通过本地 HTTP 交给 FFmpeg。
// 缓冲到 1.5MB 左右就开播，不再等整段下载 / 合并完成。
void UrlResolver::startSiteStream(const QString& pageUrl, const QString& videoId,
                                  qint64 durationMs, const QJsonObject& info)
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
    m_streamVideoId = videoId;
    m_streamTitle = m_preview.title;
    m_streamDurationMs = durationMs;
    m_streamBytes = 0;
    m_streamReadyEmitted = false;
    m_streamLastReportedMb = -1;
    m_streamPath = path;
    // 有完整解析结果时落盘成 JSON，交给 yt-dlp 的 --load-info-json，
    // 下载阶段不必再提取一次（一次提取通常要启动并解压整个 yt-dlp）。
    m_streamInfoPath.clear();
    if (!info.isEmpty()) {
        m_streamRetriedWithoutInfo = false;
        const QString infoPath = siteProcessTempDir() + QLatin1Char('/') + videoId +
                                 QStringLiteral(".play.info.json");
        QFile infoFile(infoPath);
        if (infoFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            infoFile.write(QJsonDocument(info).toJson(QJsonDocument::Compact));
            infoFile.close();
            m_streamInfoPath = infoPath;
        }
    }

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
        // 分片格式多路并发下载，缩短缓冲到可开播的时间。
        QStringLiteral("--concurrent-fragments"), QStringLiteral("4"),
        QStringLiteral("--format"), siteFormatSelector(m_maxHeight),
        QStringLiteral("--merge-output-format"),
        QStringLiteral("mkv"),
        QStringLiteral("--ffmpeg-location"), ffmpeg,
        // 输出到管道：yt-dlp 会边下载边把合并结果写到 stdout。
        QStringLiteral("--output"), QStringLiteral("-"),
    };
    if (!m_streamInfoPath.isEmpty())
        streamArgs.append(QStringList{QStringLiteral("--load-info-json"), m_streamInfoPath});
    else
        streamArgs.append(pageUrl);
    appendCookieArgs(&streamArgs, pageUrl);
    streamArgs.append(proxyArgsFor(pageUrl));
    process->start(program, streamArgs);
}

// YouTube 分流 remux：yt-dlp 只给出一条视频流和一条音频流（都是 https 的 DASH 分片），
// 由 ffmpeg 直接 remux 成 matroska 写到标准输出，播放器通过本地服务边收边播。
// 相比“先整段下载再合并”，开播只要等容器头，几十秒的视频不用等完整下载。
void UrlResolver::startYouTubeRemux(const QString& pageUrl, const QString& videoId,
                                    const QString& videoUrl, const QString& audioUrl,
                                    qint64 durationMs)
{
    const QString ffmpeg = findFfmpegExecutable();
    if (ffmpeg.isEmpty()) {
        m_sitePageUrl.clear();
        emit failed(QStringLiteral("缺少 ffmpeg，无法播放 YouTube 视频；请检查安装包完整"));
        return;
    }

    const QString cacheDir = siteCacheDir();
    const QString path = cacheDir + QLatin1Char('/') + videoId + QStringLiteral(".mkv");
    QDir().mkpath(cacheDir);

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
    // googlevideo 的分片地址带出口 IP 签名，必须与解析时用同一个代理。
    if (!m_mediaProxy.isEmpty()) {
        QProcessEnvironment env = process->processEnvironment();
        env.insert(QStringLiteral("http_proxy"), m_mediaProxy);
        env.insert(QStringLiteral("https_proxy"), m_mediaProxy);
        process->setProcessEnvironment(env);
    }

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
    connect(process, &QProcess::finished, this, [this, process](int, QProcess::ExitStatus) {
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

    // -tls_verify 0：经代理访问 googlevideo 时，Windows schannel 的证书吊销检查
    // 经常连不到服务器（0x80092013），不关掉连 TLS 握手都完成不了。
    QStringList args{
        QStringLiteral("-hide_banner"),
        QStringLiteral("-nostdin"),
        QStringLiteral("-v"), QStringLiteral("error"),
        QStringLiteral("-tls_verify"), QStringLiteral("0"),
        QStringLiteral("-i"), videoUrl,
        QStringLiteral("-tls_verify"), QStringLiteral("0"),
        QStringLiteral("-i"), audioUrl,
        QStringLiteral("-map"), QStringLiteral("0:v:0"),
        QStringLiteral("-map"), QStringLiteral("1:a:0"),
        QStringLiteral("-c"), QStringLiteral("copy"),
        QStringLiteral("-f"), QStringLiteral("matroska"),
        QStringLiteral("-"),
    };
    process->start(ffmpeg, args);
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
    const QString videoId = m_streamVideoId;
    const QString infoPath = m_streamInfoPath;
    m_streamInfoPath.clear();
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
        // --load-info-json 不可用或结果结构不兼容时，回退到页面地址重新解析一次，
        // 避免为了省一次提取反而播不出来。
        if (!m_streamReadyEmitted && m_streamBytes == 0 && !timedOut &&
            !infoPath.isEmpty() && !m_streamRetriedWithoutInfo &&
            !looksRestrictedError(m_streamErrorBuffer)) {
            m_streamRetriedWithoutInfo = true;
            if (QFileInfo::exists(infoPath))
                QFile::remove(infoPath);
            m_streamPageUrl.clear();
            m_streamVideoId.clear();
            m_streamTitle.clear();
            m_streamPath.clear();
            m_streamErrorBuffer.clear();
            emit statusMessage(QStringLiteral("正在改用页面地址重新解析…"));
            startSiteStream(pageUrl, videoId, m_streamDurationMs);
            return;
        }
        if (!m_streamReadyEmitted) {
            if (timedOut)
                emit failed(QStringLiteral("视频缓冲超时，请在原平台观看或稍后重试"));
            else if (looksRestrictedError(m_streamErrorBuffer))
                emit failed(QStringLiteral("该内容需在原平台观看"));
            else {
                // 站点相关的失败（如 YouTube 断网 / 代理掉了）用中文说明，别抛英文原文。
                const QString friendly = siteFailureMessage(pageUrl);
                emit failed(friendly.isEmpty()
                                ? shortErrorMessage(m_streamErrorBuffer, exitCode)
                                : friendly);
            }
        } else {
            emit streamFinished(pageUrl, QString(), false);
            emit statusMessage(timedOut ? QStringLiteral("缓冲超时，播放可能中断")
                                        : QStringLiteral("网络中断，缓冲已停止"));
        }
    }

    m_streamPageUrl.clear();
    m_streamVideoId.clear();
    m_streamTitle.clear();
    m_streamPath.clear();
    m_streamErrorBuffer.clear();
    if (!infoPath.isEmpty() && QFileInfo::exists(infoPath))
        QFile::remove(infoPath);
}

// 下载：不经过播放管线，直接让 yt-dlp 把合并结果写到用户选定的文件。
// 站点视频按当前清晰度选择器取流，直链 / HLS 交给 yt-dlp 自行判断；
// 下载与播放互不影响，正在播的视频也可以另存一份。
void UrlResolver::saveMedia(const QString& pageUrl, const QString& targetPath, int maxHeight)
{
    cancelSave();

    const QString program = findYtDlpExecutable();
    if (program.isEmpty()) {
        emit saveFinished(QString(), false,
                          QStringLiteral("未找到 yt-dlp，请确认安装包完整"));
        return;
    }
    const QString ffmpeg = findFfmpegExecutable();

    QFileInfo target(targetPath);
    if (!QDir().mkpath(target.absolutePath())) {
        emit saveFinished(QString(), false, QStringLiteral("无法创建保存目录"));
        return;
    }

    m_saveTarget = target.absoluteFilePath();
    m_saveLastPercent = -1;
    m_saveErrorBuffer.clear();
    m_saveCancelled = false;

    auto* process = new QProcess(this);
    m_saveProcess = process;
    process->setProcessChannelMode(QProcess::SeparateChannels);
    prepareSiteProcess(process);

    connect(process, &QProcess::readyReadStandardOutput, this, [this, process] {
        if (process == m_saveProcess)
            handleSaveOutput();
    });
    connect(process, &QProcess::readyReadStandardError, this, [this, process] {
        if (process != m_saveProcess)
            return;
        m_saveErrorBuffer += QString::fromLocal8Bit(process->readAllStandardError());
        if (m_saveErrorBuffer.size() > 8192)
            m_saveErrorBuffer = m_saveErrorBuffer.right(8192);
    });
    connect(process, &QProcess::errorOccurred, this,
            [this, process](QProcess::ProcessError error) {
                if (process != m_saveProcess || error != QProcess::FailedToStart)
                    return;
                handleSaveFinished(process);
            });
    connect(process, &QProcess::finished, this,
            [this, process](int, QProcess::ExitStatus) {
                if (process == m_saveProcess)
                    handleSaveFinished(process);
            });

    // yt-dlp 把 --output 当模板解析，文件名里的 % 必须转义成 %%。
    QString outputTemplate = m_saveTarget;
    outputTemplate.replace(QLatin1Char('%'), QStringLiteral("%%"));

    // 合并容器跟随用户选的扩展名：mp4 兼容性最好，mkv 能容纳任意编码。
    const bool mp4 = m_saveTarget.endsWith(QStringLiteral(".mp4"), Qt::CaseInsensitive);
    QStringList args{
        QStringLiteral("--no-playlist"),
        QStringLiteral("--newline"),
        QStringLiteral("--no-warnings"),
        QStringLiteral("--progress"),
        QStringLiteral("--socket-timeout"), QStringLiteral("15"),
        QStringLiteral("--retries"), QStringLiteral("3"),
        QStringLiteral("--force-overwrites"),
        QStringLiteral("--merge-output-format"), mp4 ? QStringLiteral("mp4")
                                                     : QStringLiteral("mkv"),
        QStringLiteral("--ffmpeg-location"), ffmpeg,
        QStringLiteral("--output"), outputTemplate,
    };
    // 站点视频走和播放一致的清晰度选择器；其它地址优先选 mp4 友好编码。
    args << QStringLiteral("--format")
         << (isSupportedSiteUrl(pageUrl)
                 ? siteFormatSelector(maxHeight)
                 : QStringLiteral("bv*[ext=mp4][vcodec^=avc1]+ba[ext=m4a]/bv*+ba/b"));
    args << pageUrl;
    appendCookieArgs(&args, pageUrl);
    // 下载不能为了探测代理卡住主窗口：优先用播放解析阶段已经验证过的出口，
    // 其次读取探测缓存；都没有就直连（用户先播放一次即可完成代理探测）。
    if (isYouTubeHost(QUrl(pageUrl).host())) {
        const QString proxy = !m_mediaProxy.isEmpty() ? m_mediaProxy : cachedOutboundProxy();
        if (!proxy.isEmpty())
            args << QStringLiteral("--proxy") << proxy;
    }
    process->start(program, args);
}

void UrlResolver::cancelSave()
{
    if (!m_saveProcess)
        return;
    m_saveCancelled = true;
    terminateSiteProcess(m_saveProcess);
}

// yt-dlp 的进度写在标准输出（--newline 保证逐行刷新）：
//   [download]  42.3% of 26.33MiB at 1.2MiB/s ETA 00:12
// 音视频分开下载时百分比会重新计数，这里只上报递增的值，避免进度条来回跳。
void UrlResolver::handleSaveOutput()
{
    if (!m_saveProcess)
        return;
    const QString text = QString::fromLocal8Bit(m_saveProcess->readAllStandardOutput());
    static const QRegularExpression progressRe(
        QStringLiteral("\\[download\\]\\s+(\\d{1,3}(?:\\.\\d+)?)%"));
    auto it = progressRe.globalMatch(text);
    int percent = -1;
    while (it.hasNext()) {
        const int value = qRound(it.next().captured(1).toDouble());
        if (value > percent)
            percent = value;
    }
    if (percent > m_saveLastPercent) {
        m_saveLastPercent = percent;
        emit saveProgress(qMin(99, percent));
    }
}

void UrlResolver::handleSaveFinished(QProcess* process)
{
    if (process != m_saveProcess) {
        process->deleteLater();
        return;
    }
    m_saveProcess = nullptr;

    const QString target = m_saveTarget;
    m_saveErrorBuffer += QString::fromLocal8Bit(process->readAllStandardError());
    const bool cancelled = m_saveCancelled;
    const int exitCode = process->exitCode();
    process->deleteLater();

    m_saveTarget.clear();
    m_saveCancelled = false;

    const QFileInfo info(target);
    const bool exists = info.exists() && info.size() > 0;
    if (!cancelled && exitCode == 0 && exists) {
        emit saveProgress(100);
        emit saveFinished(target, true, QString());
    } else {
        // 失败时清掉 0 字节残留，别让用户看到一个打不开的空文件。
        if (info.exists() && info.size() == 0)
            QFile::remove(target);
        const QString message =
            cancelled ? QStringLiteral("已取消下载")
                      : shortErrorMessage(m_saveErrorBuffer, exitCode);
        emit saveFinished(QString(), false, message);
    }
    m_saveErrorBuffer.clear();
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
