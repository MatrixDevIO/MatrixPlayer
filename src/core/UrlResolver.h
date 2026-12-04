#pragma once

#include <QImage>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;
class QProcess;
class QTimer;

class StreamServer;

// 统一识别粘贴/输入的链接：
//  - DirectMedia：带视频扩展名的公开直链，直接交给 FFmpeg 播放
//  - Hls：m3u8 / m3u，交给 FFmpeg 的 HLS 解复用
//  - YouTube / Bilibili / IQiyi / Tencent / Youku：公开视频页，
//    调用随包的 yt-dlp 解析为可播放地址（或下载后合并）
//  - Page：其他分享页，仅抓取公开页面的标题与封面用于展示，不解析播放地址
// 需要登录、会员或加密的页面只提示“该内容需在原平台观看”，不做任何绕过。
class UrlResolver : public QObject {
    Q_OBJECT

public:
    enum class Kind {
        Invalid,
        DirectMedia,
        Hls,
        YouTube,
        Bilibili,
        IQiyi,
        Tencent,
        Youku,
        Page,
    };
    Q_ENUM(Kind)

    // 分集条目：剧集 / 多 P 视频的单集信息，供 UI 展示分集列表。
    struct Episode {
        QString title;
        QString url;
        int number = 0;
        // 种子文件子项使用：副标题（大小）与原始字节数。
        QString subtitle;
        qint64 sizeBytes = 0;
    };

    struct PagePreview {
        QString requestedUrl;
        QString finalUrl;
        QString title;
        QString notice;
        QImage cover;
        bool isMedia = false;   // 响应头表明就是音视频流，可直接播放
        bool restricted = false; // 登录 / 会员 / 付费 / 加密内容
        // 边下边播时链接本身读不出时长，这里带上解析阶段拿到的时长（毫秒）。
        qint64 durationMs = 0;
        // true 表示 finalUrl 是本地流地址，正在后台下载，暂不支持拖动。
        bool streaming = false;
    };

    explicit UrlResolver(QObject* parent = nullptr);
    ~UrlResolver() override;

    static Kind classify(const QString& text);
    static bool isClipboardCandidate(const QString& text);
    static QString normalizedUrl(const QString& text);

    // YouTube 识别：只接受单个公开视频链接（watch / shorts / live / embed / youtu.be），
    // 返回规范化后的 watch 链接；播放列表、频道等非视频链接返回空。
    static bool isYouTubeUrl(const QString& text);
    static QString youTubePageUrl(const QString& text);

    // B 站识别：/video/BVxxx、/video/avxxx、b23.tv 短链；番剧 / 直播等返回空。
    // 返回规范化后的视频页链接，短链原样返回（交给 yt-dlp 跟随跳转）。
    static bool isBilibiliUrl(const QString& text);
    static QString bilibiliPageUrl(const QString& text);

    // 国内长视频平台：只接受视频播放页 / 剧集页，返回规范化后的页面链接。
    static bool isIQiyiUrl(const QString& text);
    static QString iqiyiPageUrl(const QString& text);
    static bool isTencentUrl(const QString& text);
    static QString tencentPageUrl(const QString& text);
    static bool isYoukuUrl(const QString& text);
    static QString youkuPageUrl(const QString& text);

    // 需要 yt-dlp 解析的站点。
    static bool isSupportedSiteUrl(const QString& text);
    static QString sitePageUrl(const QString& text);
    // 站点显示名（“YouTube” / “B站” / “爱奇艺” / “腾讯视频” / “优酷”）。
    static QString siteName(const QString& text);

    // Cookies 支持：优先使用 cookies.txt（程序目录 / 用户配置目录），
    // YouTube 也可以直接读取本机浏览器的登录态（需要用户明确选择）。
    static QStringList detectedCookieBrowsers();
    static QString cookieBrowserLabel(const QString& browser);
    void useBrowserCookies(const QString& browser);
    bool importCookiesFile(const QString& sourcePath, QString* error = nullptr);

    void fetchPage(const QString& text);
    // 先用 --flat-playlist 探测分集；只有一集时也会返回该集，供调用方直接解析。
    void fetchEpisodes(const QString& text);
    void cancel();
    // 停止后台的边下边播任务（切换视频时调用），避免继续占用带宽。
    void stopStream();

    // 清晰度：0 = 自动（默认 480p 以内），>0 = 限制到该高度，-1 = 最高画质。
    void setMaxHeight(int height);
    int maxHeight() const { return m_maxHeight; }

    // 当前媒体地址需要走的 HTTP 代理（形如 http://127.0.0.1:7890）。
    // 只有境外站点（YouTube）会返回，播放时交给 FFmpeg，保证与解析同一个出口。
    QString mediaProxy() const { return m_mediaProxy; }

    // 只解析站点视频标题（不下载、不解析流地址），供播放列表展示。
    void fetchSiteTitle(const QString& text);

    // 下载：把站点视频 / 直链 / HLS 保存为本地文件。
    // targetPath 由调用方通过保存对话框确定，容器跟随扩展名（mp4 / mkv）。
    void saveMedia(const QString& pageUrl, const QString& targetPath, int maxHeight);
    // 取消正在进行的下载（保留已下载的 .part 文件，下次可续传）。
    void cancelSave();
    bool isSaving() const { return m_saveProcess != nullptr; }

signals:
    void pageReady(const UrlResolver::PagePreview& preview);
    void failed(const QString& message);
    void statusMessage(const QString& message);
    void downloadProgress(int percent);
    void siteTitleReady(const QString& pageUrl, const QString& title);
    // 分集列表：解析失败或没有分集信息时 episodes 为空，调用方可退回单集直连。
    void episodesReady(const QString& pageUrl, const QString& playlistTitle,
                       const QList<UrlResolver::Episode>& episodes);
    // 边下边播的后台下载结束（成功或中断），path 为完整的缓存文件，失败时为空。
    void streamFinished(const QString& pageUrl, const QString& path, bool ok);
    // 边下边播期间的缓冲进度（已接收字节数与百分比，百分比未知时为 -1）。
    void streamBuffered(qint64 bytes, int percent);
    // 下载到本地文件的进度与结果（message 为失败原因，成功时为空）。
    void saveProgress(int percent);
    void saveFinished(const QString& path, bool ok, const QString& message);

private:
    void handlePageReply(QNetworkReply* reply);
    void fetchCover(const QUrl& url);
    void resolveSite(const QString& pageUrl);
    void handleSiteInfoFinished(QProcess* process);
    // 腾讯专辑页（/x/cover/<cid>.html）里没有具体剧集编号，yt-dlp 的 vqq:series
    // 已经解析不出条目；这里先抓一次页面，取出第一集的 vid 再按单集解析。
    void resolveTencentAlbum(const QString& pageUrl);
    void handleTencentPageReply(QNetworkReply* reply);
    void handleTencentEpisodesReply(QNetworkReply* reply);
    // yt-dlp 的解析结果（JSON）→ 播放地址：合流直连、CDN 测速、分流 remux 或下载缓存。
    void applySiteInfo(const QJsonObject& info, const QString& pageUrl);
    // 边下边播：yt-dlp 把合并后的数据写到标准输出，同时写入缓存文件。
    // info 非空时用 --load-info-json 复用已解析结果，省掉下载前的二次提取。
    void startSiteStream(const QString& pageUrl, const QString& videoId, qint64 durationMs,
                         const QJsonObject& info = QJsonObject());
    // YouTube 只剩分流格式（video only + audio only）：用 ffmpeg 双输入 remux
    // 成 matroska 写到标准输出，播放器照样边收边播，不必等整段下载完成。
    void startYouTubeRemux(const QString& pageUrl, const QString& videoId,
                          const QString& videoUrl, const QString& audioUrl,
                          qint64 durationMs);
    void handleStreamData();
    void handleStreamFinished(QProcess* process);
    void emitStreamReadyIfNeeded();
    void startNextTitleFetch();
    void handleTitleProcessFinished(QProcess* process);
    void handleEpisodesFinished(QProcess* process);
    // B 站：yt-dlp 的 --flat-playlist 只给分集地址，不给标题；
    // 这里再查一次 B 站公开接口，把分P名 / 剧集名补全后再发给 UI。
    void fetchBilibiliEpisodeTitles(const QString& pageUrl, const QString& title,
                                    const QList<Episode>& episodes);
    void handleBilibiliEpisodeTitles(QNetworkReply* reply);
    // 爱奇艺：播放页已改成纯 JS 渲染 + 请求签名，yt-dlp 的提取器拿不到地址。
    // 这里自己走两步：先取服务端渲染页里的 tvid，再用带签名的 dash 接口换 m3u8。
    void resolveIQiyi(const QString& pageUrl);
    void handleIQiyiPageReply(QNetworkReply* reply);
    void requestIQiyiDash();
    void handleIQiyiDashReply(QNetworkReply* reply);
    void fetchIQiyiEpisodes(const QString& pageUrl);
    // 腾讯：yt-dlp 给出的 m3u8 不带 vkey，CDN 会把这类请求限速到 1KB/s 以下
    // （清单能秒回，分片几乎不动）。官方 getinfo 接口能拿到带 vkey 的完整 mp4，
    // 实测同一网络下 3MB/s，且支持 Range，可以直接边下边播 + 拖动。
    void resolveTencentStream(const QString& pageUrl, const QString& vid);
    void requestTencentInfo(const QString& defn);
    void handleTencentInfoReply(QNetworkReply* reply);
    // 多源测速：腾讯同一路的视频会挂在多个 CDN 域名上，取响应最快的那个。
    void probeMediaSources(const QStringList& candidates, qint64 durationMs);
    void handleMediaProbeFinished(QNetworkReply* reply, const QString& url, qint64 startedMs);
    void finishMediaProbe();
    void handleSaveOutput();
    void handleSaveFinished(QProcess* process);
    void finish();

    QNetworkAccessManager* m_network = nullptr;
    QNetworkReply* m_pageReply = nullptr;
    QNetworkReply* m_coverReply = nullptr;
    QProcess* m_siteProcess = nullptr;
    QTimer* m_siteTimer = nullptr;
    // 边下边播是播放期间长期运行的任务，与解析进程分开管理。
    QProcess* m_streamProcess = nullptr;
    QTimer* m_streamTimer = nullptr;
    QProcess* m_titleProcess = nullptr;
    QTimer* m_titleTimer = nullptr;
    // 分集探测是独立的一次短任务，与播放解析互不干扰。
    QProcess* m_episodeProcess = nullptr;
    QTimer* m_episodeTimer = nullptr;
    QString m_episodePageUrl;
    bool m_episodeTimedOut = false;
    QNetworkReply* m_biliEpisodesReply = nullptr;
    QString m_biliEpisodesPageUrl;
    QString m_biliEpisodesTitle;
    QList<Episode> m_biliEpisodes;
    QString m_titlePageUrl;
    QStringList m_titleQueue;
    bool m_titleTimedOut = false;
    // 腾讯专辑页 → 单集：抓页面时记下专辑地址与页面标题，
    // 解析完成后把请求地址还原成专辑链接，播放列表里的标题映射才不会错位。
    QNetworkReply* m_tencentReply = nullptr;
    QNetworkReply* m_tencentEpisodesReply = nullptr;
    QString m_tencentAlbumUrl;
    QString m_tencentAlbumTitle;
    QString m_tencentOriginalUrl;
    QString m_tencentEpisodesAlbumUrl;
    // 腾讯 getinfo：vid → 带 vkey 的 mp4 地址（回落到 yt-dlp 时用 skip 标记避免死循环）。
    QNetworkReply* m_tencentInfoReply = nullptr;
    QString m_tencentInfoPageUrl;
    QString m_tencentInfoVid;
    QString m_tencentInfoDefn;
    bool m_tencentInfoRetried = false;
    bool m_tencentSkipInfo = false;
    // 多源探测：候选清单地址、每个探测请求的句柄、当前最快的那个。
    QStringList m_mediaCandidates;
    QVector<QNetworkReply*> m_mediaProbes;
    QString m_mediaBestUrl;
    qint64 m_mediaBestMs = -1;
    qint64 m_mediaProbeDurationMs = 0;
    int m_mediaProbesLeft = 0;
    bool m_mediaProbing = false;
    // 爱奇艺单集解析：页面 → tvid / albumId → dash 签名 → 本地 m3u8
    QNetworkReply* m_iqiyiReply = nullptr;
    QString m_iqiyiPageUrl;
    QString m_iqiyiTvId;
    QString m_iqiyiAlbumId;
    QString m_iqiyiTitle;
    qint64 m_iqiyiDurationMs = 0;
    bool m_iqiyiForEpisodes = false;
    int m_maxHeight = 0;
    // 解析境外站点时使用的代理，播放其 CDN 地址时要复用同一出口。
    QString m_mediaProxy;
    QString m_sitePageUrl;
    QString m_siteVideoId;
    QString m_siteDownloadPath;
    // 分集探测刚解析出的单视频信息：播放解析在一小段时间内直接复用，
    // 避免为同一份数据再启动一次 yt-dlp。
    QString m_siteInfoCacheUrl;
    QJsonObject m_siteInfoCache;
    qint64 m_siteInfoCacheAtMs = 0;
    QString m_streamPartPath;
    QString m_streamPageUrl;
    QString m_streamTitle;
    QString m_streamPath;
    QString m_streamErrorBuffer;
    QString m_streamVideoId;
    // 下载阶段复用的解析结果文件；失败时回退到页面地址重新解析一次。
    QString m_streamInfoPath;
    bool m_streamRetriedWithoutInfo = false;
    qint64 m_streamDurationMs = 0;
    qint64 m_streamBytes = 0;
    qint64 m_streamTotalBytes = 0;
    int m_streamLastReportedMb = -1;
    bool m_streamReadyEmitted = false;
    int m_lastDownloadPercent = -1;
    bool m_siteDownloading = false;
    bool m_siteTimedOut = false;
    // 下载任务（与播放解析完全独立，不影响当前播放）。
    QProcess* m_saveProcess = nullptr;
    QString m_saveTarget;
    QString m_saveErrorBuffer;
    int m_saveLastPercent = -1;
    bool m_saveCancelled = false;
    StreamServer* m_streamServer = nullptr;
    PagePreview m_preview;
    QByteArray m_html;
};
