#pragma once

#include <QByteArray>
#include <QHash>
#include <QHostAddress>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;
class QUdpSocket;
class StreamServer;
class Dht;

// 极简 BitTorrent 客户端：只服务「种子 / 磁力链接直接播放」这一个场景。
//  - 顺序下载 + 边下边播：从第一块开始按顺序取，凑够缓冲就交给播放器；
//  - 找 peer 的三条路：HTTP(S) tracker、UDP tracker（BEP 15）、DHT（BEP 5），
//    磁力链接通常只有 UDP tracker 甚至没有 tracker，靠 DHT 补齐；
//  - 不做 PEX / 加密传输；
//  - 多文件种子只播其中最大的那个视频文件。
// 这些取舍是为了不引入第三方库，公开种子的常规场景够用。
class TorrentEngine : public QObject {
    Q_OBJECT

public:
    explicit TorrentEngine(QObject* parent = nullptr);
    ~TorrentEngine() override;

    // 判断输入是不是种子：magnet: 链接或本地 .torrent 文件。
    static bool looksLikeTorrent(const QString& text);
    // 元数据到达前也能显示可识别的列表标题。
    static QString displayName(const QString& source);

    // 开始获取并准备播放；source 为 .torrent 路径或 magnet 链接。
    void start(const QString& source);
    void stop();

    bool isActive() const { return m_active; }

    struct File {
        QString path;
        qint64 length = 0;
    };

    const QList<File>& files() const { return m_files; }
    int selectedFileIndex() const { return m_selectedFileIndex; }
    // 切换到种子里的另一个文件：重新建立顺序下载窗口，再发一次 ready。
    void selectFile(int index);

signals:
    void statusMessage(const QString& message);
    void failed(const QString& message);
    // info 段拿到后立即发，播放列表据此生成「种子名 → 文件列表」分组。
    void metadataReady(const QString& title, const QList<File>& files);
    // 缓冲够了，可以开播：streamUrl 为本地流地址。
    void ready(const QString& streamUrl, const QString& title);
    void progress(qint64 downloadedBytes, qint64 totalBytes);

private:
    struct PeerConn;
    struct UdpAnnounce {
        QHostAddress host;
        quint16 port = 0;
        int stage = 0;   // 0 等待 connect 响应，1 等待 announce 响应
        qint64 sentAt = 0;
        quint64 connectionId = 0;
    };

    void loadTorrentFile(const QString& path);
    void loadMagnet(const QString& link);
    bool applyInfoDict(const QByteArray& infoBytes, QString* error);
    void beginDownload();
    void announce();
    void announceUdp(const QString& tracker);
    void sendUdpConnect(const UdpAnnounce& item);
    void sendUdpAnnounce(const UdpAnnounce& item);
    void readUdpTracker();
    void handleAnnounce(QNetworkReply* reply);
    void addPeer(const QByteArray& ip, quint16 port);
    void dropPeer(PeerConn* conn);
    void sendHandshake(PeerConn* conn);
    void sendExtendedHandshake(PeerConn* conn);
    void readPeer(PeerConn* conn);
    void handlePeerMessage(PeerConn* conn, int id, const QByteArray& payload);
    void handlePieceMessage(PeerConn* conn, const QByteArray& payload);
    void assignPiece(PeerConn* conn);
    void requestBlocks(PeerConn* conn);
    int pieceSize(int index) const;
    void finishPiece(PeerConn* conn, int index, const QByteArray& data);
    void flushReadyPieces();
    void maybeStartPlayback();
    void finishDownload();
    void requestMetadataPiece(PeerConn* conn);
    void handleMetadataPiece(const QByteArray& payload);
    void onTick();
    void fail(const QString& message);
    static qint64 nowMs();

    bool m_active = false;
    QString m_title;
    QByteArray m_infoHash;
    QByteArray m_peerId;
    QString m_name;
    qint64 m_pieceLength = 0;
    qint64 m_totalSize = 0;
    int m_pieceCount = 0;
    QList<QByteArray> m_pieceHashes;
    QStringList m_trackers;
    QList<File> m_files;
    int m_selectedFileIndex = -1;
    // 选中的文件在种子里的字节范围（多文件种子一次只播一个文件）。
    qint64 m_fileOffset = 0;
    qint64 m_fileLength = 0;
    int m_firstPiece = 0;
    int m_lastPiece = -1;
    int m_nextPiece = 0;
    QSet<int> m_completed;
    QHash<int, PeerConn*> m_inflight;
    QHash<int, QByteArray> m_pieceBytes;
    QList<PeerConn*> m_peers;
    QSet<QString> m_knownPeers;
    StreamServer* m_stream = nullptr;
    QString m_streamUrl;
    QNetworkAccessManager* m_net = nullptr;
    QTimer* m_tick = nullptr;
    QUdpSocket* m_udpTracker = nullptr;
    QHash<quint32, UdpAnnounce> m_udpPending;
    Dht* m_dht = nullptr;
    qint64 m_appended = 0;
    qint64 m_downloaded = 0;
    bool m_playbackStarted = false;
    bool m_peerNoticeShown = false;
    bool m_haveMetadata = false;
    bool m_finished = false;
    qint64 m_lastAnnounce = 0;
    int m_announceInterval = 120;
    int m_metaPieceCount = 0;
    QList<QByteArray> m_metaPieces;
    int m_metaGot = 0;
    qint64 m_lastMetadataRetry = 0;
    qint64 m_startedAt = 0;
    qint64 m_lastMetadataNoticeAt = 0;
    qint64 m_lastProgressAt = 0;
    qint64 m_dataStartedAt = 0;
    qint64 m_lastDataAt = 0;
    bool m_noProgressNoticeShown = false;
};
