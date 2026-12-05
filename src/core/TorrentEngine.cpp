#include "core/TorrentEngine.h"

#include "core/Dht.h"
#include "core/StreamServer.h"

#include <QBitArray>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostInfo>
#include <QLoggingCategory>
#include <QMap>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QTcpSocket>
#include <QTimer>
#include <QUdpSocket>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <cstring>

namespace {

// 同时连接的对端上限、每块请求的窗口、单 peer 未完成的 block 数。
constexpr int kMaxPeers = 24;
constexpr int kPieceWindow = 10;
constexpr int kMaxBlockRequests = 5;
constexpr int kBlockSize = 16 * 1024;
// 开播前至少缓冲这么多字节（文件更小就等下完）。
constexpr qint64 kStartBytes = 1024 * 1024;
// peer 多久没有任何数据就丢弃。
constexpr qint64 kPeerIdleMs = 25000;
constexpr qint64 kGiveUpMs = 60000;
constexpr qint64 kUdpTrackerTimeoutMs = 8000;
constexpr int kMetadataPieceSize = 16384;

// 排查用开关：设置环境变量 MATRIXPLAYER_BT_DEBUG=1 才输出 peer 发现细节。
bool btDebug()
{
    static const bool enabled = qEnvironmentVariableIsSet("MATRIXPLAYER_BT_DEBUG");
    return enabled;
}

// ---------------------------------------------------------------- bencode

struct BValue {
    enum class Type { Invalid, Int, Bytes, List, Dict };

    Type type = Type::Invalid;
    qint64 number = 0;
    QByteArray bytes;
    QList<BValue> list;
    QMap<QByteArray, BValue> dict;
    int rawStart = -1;
    int rawEnd = -1;

    bool isDict() const { return type == Type::Dict; }
    bool isList() const { return type == Type::List; }
    bool isBytes() const { return type == Type::Bytes; }

    const BValue& at(const QByteArray& key) const
    {
        static const BValue empty;
        const auto it = dict.constFind(key);
        return it == dict.constEnd() ? empty : it.value();
    }
    qint64 toInt() const { return type == Type::Int ? number : 0; }
    QByteArray toBytes() const { return type == Type::Bytes ? bytes : QByteArray(); }
};

class BDecoder {
public:
    explicit BDecoder(const QByteArray& data)
        : m_data(data)
    {
    }

    bool decode(BValue& out)
    {
        m_pos = 0;
        return decodeValue(out) && m_pos == m_data.size();
    }

    // 只解一段：磁力元数据的头部 dict 后面直接跟着原始数据，不能要求读到末尾。
    bool decodePrefix(BValue& out)
    {
        m_pos = 0;
        return decodeValue(out);
    }

    int position() const { return m_pos; }

private:
    bool decodeValue(BValue& out)
    {
        if (m_pos < 0 || m_pos >= m_data.size())
            return false;
        const int start = m_pos;
        const char c = m_data.at(m_pos);
        bool ok = false;
        if (c == 'i') {
            ok = decodeInt(out);
        } else if (c == 'l') {
            ++m_pos;
            out.type = BValue::Type::List;
            out.list.clear();
            ok = true;
            while (true) {
                if (m_pos >= m_data.size()) {
                    ok = false;
                    break;
                }
                if (m_data.at(m_pos) == 'e') {
                    ++m_pos;
                    break;
                }
                BValue item;
                if (!decodeValue(item)) {
                    ok = false;
                    break;
                }
                out.list.append(item);
            }
        } else if (c == 'd') {
            ++m_pos;
            out.type = BValue::Type::Dict;
            out.dict.clear();
            ok = true;
            while (true) {
                if (m_pos >= m_data.size()) {
                    ok = false;
                    break;
                }
                if (m_data.at(m_pos) == 'e') {
                    ++m_pos;
                    break;
                }
                BValue key;
                if (!decodeValue(key) || !key.isBytes()) {
                    ok = false;
                    break;
                }
                BValue value;
                if (!decodeValue(value)) {
                    ok = false;
                    break;
                }
                out.dict.insert(key.bytes, value);
            }
        } else if (c >= '0' && c <= '9') {
            ok = decodeBytes(out);
        }
        if (ok) {
            out.rawStart = start;
            out.rawEnd = m_pos;
        }
        return ok;
    }

    bool decodeInt(BValue& out)
    {
        ++m_pos; // 'i'
        const int end = m_data.indexOf('e', m_pos);
        if (end < 0)
            return false;
        bool ok = false;
        const qint64 value = m_data.mid(m_pos, end - m_pos).toLongLong(&ok);
        if (!ok)
            return false;
        out.type = BValue::Type::Int;
        out.number = value;
        m_pos = end + 1;
        return true;
    }

    bool decodeBytes(BValue& out)
    {
        const int colon = m_data.indexOf(':', m_pos);
        if (colon < 0)
            return false;
        bool ok = false;
        const int length = m_data.mid(m_pos, colon - m_pos).toInt(&ok);
        if (!ok || length < 0)
            return false;
        const int start = colon + 1;
        if (start + length > m_data.size())
            return false;
        out.type = BValue::Type::Bytes;
        out.bytes = m_data.mid(start, length);
        m_pos = start + length;
        return true;
    }

    QByteArray m_data;
    int m_pos = 0;
};

QByteArray encodeDict(const QMap<QByteArray, QByteArray>& values)
{
    // 只用于发扩展消息，键值都是原始 bencode 片段。
    QByteArray out = "d";
    for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
        out += QByteArray::number(it.key().size()) + ':' + it.key() + it.value();
    }
    out += 'e';
    return out;
}

QByteArray encodeIntMsg(qint64 value)
{
    return 'i' + QByteArray::number(value) + 'e';
}

// ---------------------------------------------------------------- 工具

quint32 readBe32(const char* data)
{
    const auto* p = reinterpret_cast<const unsigned char*>(data);
    return (quint32(p[0]) << 24) | (quint32(p[1]) << 16) | (quint32(p[2]) << 8) | quint32(p[3]);
}

quint16 readBe16(const char* data)
{
    const auto* p = reinterpret_cast<const unsigned char*>(data);
    return quint16((quint16(p[0]) << 8) | quint16(p[1]));
}

void putBe32(QByteArray& out, int offset, quint32 value)
{
    out[offset] = char((value >> 24) & 0xFF);
    out[offset + 1] = char((value >> 16) & 0xFF);
    out[offset + 2] = char((value >> 8) & 0xFF);
    out[offset + 3] = char(value & 0xFF);
}

void appendBe32(QByteArray& out, quint32 value)
{
    out.append(char((value >> 24) & 0xFF));
    out.append(char((value >> 16) & 0xFF));
    out.append(char((value >> 8) & 0xFF));
    out.append(char(value & 0xFF));
}

void appendBe64(QByteArray& out, quint64 value)
{
    for (int shift = 56; shift >= 0; shift -= 8)
        out.append(char((value >> shift) & 0xFF));
}

quint64 readBe64(const char* data)
{
    quint64 value = 0;
    for (int i = 0; i < 8; ++i)
        value = (value << 8) | quint64(quint8(data[i]));
    return value;
}

QByteArray percentEncode(const QByteArray& raw)
{
    static const char hex[] = "0123456789ABCDEF";
    QByteArray out;
    out.reserve(raw.size() * 3);
    for (char c : raw) {
        const auto byte = static_cast<unsigned char>(c);
        const bool safe = (byte >= '0' && byte <= '9') || (byte >= 'A' && byte <= 'Z') ||
                          (byte >= 'a' && byte <= 'z') || byte == '-' || byte == '_' ||
                          byte == '.' || byte == '~';
        if (safe) {
            out.append(c);
        } else {
            out.append('%');
            out.append(hex[(byte >> 4) & 0xF]);
            out.append(hex[byte & 0xF]);
        }
    }
    return out;
}

bool isVideoName(const QString& path)
{
    static const QStringList suffixes = {
        QStringLiteral("mp4"),  QStringLiteral("mkv"),  QStringLiteral("avi"),
        QStringLiteral("mov"),  QStringLiteral("wmv"),  QStringLiteral("flv"),
        QStringLiteral("webm"), QStringLiteral("ts"),   QStringLiteral("m2ts"),
        QStringLiteral("m4v"),  QStringLiteral("mpg"),  QStringLiteral("mpeg"),
        QStringLiteral("rmvb"), QStringLiteral("3gp"),  QStringLiteral("ogv"),
    };
    return suffixes.contains(QFileInfo(path).suffix().toLower());
}

QByteArray randomPeerId()
{
    static const char charset[] = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    QByteArray id = "-MP0100-";
    for (int i = 0; i < 12; ++i)
        id.append(charset[QRandomGenerator::global()->bounded(int(sizeof(charset) - 1))]);
    return id;
}

bool decodeBase32(const QString& text, QByteArray* out)
{
    static const char* alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    QByteArray result;
    int buffer = 0;
    int bits = 0;
    for (const QChar ch : text) {
        const char c = ch.toUpper().toLatin1();
        const char* pos = std::strchr(alphabet, c);
        if (!pos || c == '\0')
            return false;
        buffer = (buffer << 5) | int(pos - alphabet);
        bits += 5;
        if (bits >= 8) {
            bits -= 8;
            result.append(char((buffer >> bits) & 0xFF));
        }
    }
    if (result.size() != 20)
        return false;
    *out = result;
    return true;
}

} // namespace

// ---------------------------------------------------------------- peer

struct TorrentEngine::PeerConn {
    QTcpSocket* socket = nullptr;
    QString key;
    QByteArray buffer;
    bool handshaked = false;
    bool choked = true;
    QBitArray have;
    int piece = -1;
    QByteArray pieceData;
    int nextBlock = 0;
    int outstanding = 0;
    qint64 lastRead = 0;
    // 对端声明的 ut_metadata 扩展 id（我们发请求时用这个 id）。
    int metaExtId = 0;
};

TorrentEngine::TorrentEngine(QObject* parent)
    : QObject(parent)
{
    m_net = new QNetworkAccessManager(this);
    m_tick = new QTimer(this);
    m_tick->setInterval(3000);
    connect(m_tick, &QTimer::timeout, this, &TorrentEngine::onTick);

    m_udpTracker = new QUdpSocket(this);
    connect(m_udpTracker, &QUdpSocket::readyRead, this, &TorrentEngine::readUdpTracker);

    m_dht = new Dht(this);
    connect(m_dht, &Dht::peerFound, this,
            [this](const QByteArray& ip, quint16 port) { addPeer(ip, port); });
    connect(m_dht, &Dht::statusMessage, this, &TorrentEngine::statusMessage);
}

TorrentEngine::~TorrentEngine()
{
    stop();
}

qint64 TorrentEngine::nowMs()
{
    return QDateTime::currentMSecsSinceEpoch();
}

bool TorrentEngine::looksLikeTorrent(const QString& text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.startsWith(QStringLiteral("magnet:"), Qt::CaseInsensitive))
        return true;
    if (trimmed.contains(QStringLiteral("://")))
        return false;
    return trimmed.endsWith(QStringLiteral(".torrent"), Qt::CaseInsensitive) &&
           QFileInfo::exists(trimmed);
}

QString TorrentEngine::displayName(const QString& source)
{
    const QString trimmed = source.trimmed();
    if (!trimmed.startsWith(QStringLiteral("magnet:"), Qt::CaseInsensitive)) {
        const QString fileName = QFileInfo(trimmed).fileName();
        return fileName.isEmpty() ? trimmed : fileName;
    }

    const QUrl url(trimmed);
    const QUrlQuery query(url.query());
    const QString name = query.queryItemValue(QStringLiteral("dn"), QUrl::FullyDecoded).trimmed();
    if (!name.isEmpty())
        return name;

    QString hash = query.queryItemValue(QStringLiteral("xt"), QUrl::FullyDecoded).trimmed();
    const QString prefix = QStringLiteral("urn:btih:");
    if (hash.startsWith(prefix, Qt::CaseInsensitive))
        hash = hash.mid(prefix.size());
    if (!hash.isEmpty())
        return QStringLiteral("磁力链接 · %1").arg(hash.left(8));
    return QStringLiteral("磁力链接");
}

void TorrentEngine::start(const QString& source)
{
    stop();
    m_active = true;
    m_peerId = randomPeerId();
    m_startedAt = nowMs();
    m_lastMetadataNoticeAt = 0;
    m_tick->start();
    if (m_dht)
        m_dht->start();

    if (source.trimmed().startsWith(QStringLiteral("magnet:"), Qt::CaseInsensitive)) {
        loadMagnet(source.trimmed());
    } else {
        loadTorrentFile(source.trimmed());
    }
}

void TorrentEngine::stop()
{
    m_active = false;
    m_playbackStarted = false;
    m_peerNoticeShown = false;
    m_finished = false;
    m_haveMetadata = false;
    if (m_tick)
        m_tick->stop();

    for (PeerConn* conn : m_peers) {
        if (conn->socket) {
            conn->socket->disconnect(this);
            conn->socket->abort();
            conn->socket->deleteLater();
        }
        delete conn;
    }
    m_peers.clear();
    m_inflight.clear();
    m_knownPeers.clear();
    m_completed.clear();
    m_pieceBytes.clear();
    m_pieceHashes.clear();
    m_trackers.clear();
    m_metaPieces.clear();
    m_metaGot = 0;
    m_metaPieceCount = 0;
    m_lastMetadataRetry = 0;
    m_pieceCount = 0;
    m_pieceLength = 0;
    m_totalSize = 0;
    m_fileOffset = 0;
    m_fileLength = 0;
    m_firstPiece = 0;
    m_lastPiece = -1;
    m_nextPiece = 0;
    m_appended = 0;
    m_downloaded = 0;
    m_streamUrl.clear();
    m_title.clear();
    m_name.clear();
    m_files.clear();
    m_selectedFileIndex = -1;
    m_infoHash.clear();
    if (m_stream)
        m_stream->abort();
    m_udpPending.clear();
    if (m_dht)
        m_dht->stop();
}

void TorrentEngine::selectFile(int index)
{
    if (!m_active || !m_haveMetadata || index < 0 || index >= m_files.size())
        return;

    if (index == m_selectedFileIndex) {
        // 点的就是当前文件。调用方（界面）可能刚停掉播放器，此时不能再静默返回，
        // 否则会停在黑屏；流还活着就把 ready 重发一次，让播放器重新打开它。
        if (m_playbackStarted && m_stream && m_stream->isActive()) {
            emit statusMessage(QStringLiteral("重新播放：%1").arg(m_title));
            emit ready(m_streamUrl, m_title);
            return;
        }
        // 还在下载这个文件：保持现有缓冲继续等，不要清空后从头再来。
        if (!m_finished)
            return;
    }

    qint64 offset = 0;
    for (int i = 0; i < index; ++i)
        offset += m_files.at(i).length;
    const qint64 length = m_files.at(index).length;
    if (length <= 0)
        return;

    m_selectedFileIndex = index;
    m_fileOffset = offset;
    m_fileLength = length;
    m_firstPiece = int(m_fileOffset / m_pieceLength);
    m_lastPiece = int((m_fileOffset + m_fileLength - 1) / m_pieceLength);
    m_title = m_name.isEmpty() ? QFileInfo(m_files.at(index).path).fileName() : m_name;
    if (m_files.size() > 1)
        m_title += QStringLiteral(" · ") + QFileInfo(m_files.at(index).path).fileName();

    emit statusMessage(QStringLiteral("正在切换文件：%1")
                           .arg(QFileInfo(m_files.at(index).path).fileName()));
    beginDownload();
}

void TorrentEngine::fail(const QString& message)
{
    const bool wasActive = m_active;
    stop();
    if (wasActive)
        emit failed(message);
}

// ---------------------------------------------------------------- 种子 / 磁力

void TorrentEngine::loadTorrentFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        fail(QStringLiteral("无法读取种子文件"));
        return;
    }
    const QByteArray data = file.readAll();
    BValue root;
    BDecoder decoder(data);
    if (!decoder.decode(root) || !root.isDict()) {
        fail(QStringLiteral("种子文件格式不正确"));
        return;
    }

    const BValue& info = root.at("info");
    if (!info.isDict() || info.rawStart < 0) {
        fail(QStringLiteral("种子文件缺少 info 段"));
        return;
    }
    const QByteArray infoBytes =
        data.mid(info.rawStart, info.rawEnd - info.rawStart);
    m_infoHash = QCryptographicHash::hash(infoBytes, QCryptographicHash::Sha1);

    m_trackers.clear();
    const BValue& announce = root.at("announce");
    if (announce.isBytes())
        m_trackers << QString::fromUtf8(announce.toBytes());
    const BValue& tiers = root.at("announce-list");
    if (tiers.isList()) {
        for (const BValue& tier : tiers.list) {
            if (!tier.isList())
                continue;
            for (const BValue& item : tier.list) {
                const QString url = QString::fromUtf8(item.toBytes());
                if (!url.isEmpty() && !m_trackers.contains(url))
                    m_trackers << url;
            }
        }
    }

    QString error;
    if (!applyInfoDict(infoBytes, &error)) {
        fail(error);
        return;
    }
    beginDownload();
}

void TorrentEngine::loadMagnet(const QString& link)
{
    // 只解析 xt / dn / tr，够用。
    QString hash;
    QString name;
    const int qmark = link.indexOf(QLatin1Char('?'));
    const QString query = qmark >= 0 ? link.mid(qmark + 1) : QString();
    const QStringList parts = query.split(QLatin1Char('&'), Qt::SkipEmptyParts);
    for (const QString& part : parts) {
        const int eq = part.indexOf(QLatin1Char('='));
        if (eq <= 0)
            continue;
        const QString key = part.left(eq);
        const QString value = QUrl::fromPercentEncoding(part.mid(eq + 1).toUtf8());
        if (key.compare(QStringLiteral("xt"), Qt::CaseInsensitive) == 0) {
            const QString prefix = QStringLiteral("urn:btih:");
            if (value.startsWith(prefix, Qt::CaseInsensitive))
                hash = value.mid(prefix.size());
        } else if (key.compare(QStringLiteral("dn"), Qt::CaseInsensitive) == 0) {
            name = value;
        } else if (key.compare(QStringLiteral("tr"), Qt::CaseInsensitive) == 0) {
            if (!value.isEmpty() && !m_trackers.contains(value))
                m_trackers << value;
        }
    }

    if (hash.size() == 40) {
        m_infoHash = QByteArray::fromHex(hash.toLatin1());
    } else if (hash.size() == 32) {
        if (!decodeBase32(hash, &m_infoHash)) {
            fail(QStringLiteral("磁力链接的哈希无效"));
            return;
        }
    } else {
        fail(QStringLiteral("磁力链接缺少有效的 btih 哈希"));
        return;
    }

    m_name = name;
    m_title = name.isEmpty() ? QStringLiteral("磁力链接视频") : name;
    m_haveMetadata = false;
    m_metaPieces.clear();
    m_metaGot = 0;
    m_metaPieceCount = 0;
    m_lastMetadataRetry = 0;
    emit statusMessage(QStringLiteral("正在获取种子元数据…"));
    // 元数据要靠 peer 交换（BEP 9）：先走 tracker，没有 tracker 时靠 DHT 找 peer。
    announce();
}

bool TorrentEngine::applyInfoDict(const QByteArray& infoBytes, QString* error)
{
    BValue info;
    BDecoder decoder(infoBytes);
    if (!decoder.decode(info) || !info.isDict()) {
        *error = QStringLiteral("种子的 info 段解析失败");
        return false;
    }

    m_name = QString::fromUtf8(info.at("name").toBytes());
    if (m_name.isEmpty())
        m_name = QString::fromUtf8(info.at("name.utf-8").toBytes());
    m_pieceLength = info.at("piece length").toInt();
    const QByteArray pieces = info.at("pieces").toBytes();
    if (m_pieceLength <= 0 || pieces.isEmpty() || pieces.size() % 20 != 0) {
        *error = QStringLiteral("种子缺少分块信息");
        return false;
    }

    m_pieceHashes.clear();
    m_pieceHashes.reserve(pieces.size() / 20);
    for (int offset = 0; offset + 20 <= pieces.size(); offset += 20)
        m_pieceHashes << pieces.mid(offset, 20);

    QList<File> files;
    const BValue& fileList = info.at("files");
    if (fileList.isList() && !fileList.list.isEmpty()) {
        qint64 offset = 0;
        for (int fileIndex = 0; fileIndex < fileList.list.size(); ++fileIndex) {
            const BValue& entry = fileList.list.at(fileIndex);
            QStringList parts;
            const BValue& pathList = entry.at("path");
            const BValue& utf8PathList = entry.at("path.utf-8");
            const BValue& effectivePath = pathList.isList() && !pathList.list.isEmpty()
                                              ? pathList
                                              : utf8PathList;
            if (effectivePath.isList()) {
                for (const BValue& item : effectivePath.list) {
                    const QString part = QString::fromUtf8(item.toBytes());
                    if (!part.isEmpty() && part != QLatin1String(".") &&
                        part != QLatin1String(".."))
                        parts << part;
                }
            }
            File file;
            file.path = parts.join(QLatin1Char('/'));
            if (file.path.isEmpty())
                file.path = QStringLiteral("文件 %1").arg(fileIndex + 1);
            file.length = entry.at("length").toInt();
            files << file;
            offset += file.length;
        }
        m_totalSize = offset;
    } else {
        File file;
        file.path = m_name.isEmpty() ? QStringLiteral("种子文件") : m_name;
        file.length = info.at("length").toInt();
        files << file;
        m_totalSize = file.length;
    }

    if (m_totalSize <= 0 || files.isEmpty()) {
        *error = QStringLiteral("种子里没有可播放的内容");
        return false;
    }

    // 默认挑一个文件播：视频文件优先，其次看体积；完整清单交给播放列表展示。
    int best = 0;
    qint64 bestScore = -1;
    for (int i = 0; i < files.size(); ++i) {
        qint64 score = files.at(i).length;
        if (isVideoName(files.at(i).path))
            score += (qint64(1) << 40);
        if (score > bestScore) {
            bestScore = score;
            best = i;
        }
    }
    m_files = files;
    m_selectedFileIndex = best;
    m_fileOffset = 0;
    for (int i = 0; i < best; ++i)
        m_fileOffset += m_files.at(i).length;
    m_fileLength = m_files.at(best).length;
    if (m_fileLength <= 0) {
        *error = QStringLiteral("种子里没有可播放的内容");
        return false;
    }

    m_pieceCount = int(m_pieceHashes.size());
    const int expected =
        int((m_totalSize + m_pieceLength - 1) / m_pieceLength);
    if (m_pieceCount != expected) {
        *error = QStringLiteral("种子分块数量与文件大小不一致");
        return false;
    }

    m_firstPiece = int(m_fileOffset / m_pieceLength);
    m_lastPiece = int((m_fileOffset + m_fileLength - 1) / m_pieceLength);
    m_title = m_name.isEmpty() ? QStringLiteral("种子视频") : m_name;
    if (m_files.size() > 1)
        m_title += QStringLiteral(" · ") + QFileInfo(m_files.at(best).path).fileName();
    m_haveMetadata = true;
    emit metadataReady(m_name.isEmpty() ? m_title : m_name, m_files);
    return true;
}

void TorrentEngine::beginDownload()
{
    m_active = true;
    m_completed.clear();
    m_inflight.clear();
    m_pieceBytes.clear();
    m_nextPiece = m_firstPiece;
    m_appended = 0;
    m_downloaded = 0;
    m_finished = false;
    m_playbackStarted = false;
    m_lastProgressAt = 0;
    m_dataStartedAt = nowMs();
    m_lastDataAt = m_dataStartedAt;
    m_noProgressNoticeShown = false;
    // 切换文件或刚开始下载时，旧分块请求已经失效，不能占着 peer 不放。
    for (PeerConn* conn : m_peers) {
        conn->piece = -1;
        conn->pieceData.clear();
        conn->nextBlock = 0;
        conn->outstanding = 0;
    }

    if (!m_stream)
        m_stream = new StreamServer(this);
    const QString cacheFile =
        QDir::temp().filePath(QStringLiteral("MatrixPlayerBT_%1.mkv")
                                  .arg(QString::fromLatin1(m_infoHash.toHex().left(12))));
    m_streamUrl = m_stream->begin(cacheFile, QByteArrayLiteral("video/x-matroska"));
    if (m_streamUrl.isEmpty()) {
        fail(QStringLiteral("无法启动本地流服务，种子播放不可用"));
        return;
    }

    emit statusMessage(QStringLiteral("正在连接 peer…"));
    announce();

    // 元数据已经有的（.torrent 或刚交换完）：直接给已连上的 peer 派活。
    for (PeerConn* conn : m_peers)
        assignPiece(conn);
}

void TorrentEngine::announce()
{
    m_lastAnnounce = nowMs();
    int httpCount = 0;
    int udpCount = 0;
    for (const QString& tracker : m_trackers) {
        if (tracker.startsWith(QStringLiteral("http"), Qt::CaseInsensitive)) {
            // 同一轮里并发问 3 个 tracker 就够了，再多也不一定更快。
            if (httpCount >= 3)
                continue;
            ++httpCount;

            QByteArray url = tracker.toUtf8();
            url += url.contains('?') ? '&' : '?';
            url += "info_hash=" + percentEncode(m_infoHash);
            url += "&peer_id=" + percentEncode(m_peerId);
            url += "&port=6881&uploaded=0&downloaded=0&left=";
            url += QByteArray::number(m_haveMetadata ? m_totalSize : 0);
            url += "&compact=1&numwant=60&event=started";

            QNetworkRequest request(QUrl::fromEncoded(url));
            request.setHeader(QNetworkRequest::UserAgentHeader,
                              QByteArrayLiteral("MatrixPlayer/1.0.4"));
            request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                                 QNetworkRequest::NoLessSafeRedirectPolicy);
            QNetworkReply* reply = m_net->get(request);
            connect(reply, &QNetworkReply::finished, this,
                    [this, reply] { handleAnnounce(reply); });
        } else if (tracker.startsWith(QStringLiteral("udp://"), Qt::CaseInsensitive)) {
            if (udpCount >= 3)
                continue;
            ++udpCount;
            announceUdp(tracker);
        }
    }

    // 磁力链接往往只有 UDP tracker，甚至一个 tracker 都没有：DHT 是兜底。
    if (m_dht && !m_infoHash.isEmpty())
        m_dht->lookup(m_infoHash);

    if (btDebug())
        qInfo().noquote() << "[bt] announce trackers=" << m_trackers.size()
                          << "http=" << httpCount << "udp=" << udpCount
                          << "dht=" << (m_dht && m_dht->isRunning());

    if (httpCount + udpCount == 0 && (!m_dht || !m_dht->isRunning())) {
        fail(QStringLiteral("这个种子没有可用的 tracker，DHT 也无法启动，暂时取不到 peer"));
    }
}

void TorrentEngine::announceUdp(const QString& tracker)
{
    const QUrl url(tracker);
    if (!url.isValid())
        return;
    const QString host = url.host();
    if (host.isEmpty())
        return;
    const quint16 port = quint16(url.port(80) > 0 ? url.port(80) : 80);

    QHostInfo::lookupHost(host, this, [this, port](const QHostInfo& info) {
        if (!m_active)
            return;
        if (btDebug())
            qInfo().noquote() << "[bt] udp tracker lookup" << info.hostName() << port
                              << "addresses=" << info.addresses().size()
                              << info.errorString();
        for (const QHostAddress& address : info.addresses()) {
            if (address.protocol() != QAbstractSocket::IPv4Protocol)
                continue;
            UdpAnnounce item;
            item.host = address;
            item.port = port;
            item.stage = 0;
            item.sentAt = nowMs();
            sendUdpConnect(item);
            break;  // 一个地址够了，IPv4 多地址时优先第一个
        }
    });
}

void TorrentEngine::sendUdpConnect(const UdpAnnounce& item)
{
    if (!m_udpTracker)
        return;
    const quint32 transaction = QRandomGenerator::global()->generate();
    QByteArray packet;
    packet.reserve(16);
    appendBe64(packet, 0x0000041727101980ULL);  // 协议魔数
    appendBe32(packet, 0);                      // action = connect
    appendBe32(packet, transaction);

    UdpAnnounce pending = item;
    pending.sentAt = nowMs();
    m_udpPending.insert(transaction, pending);
    m_udpTracker->writeDatagram(packet, item.host, item.port);
}

void TorrentEngine::sendUdpAnnounce(const UdpAnnounce& item)
{
    if (!m_udpTracker)
        return;
    const quint32 transaction = QRandomGenerator::global()->generate();
    QByteArray packet;
    packet.reserve(98);
    appendBe64(packet, item.connectionId);
    appendBe32(packet, 1);                       // action = announce
    appendBe32(packet, transaction);
    packet += m_infoHash;                        // 20 字节
    packet += m_peerId;                          // 20 字节
    appendBe64(packet, quint64(m_downloaded));
    appendBe64(packet, quint64(m_haveMetadata ? (std::max)(qint64(0), m_totalSize - m_downloaded)
                                              : 0));
    appendBe64(packet, 0);                       // uploaded
    appendBe32(packet, 2);                       // event = started
    appendBe32(packet, 0);                       // ip，0 表示由 tracker 自己判断
    appendBe32(packet, QRandomGenerator::global()->generate());  // key
    appendBe32(packet, 0xFFFFFFFFu);             // num_want = -1
    packet.append(char((6881 >> 8) & 0xFF));     // port
    packet.append(char(6881 & 0xFF));

    UdpAnnounce pending = item;
    pending.stage = 1;
    pending.sentAt = nowMs();
    m_udpPending.insert(transaction, pending);
    m_udpTracker->writeDatagram(packet, item.host, item.port);
}

void TorrentEngine::readUdpTracker()
{
    while (m_udpTracker && m_udpTracker->hasPendingDatagrams()) {
        QByteArray data;
        data.resize(int(m_udpTracker->pendingDatagramSize()));
        QHostAddress from;
        quint16 fromPort = 0;
        const qint64 read =
            m_udpTracker->readDatagram(data.data(), data.size(), &from, &fromPort);
        if (read < 8)
            continue;
        data.resize(int(read));

        const quint32 action = readBe32(data.constData());
        const quint32 transaction = readBe32(data.constData() + 4);
        if (btDebug())
            qInfo().noquote() << "[bt] udp tracker reply action=" << action
                              << "size=" << data.size() << "tx=" << transaction;
        const auto it = m_udpPending.find(transaction);
        if (it == m_udpPending.end())
            continue;
        const UdpAnnounce item = *it;
        m_udpPending.erase(it);

        if (action == 0 && data.size() >= 16) {
            // connect 响应：带上 connection_id 立刻发 announce。
            UdpAnnounce next = item;
            next.connectionId = readBe64(data.constData() + 8);
            next.stage = 1;
            sendUdpAnnounce(next);
        } else if (action == 1 && data.size() >= 20) {
            if (readBe32(data.constData() + 8) > 0)
                m_announceInterval =
                    (std::max)(60, int(readBe32(data.constData() + 8)));
            for (int offset = 20; offset + 6 <= data.size(); offset += 6) {
                const QByteArray ip =
                    QByteArray::number(quint8(data.at(offset))) + '.' +
                    QByteArray::number(quint8(data.at(offset + 1))) + '.' +
                    QByteArray::number(quint8(data.at(offset + 2))) + '.' +
                    QByteArray::number(quint8(data.at(offset + 3)));
                const quint16 port = readBe16(data.constData() + offset + 4);
                if (port > 0)
                    addPeer(ip, port);
            }
        }
        // action == 3 是 tracker 的 error 响应，忽略即可。
    }
}

void TorrentEngine::handleAnnounce(QNetworkReply* reply)
{
    reply->deleteLater();
    if (!m_active)
        return;
    if (reply->error() != QNetworkReply::NoError)
        return;

    BValue root;
    BDecoder decoder(reply->readAll());
    if (!decoder.decode(root) || !root.isDict())
        return;

    if (root.at("interval").toInt() > 0)
        m_announceInterval = std::max<int>(60, int(root.at("interval").toInt()));

    const BValue& peers = root.at("peers");
    if (peers.isBytes()) {
        const QByteArray compact = peers.toBytes();
        for (int offset = 0; offset + 6 <= compact.size(); offset += 6) {
            const QByteArray ip = QByteArray::number(quint8(compact.at(offset))) + '.' +
                                  QByteArray::number(quint8(compact.at(offset + 1))) + '.' +
                                  QByteArray::number(quint8(compact.at(offset + 2))) + '.' +
                                  QByteArray::number(quint8(compact.at(offset + 3)));
            addPeer(ip, readBe16(compact.constData() + offset + 4));
        }
    } else if (peers.isList()) {
        for (const BValue& item : peers.list) {
            const QByteArray ip = item.at("ip").toBytes();
            const int port = int(item.at("port").toInt());
            if (!ip.isEmpty() && port > 0 && port < 65536)
                addPeer(ip, quint16(port));
        }
    }
}

// ---------------------------------------------------------------- peer 连接

void TorrentEngine::addPeer(const QByteArray& ip, quint16 port)
{
    if (!m_active || port == 0)
        return;
    if (m_peers.size() >= kMaxPeers)
        return;
    const QString key = QStringLiteral("%1:%2").arg(QString::fromLatin1(ip)).arg(port);
    if (m_knownPeers.contains(key))
        return;
    m_knownPeers.insert(key);

    auto* conn = new PeerConn;
    conn->key = key;
    conn->lastRead = nowMs();
    auto* socket = new QTcpSocket(this);
    // QTcpSocket 默认会套用系统代理（Windows 上常见 127.0.0.1:7890）。
    // BitTorrent 的 peer 连接必须是直连：走 HTTP/SOCKS 代理会被对端直接断开。
    socket->setProxy(QNetworkProxy::NoProxy);
    conn->socket = socket;
    const bool firstPeer = !m_peerNoticeShown;
    m_peers << conn;
    if (btDebug())
        qInfo().noquote() << "[bt] connect peer" << key;
    if (firstPeer) {
        m_peerNoticeShown = true;
        emit statusMessage(QStringLiteral("找到 peer，正在建立连接…"));
    }

    connect(socket, &QTcpSocket::connected, this, [this, conn, key] {
        if (btDebug())
            qInfo().noquote() << "[bt] tcp connected" << key;
        sendHandshake(conn);
    });
    connect(socket, &QTcpSocket::readyRead, this, [this, conn] { readPeer(conn); });
    connect(socket, &QTcpSocket::disconnected, this, [this, conn] { dropPeer(conn); });
    connect(socket, &QTcpSocket::errorOccurred, this,
            [this, conn, key](QAbstractSocket::SocketError error) {
        if (btDebug())
            qInfo().noquote() << "[bt] tcp fail" << key << int(error);
        dropPeer(conn);
    });

    socket->connectToHost(QString::fromLatin1(ip), port);
}

void TorrentEngine::dropPeer(PeerConn* conn)
{
    if (!conn)
        return;
    const int index = m_peers.indexOf(conn);
    if (index >= 0)
        m_peers.removeAt(index);
    // tracker 后续轮次可能再次返回同一个 peer；掉线后必须允许重连。
    if (!conn->key.isEmpty())
        m_knownPeers.remove(conn->key);
    if (conn->piece >= 0)
        m_inflight.remove(conn->piece);
    if (conn->socket) {
        conn->socket->disconnect(this);
        conn->socket->abort();
        conn->socket->deleteLater();
        conn->socket = nullptr;
    }
    delete conn;
}

void TorrentEngine::sendHandshake(PeerConn* conn)
{
    if (!conn || !conn->socket)
        return;
    QByteArray handshake;
    handshake.append(char(19));
    handshake.append("BitTorrent protocol");
    QByteArray reserved(8, 0);
    reserved[5] = char(0x10); // 扩展协议（磁力元数据要用）
    handshake.append(reserved);
    handshake.append(m_infoHash);
    handshake.append(m_peerId);
    conn->socket->write(handshake);
}

void TorrentEngine::sendExtendedHandshake(PeerConn* conn)
{
    if (!conn || !conn->socket)
        return;
    // {"m":{"ut_metadata":1}}：告诉对端「元数据消息请发 id=1」。
    QByteArray payload = "d1:md11:ut_metadatai1eee";
    QByteArray message(6, 0);
    message[3] = char(payload.size() + 2);
    message[4] = char(20);
    message[5] = char(0);
    message.append(payload);
    conn->socket->write(message);
}

void TorrentEngine::readPeer(PeerConn* conn)
{
    if (!conn || !conn->socket)
        return;
    conn->buffer.append(conn->socket->readAll());
    conn->lastRead = nowMs();

    if (!conn->handshaked) {
        if (conn->buffer.size() < 68)
            return;
        if (quint8(conn->buffer.at(0)) != 19 ||
            conn->buffer.mid(1, 19) != QByteArrayLiteral("BitTorrent protocol")) {
            dropPeer(conn);
            return;
        }
        if (conn->buffer.mid(28, 20) != m_infoHash) {
            dropPeer(conn);
            return;
        }
        conn->buffer.remove(0, 68);
        conn->handshaked = true;
        if (btDebug())
            qInfo().noquote() << "[bt] handshake ok"
                              << conn->socket->peerAddress().toString()
                              << conn->socket->peerPort();
        sendExtendedHandshake(conn);

        // 对端支持扩展协议的话，先问元数据；普通种子直接 interested。
        QByteArray interested(5, 0);
        interested[3] = char(1);
        interested[4] = char(2);
        conn->socket->write(interested);

        if (!m_haveMetadata) {
            // 等对端的扩展握手回来再请求元数据。
        } else {
            assignPiece(conn);
        }
    }

    while (conn->buffer.size() >= 4) {
        const quint32 length = readBe32(conn->buffer.constData());
        if (length > 2 * 1024 * 1024) {
            dropPeer(conn);
            return;
        }
        if (conn->buffer.size() < int(4 + length))
            break;
        const QByteArray message = conn->buffer.mid(4, int(length));
        conn->buffer.remove(0, int(4 + length));
        if (message.isEmpty())
            continue; // keep-alive
        const int id = quint8(message.at(0));
        handlePeerMessage(conn, id, message.mid(1));
        if (!m_peers.contains(conn))
            return; // 处理过程中被丢弃
    }
}

void TorrentEngine::handlePeerMessage(PeerConn* conn, int id, const QByteArray& payload)
{
    switch (id) {
    case 0: // choke
        conn->choked = true;
        break;
    case 1: // unchoke
        conn->choked = false;
        assignPiece(conn);
        break;
    case 4: { // have
        if (payload.size() >= 4) {
            const int index = int(readBe32(payload.constData()));
            if (index >= 0 && index < m_pieceCount) {
                if (conn->have.isEmpty())
                    conn->have.resize(m_pieceCount);
                conn->have.setBit(index);
            }
        }
        break;
    }
    case 5: { // bitfield
        conn->have = QBitArray(m_pieceCount, false);
        for (int i = 0; i < m_pieceCount && i / 8 < payload.size(); ++i) {
            const bool set = (quint8(payload.at(i / 8)) >> (7 - (i % 8))) & 1;
            conn->have.setBit(i, set);
        }
        assignPiece(conn);
        break;
    }
    case 7: // piece
        handlePieceMessage(conn, payload);
        break;
    case 20: { // extended
        if (payload.isEmpty())
            break;
        const int extId = quint8(payload.at(0));
        const QByteArray body = payload.mid(1);
        if (extId == 0) {
            BValue handshake;
            BDecoder decoder(body);
            if (decoder.decodePrefix(handshake) && handshake.isDict()) {
                const BValue& map = handshake.at("m");
                const qint64 utMetadata = map.at("ut_metadata").toInt();
                if (utMetadata > 0 && utMetadata < 256)
                    conn->metaExtId = int(utMetadata);
            }
            if (btDebug())
                qInfo().noquote() << "[bt] ext handshake metaExtId=" << conn->metaExtId;
            if (!m_haveMetadata && conn->metaExtId > 0)
                requestMetadataPiece(conn);
        } else if (!m_haveMetadata) {
            handleMetadataPiece(body);
        }
        break;
    }
    default:
        break;
    }
}

// ---------------------------------------------------------------- 下载

int TorrentEngine::pieceSize(int index) const
{
    if (index < 0 || index >= m_pieceCount)
        return 0;
    if (index == m_pieceCount - 1) {
        const qint64 last = m_totalSize - qint64(index) * m_pieceLength;
        return int(std::max<qint64>(0, last));
    }
    return int(m_pieceLength);
}

void TorrentEngine::assignPiece(PeerConn* conn)
{
    if (!m_active || !m_haveMetadata || m_finished || conn->choked || conn->piece >= 0)
        return;
    if (!conn->have.isEmpty() && conn->have.count(true) == 0)
        return;

    for (int index = m_nextPiece;
         index <= m_lastPiece && index < m_nextPiece + kPieceWindow; ++index) {
        if (m_completed.contains(index) || m_inflight.contains(index))
            continue;
        if (!conn->have.isEmpty() && !conn->have.testBit(index))
            continue;
        conn->piece = index;
        conn->pieceData.clear();
        conn->nextBlock = 0;
        conn->outstanding = 0;
        m_inflight.insert(index, conn);
        requestBlocks(conn);
        return;
    }
}

void TorrentEngine::requestBlocks(PeerConn* conn)
{
    if (!conn || !conn->socket || conn->piece < 0)
        return;
    const int size = pieceSize(conn->piece);
    while (conn->outstanding < kMaxBlockRequests && conn->nextBlock < size) {
        const int length = std::min(kBlockSize, size - conn->nextBlock);
        QByteArray message(17, 0);
        message[3] = char(13);
        message[4] = char(6); // request
        putBe32(message, 5, quint32(conn->piece));
        putBe32(message, 9, quint32(conn->nextBlock));
        putBe32(message, 13, quint32(length));
        conn->socket->write(message);
        conn->nextBlock += length;
        ++conn->outstanding;
    }
}

void TorrentEngine::handlePieceMessage(PeerConn* conn, const QByteArray& payload)
{
    if (payload.size() < 8)
        return;
    const int index = int(readBe32(payload.constData()));
    const int begin = int(readBe32(payload.constData() + 4));
    if (conn->piece != index)
        return;
    if (begin != conn->pieceData.size())
        return;
    conn->pieceData.append(payload.mid(8));
    if (conn->outstanding > 0)
        --conn->outstanding;

    if (conn->pieceData.size() >= pieceSize(index)) {
        const QByteArray data = conn->pieceData;
        conn->piece = -1;
        conn->pieceData.clear();
        conn->outstanding = 0;
        finishPiece(conn, index, data);
    } else {
        requestBlocks(conn);
    }
}

void TorrentEngine::finishPiece(PeerConn* conn, int index, const QByteArray& data)
{
    m_inflight.remove(index);
    if (index >= 0 && index < m_pieceHashes.size() &&
        QCryptographicHash::hash(data, QCryptographicHash::Sha1) == m_pieceHashes.at(index)) {
        m_completed.insert(index);
        m_pieceBytes.insert(index, data);
        m_lastDataAt = nowMs();
        flushReadyPieces();
    }
    assignPiece(conn);
}

void TorrentEngine::flushReadyPieces()
{
    while (m_nextPiece <= m_lastPiece && m_pieceBytes.contains(m_nextPiece)) {
        const QByteArray data = m_pieceBytes.take(m_nextPiece);
        const qint64 pieceStart = qint64(m_nextPiece) * m_pieceLength;
        const qint64 pieceEnd = pieceStart + data.size();
        const qint64 from = std::max(pieceStart, m_fileOffset);
        const qint64 to = std::min(pieceEnd, m_fileOffset + m_fileLength);
        if (to > from) {
            const QByteArray chunk =
                data.mid(int(from - pieceStart), int(to - from));
            if (m_stream)
                m_stream->append(chunk);
            m_appended += chunk.size();
        }
        ++m_nextPiece;
        m_downloaded += data.size();
        maybeStartPlayback();
    }

    if (m_nextPiece > m_lastPiece && !m_finished)
        finishDownload();
}

void TorrentEngine::maybeStartPlayback()
{
    if (m_playbackStarted || m_streamUrl.isEmpty())
        return;
    const qint64 need = std::min<qint64>(kStartBytes, m_fileLength);
    if (m_appended < need && !m_finished)
        return;
    m_playbackStarted = true;
    emit statusMessage(QStringLiteral("开始边下边播：%1").arg(m_title));
    emit ready(m_streamUrl, m_title);
}

void TorrentEngine::finishDownload()
{
    m_finished = true;
    // 文件比开播缓冲还小的时候，flushReadyPieces 里调用 maybeStartPlayback 时
    // m_finished 还是 false，会被「还没下完」挡回去；这里补一次，否则小文件永远不开播。
    maybeStartPlayback();
    emit progress(m_downloaded, m_totalSize);
    emit statusMessage(QStringLiteral("种子已下载完成：%1").arg(m_title));
    // 直接 end() 会让还没连上来的播放器连不到服务，留一段时间再收尾。
    QTimer::singleShot(8000, this, [this] {
        if (m_stream && m_finished)
            m_stream->end();
    });
}

// ---------------------------------------------------------------- 磁力元数据

void TorrentEngine::requestMetadataPiece(PeerConn* conn)
{
    if (!conn || !conn->socket || conn->metaExtId <= 0 || m_haveMetadata)
        return;

    int piece = -1;
    if (m_metaPieceCount <= 0) {
        if (m_metaGot > 0)
            return; // 已经请求过第 0 块
        piece = 0;
    } else {
        for (int i = 0; i < m_metaPieceCount; ++i) {
            if (i < m_metaPieces.size() && m_metaPieces.at(i).isEmpty()) {
                piece = i;
                break;
            }
        }
    }
    if (piece < 0)
        return;

    QMap<QByteArray, QByteArray> fields;
    fields.insert(QByteArrayLiteral("msg_type"), encodeIntMsg(0));
    fields.insert(QByteArrayLiteral("piece"), encodeIntMsg(piece));
    const QByteArray payload = encodeDict(fields);

    QByteArray message(6, 0);
    message[3] = char(payload.size() + 2);
    message[4] = char(20);
    message[5] = char(conn->metaExtId);
    message.append(payload);
    conn->socket->write(message);
}

void TorrentEngine::handleMetadataPiece(const QByteArray& payload)
{
    BValue header;
    BDecoder decoder(payload);
    if (!decoder.decodePrefix(header) || !header.isDict())
        return;
    if (int(header.at("msg_type").toInt()) != 1)
        return;

    const int piece = int(header.at("piece").toInt());
    const int totalSize = int(header.at("total_size").toInt());
    if (piece < 0 || totalSize <= 0 || totalSize > 64 * 1024 * 1024)
        return;

    const int count = (totalSize + kMetadataPieceSize - 1) / kMetadataPieceSize;
    if (m_metaPieceCount != count) {
        m_metaPieceCount = count;
        m_metaPieces.clear();
        m_metaPieces.resize(count);
        m_metaGot = 0;
    }
    if (piece >= count)
        return;

    const QByteArray data = payload.mid(decoder.position());
    if (m_metaPieces.at(piece).isEmpty() && !data.isEmpty()) {
        m_metaPieces[piece] = data;
        ++m_metaGot;
    }

    if (m_metaGot < m_metaPieceCount) {
        // 继续向支持元数据的 peer 要下一块。
        for (PeerConn* conn : m_peers) {
            if (conn->metaExtId > 0) {
                requestMetadataPiece(conn);
                break;
            }
        }
        return;
    }

    QByteArray metadata;
    for (const QByteArray& chunk : m_metaPieces)
        metadata += chunk;
    if (metadata.size() > totalSize)
        metadata.truncate(totalSize);
    if (QCryptographicHash::hash(metadata, QCryptographicHash::Sha1) != m_infoHash) {
        // 校验不过就重来一轮。
        m_metaPieces.clear();
        m_metaGot = 0;
        m_metaPieceCount = 0;
        return;
    }

    QString error;
    if (!applyInfoDict(metadata, &error)) {
        fail(error);
        return;
    }
    emit statusMessage(QStringLiteral("种子信息已就绪：%1").arg(m_title));
    beginDownload();
}

// ---------------------------------------------------------------- 定时检查

void TorrentEngine::onTick()
{
    if (!m_active)
        return;
    const qint64 now = nowMs();

    // 掉线的 peer：超时无数据直接断开，释放它占的块。
    for (int i = m_peers.size() - 1; i >= 0; --i) {
        PeerConn* conn = m_peers.at(i);
        if (!conn->socket) {
            dropPeer(conn);
            continue;
        }
        if (now - conn->lastRead > kPeerIdleMs)
            dropPeer(conn);
    }

    if (now - m_lastProgressAt > 800)
        m_lastProgressAt = now;
    emit progress(m_downloaded, m_totalSize);

    // UDP tracker 的消息丢了就丢掉，下一轮重新 connect。
    for (auto it = m_udpPending.begin(); it != m_udpPending.end();) {
        if (now - it->sentAt > kUdpTrackerTimeoutMs)
            it = m_udpPending.erase(it);
        else
            ++it;
    }

    if (m_finished || !m_active)
        return;

    // 磁力链接只有先通过 BEP 9 换到 info 段，才可能有文件列表。
    // 某些网络会屏蔽 UDP/tracker/DHT，这里给出明确反馈，避免列表长期空着却没有任何解释。
    if (!m_haveMetadata) {
        if (now - m_startedAt > 15000 && now - m_lastMetadataNoticeAt > 15000) {
            m_lastMetadataNoticeAt = now;
            emit statusMessage(QStringLiteral("仍在获取种子元数据…正在通过 tracker / DHT 寻找能提供种子信息的 peer。"));
        }
        if (now - m_startedAt > 90000) {
            fail(QStringLiteral("90 秒内未获取到种子元数据，无法读取文件列表。"
                                "当前网络可能屏蔽 BT 流量；如有 .torrent 文件，请直接添加该文件。"));
            return;
        }
        // BEP 9 请求可能丢失或对方响应慢：定期向所有支持 ut_metadata 的 peer 重发。
        if (now - m_lastMetadataRetry > 5000) {
            m_lastMetadataRetry = now;
            for (PeerConn* conn : m_peers) {
                if (conn->handshaked && conn->metaExtId > 0)
                    requestMetadataPiece(conn);
            }
        }
    }

    if (m_haveMetadata && !m_playbackStarted) {
        if (!m_noProgressNoticeShown && now - m_dataStartedAt > 12000 && m_downloaded == 0) {
            m_noProgressNoticeShown = true;
            emit statusMessage(QStringLiteral("种子信息已就绪，正在等待 peer 传输数据…"));
        }
        // 已连上 peer 不等于能下数据：给 choke、空 bitfield、失效 peer 一个明确出口。
        if (now - m_lastDataAt > 60000) {
            fail(QStringLiteral("种子信息已获取，但 60 秒内没有新的分块数据。"
                                "请换一个种子或网络环境重试。"));
            return;
        }
    }

    // 没 peer 了、也没下起来：再问一次 tracker / DHT。
    const bool hasTracker = !m_trackers.isEmpty();
    // 元数据没拿到之前不能按 tracker 的 interval 等，必须持续刷新 peer 列表。
    const qint64 retryMs = m_haveMetadata
                               ? (hasTracker
                                      ? (std::min)(qint64(m_announceInterval) * 1000,
                                                   qint64(120000))
                                      : 15000)
                               : 15000;
    if ((hasTracker || (m_dht && m_dht->isRunning())) &&
        now - m_lastAnnounce > retryMs &&
        (m_peers.size() < 6 || !m_haveMetadata)) {
        announce();
    }

    if (m_peers.isEmpty() && now - m_startedAt > kGiveUpMs) {
        if (!m_knownPeers.isEmpty()) {
            fail(QStringLiteral("找到了 %1 个 peer，但都没能建立数据连接。"
                                "可能被网络限制，换一个网络环境再试。")
                     .arg(m_knownPeers.size()));
        } else {
            fail(QStringLiteral("没有找到可以提供数据的 peer。tracker 和 DHT 都没回应，"
                                "可以换一个更热门的种子，或确认当前网络没有屏蔽 BT 流量。"));
        }
        return;
    }
    if (m_haveMetadata && !m_finished) {
        for (PeerConn* conn : m_peers)
            assignPiece(conn);
    }
}
