#include "core/Dht.h"

#include <QDateTime>
#include <QDebug>
#include <QHostAddress>
#include <QHostInfo>
#include <QMap>
#include <QRandomGenerator>
#include <QTimer>
#include <QUdpSocket>

#include <algorithm>

namespace {

// 与 TorrentEngine 共用同一个排查开关。
bool btDebug()
{
    static const bool enabled = qEnvironmentVariableIsSet("MATRIXPLAYER_BT_DEBUG");
    return enabled;
}

constexpr int kMaxNodes = 400;
constexpr int kMaxQueriesPerPump = 8;
constexpr int kMaxPendingQueries = 48;
constexpr qint64 kQueryTimeoutMs = 6000;
constexpr qint64 kBootstrapRetryMs = 12000;
constexpr qint64 kRefillIntervalMs = 8000;
constexpr int kMaxRounds = 4;

qint64 nowMs()
{
    return QDateTime::currentMSecsSinceEpoch();
}

QByteArray randomBytes(int size)
{
    QByteArray out(size, '\0');
    for (int i = 0; i < size; ++i)
        out[i] = char(QRandomGenerator::global()->bounded(256));
    return out;
}

QByteArray nodeKey(const QByteArray& ip, quint16 port)
{
    return ip + ':' + QByteArray::number(port);
}

// ---------------------------------------------------------------- bencode

struct BVal {
    enum class T { Invalid, Int, Bytes, List, Dict };

    T t = T::Invalid;
    qint64 num = 0;
    QByteArray bytes;
    QList<BVal> list;
    QMap<QByteArray, BVal> dict;

    bool isDict() const { return t == T::Dict; }
    bool isBytes() const { return t == T::Bytes; }
    bool isList() const { return t == T::List; }

    const BVal& at(const char* key) const
    {
        static const BVal empty;
        const auto it = dict.constFind(QByteArray(key));
        return it == dict.constEnd() ? empty : it.value();
    }
    QByteArray toBytes() const { return t == T::Bytes ? bytes : QByteArray(); }
};

class BDec {
public:
    explicit BDec(const QByteArray& data) : m_data(data) {}

    bool decode(BVal& out)
    {
        m_pos = 0;
        return value(out) && m_pos == m_data.size();
    }

private:
    bool value(BVal& out)
    {
        if (m_pos >= m_data.size())
            return false;
        const char c = m_data.at(m_pos);
        if (c == 'i') {
            const int end = m_data.indexOf('e', m_pos + 1);
            if (end < 0)
                return false;
            out.t = BVal::T::Int;
            out.num = m_data.mid(m_pos + 1, end - m_pos - 1).toLongLong();
            m_pos = end + 1;
            return true;
        }
        if (c == 'l') {
            ++m_pos;
            out.t = BVal::T::List;
            out.list.clear();
            while (m_pos < m_data.size()) {
                if (m_data.at(m_pos) == 'e') {
                    ++m_pos;
                    return true;
                }
                BVal item;
                if (!value(item))
                    return false;
                out.list.append(item);
            }
            return false;
        }
        if (c == 'd') {
            ++m_pos;
            out.t = BVal::T::Dict;
            out.dict.clear();
            while (m_pos < m_data.size()) {
                if (m_data.at(m_pos) == 'e') {
                    ++m_pos;
                    return true;
                }
                BVal key;
                if (!value(key) || !key.isBytes())
                    return false;
                BVal item;
                if (!value(item))
                    return false;
                out.dict.insert(key.bytes, item);
            }
            return false;
        }
        const int colon = m_data.indexOf(':', m_pos);
        if (colon <= m_pos)
            return false;
        bool ok = false;
        const int length = m_data.mid(m_pos, colon - m_pos).toInt(&ok);
        if (!ok || length < 0 || colon + 1 + length > m_data.size())
            return false;
        out.t = BVal::T::Bytes;
        out.bytes = m_data.mid(colon + 1, length);
        m_pos = colon + 1 + length;
        return true;
    }

    const QByteArray& m_data;
    int m_pos = 0;
};

QByteArray beStr(const QByteArray& raw)
{
    return QByteArray::number(raw.size()) + ':' + raw;
}

} // namespace

Dht::Dht(QObject* parent)
    : QObject(parent)
{
    m_nodeId = randomBytes(20);
    m_timer = new QTimer(this);
    m_timer->setInterval(1000);
    connect(m_timer, &QTimer::timeout, this, &Dht::pump);
}

Dht::~Dht()
{
    stop();
}

void Dht::start()
{
    if (m_running)
        return;

    m_socket = new QUdpSocket(this);
    if (!m_socket->bind(QHostAddress::AnyIPv4, 0)) {
        m_socket->deleteLater();
        m_socket = nullptr;
        emit statusMessage(QStringLiteral("DHT 启动失败，只能依赖 tracker 找 peer"));
        return;
    }
    connect(m_socket, &QUdpSocket::readyRead, this, &Dht::readSocket);

    m_running = true;
    m_timer->start();
    m_lastBootstrap = 0;
    bootstrap();
}

void Dht::stop()
{
    m_running = false;
    if (m_timer)
        m_timer->stop();
    if (m_socket) {
        m_socket->disconnect(this);
        m_socket->abort();
        m_socket->deleteLater();
        m_socket = nullptr;
    }
    m_nodes.clear();
    m_queries.clear();
    m_queried.clear();
    m_queue.clear();
    m_reported.clear();
    m_infoHash.clear();
    m_bootstrapped = false;
    m_round = 0;
}

void Dht::lookup(const QByteArray& infoHash)
{
    if (infoHash.size() != 20)
        return;
    if (!m_running)
        start();
    if (!m_running)
        return;

    m_infoHash = infoHash;
    m_queried.clear();
    m_queue.clear();
    m_round = 0;
    m_lastRefill = 0;
    refillQueue();
    if (m_queue.isEmpty() && nowMs() - m_lastBootstrap > 2000) {
        m_lastBootstrap = nowMs();
        bootstrap();
    }
    if (!m_bootstrapped)
        emit statusMessage(QStringLiteral("正在通过 DHT 查找 peer…"));
}

void Dht::bootstrap()
{
    static const char* hosts[] = {
        "dht.transmissionbt.com",
        "router.bittorrent.com",
        "router.utorrent.com",
        "dht.libtorrent.org",
        "dht.aelitis.com",
    };
    m_bootstrapped = true;
    for (const char* host : hosts) {
        QHostInfo::lookupHost(QString::fromLatin1(host), this,
                              [this](const QHostInfo& info) {
            if (!m_running)
                return;
            const QByteArray target = randomBytes(20);
            for (const QHostAddress& address : info.addresses()) {
                if (address.protocol() != QAbstractSocket::IPv4Protocol)
                    continue;
                if (btDebug())
                    qInfo().noquote() << "[dht] bootstrap" << info.hostName()
                                      << address.toString();
                sendFindNode(address.toString().toLatin1(), 6881, target);
            }
        });
    }
}

void Dht::sendFindNode(const QByteArray& ip, quint16 port, const QByteArray& target)
{
    const QByteArray transaction = nextTransaction();
    QByteArray args("d");
    args += beStr("id") + beStr(m_nodeId);
    args += beStr("target") + beStr(target);
    args += 'e';

    QByteArray packet("d");
    packet += beStr("a") + args;
    packet += beStr("q") + beStr("find_node");
    packet += beStr("t") + beStr(transaction);
    packet += beStr("y") + beStr("q");
    packet += 'e';

    m_queries.insert(transaction, Query{ip, port, nowMs()});
    sendPacket(packet, ip, port);
}

void Dht::sendGetPeers(const QByteArray& ip, quint16 port)
{
    if (m_infoHash.size() != 20)
        return;
    const QByteArray transaction = nextTransaction();
    QByteArray args("d");
    args += beStr("id") + beStr(m_nodeId);
    args += beStr("info_hash") + beStr(m_infoHash);
    args += 'e';

    QByteArray packet("d");
    packet += beStr("a") + args;
    packet += beStr("q") + beStr("get_peers");
    packet += beStr("t") + beStr(transaction);
    packet += beStr("y") + beStr("q");
    packet += 'e';

    m_queries.insert(transaction, Query{ip, port, nowMs()});
    sendPacket(packet, ip, port);
}

void Dht::sendPacket(const QByteArray& payload, const QByteArray& ip, quint16 port)
{
    if (!m_socket || ip.isEmpty() || port == 0)
        return;
    QHostAddress address;
    if (!address.setAddress(QString::fromLatin1(ip)))
        return;
    m_socket->writeDatagram(payload, address, port);
}

void Dht::readSocket()
{
    while (m_socket && m_socket->hasPendingDatagrams()) {
        QByteArray data;
        data.resize(int(m_socket->pendingDatagramSize()));
        QHostAddress from;
        quint16 fromPort = 0;
        const qint64 read = m_socket->readDatagram(data.data(), data.size(), &from, &fromPort);
        if (read <= 0)
            continue;
        data.resize(int(read));
        // 只收 IPv4，省掉 IPv6 的 18 字节 compact 节点格式。
        if (from.protocol() != QAbstractSocket::IPv4Protocol)
            continue;
        handleMessage(data, from.toString().toLatin1(), fromPort);
    }
}

void Dht::handleMessage(const QByteArray& packet, const QByteArray& fromIp, quint16 fromPort)
{
    BVal root;
    BDec decoder(packet);
    if (!decoder.decode(root) || !root.isDict())
        return;

    const QByteArray transaction = root.at("t").toBytes();
    if (!transaction.isEmpty())
        m_queries.remove(transaction);

    const QByteArray type = root.at("y").toBytes();
    if (type != "r")
        return;

    const BVal& reply = root.at("r");
    if (!reply.isDict())
        return;

    const QByteArray id = reply.at("id").toBytes();
    if (id.size() >= 20)
        noteNode(id, fromIp, fromPort);

    const QByteArray nodes = reply.at("nodes").toBytes();
    if (!nodes.isEmpty())
        addNodes(nodes);

    const BVal& values = reply.at("values");
    if (values.isList()) {
        if (btDebug())
            qInfo().noquote() << "[dht] values" << values.list.size() << "nodes" << m_nodes.size();
        for (const BVal& entry : values.list) {
            const QByteArray compact = entry.toBytes();
            if (compact.size() != 6)
                continue;
            const QByteArray ip =
                QByteArray::number(quint8(compact.at(0))) + '.' +
                QByteArray::number(quint8(compact.at(1))) + '.' +
                QByteArray::number(quint8(compact.at(2))) + '.' +
                QByteArray::number(quint8(compact.at(3)));
            const quint16 port = quint16((quint8(compact.at(4)) << 8) | quint8(compact.at(5)));
            if (port == 0)
                continue;
            const QString key = QStringLiteral("%1:%2").arg(QString::fromLatin1(ip)).arg(port);
            if (m_reported.contains(key))
                continue;
            m_reported.insert(key);
            emit peerFound(ip, port);
        }
    }
}

void Dht::addNodes(const QByteArray& compact)
{
    if (compact.size() % 26 != 0)
        return;
    for (int offset = 0; offset + 26 <= compact.size(); offset += 26) {
        const QByteArray id = compact.mid(offset, 20);
        const QByteArray ip =
            QByteArray::number(quint8(compact.at(offset + 20))) + '.' +
            QByteArray::number(quint8(compact.at(offset + 21))) + '.' +
            QByteArray::number(quint8(compact.at(offset + 22))) + '.' +
            QByteArray::number(quint8(compact.at(offset + 23)));
        const quint16 port =
            quint16((quint8(compact.at(offset + 24)) << 8) | quint8(compact.at(offset + 25)));
        if (port == 0 || ip.startsWith("0."))
            continue;
        noteNode(id, ip, port);
    }
}

void Dht::noteNode(const QByteArray& id, const QByteArray& ip, quint16 port)
{
    if (ip.isEmpty() || port == 0 || id.size() < 20)
        return;
    const QByteArray key = nodeKey(ip, port);
    auto it = m_nodes.find(key);
    if (it != m_nodes.end()) {
        if (it->id.isEmpty())
            it->id = id;
        return;
    }
    if (m_nodes.size() >= kMaxNodes) {
        // 表满了就丢掉一个失败的节点，腾位置给新节点。
        for (auto stale = m_nodes.begin(); stale != m_nodes.end(); ++stale) {
            if (stale->failures >= 2) {
                m_nodes.erase(stale);
                break;
            }
        }
        if (m_nodes.size() >= kMaxNodes)
            return;
    }
    Node node;
    node.id = id;
    node.ip = ip;
    node.port = port;
    m_nodes.insert(key, node);
}

void Dht::refillQueue()
{
    if (m_nodes.isEmpty())
        return;
    QList<QByteArray> candidates;
    candidates.reserve(m_nodes.size());
    for (auto it = m_nodes.constBegin(); it != m_nodes.constEnd(); ++it) {
        if (it->failures >= 3)
            continue;
        if (m_queried.contains(it.key()))
            continue;
        candidates << it.key();
    }
    if (candidates.isEmpty())
        return;

    // 随机打散，避免总问同几个节点。
    for (int i = candidates.size() - 1; i > 0; --i)
        candidates.swapItemsAt(i, QRandomGenerator::global()->bounded(i + 1));

    const int take = std::min<int>(candidates.size(), 32);
    for (int i = 0; i < take; ++i)
        m_queue << candidates.at(i);
}

void Dht::pump()
{
    if (!m_running)
        return;
    const qint64 now = nowMs();

    // 超时的查询：记一次失败，之后不再优先问它。
    for (auto it = m_queries.begin(); it != m_queries.end();) {
        if (now - it->sentAt > kQueryTimeoutMs) {
            auto node = m_nodes.find(nodeKey(it->ip, it->port));
            if (node != m_nodes.end())
                node->failures += 1;
            it = m_queries.erase(it);
        } else {
            ++it;
        }
    }

    int sent = 0;
    while (!m_queue.isEmpty() && sent < kMaxQueriesPerPump &&
           m_queries.size() < kMaxPendingQueries) {
        const QByteArray key = m_queue.takeFirst();
        auto node = m_nodes.find(key);
        if (node == m_nodes.end() || node->failures >= 3)
            continue;
        if (m_infoHash.size() == 20) {
            m_queried.insert(key);
            node->lastQuery = now;
            sendGetPeers(node->ip, node->port);
        } else {
            sendFindNode(node->ip, node->port, m_nodeId);
        }
        ++sent;
    }

    if (m_infoHash.size() != 20) {
        if (m_nodes.size() < 8 && now - m_lastBootstrap > kBootstrapRetryMs) {
            m_lastBootstrap = now;
            bootstrap();
        }
        return;
    }

    if (!m_queries.isEmpty() || !m_queue.isEmpty())
        return;
    if (now - m_lastRefill < kRefillIntervalMs)
        return;
    m_lastRefill = now;

    // 一轮问完还是没结果：把「问过的」清掉再问一轮，之后重新引导。
    if (m_round < kMaxRounds) {
        ++m_round;
        m_queried.clear();
        refillQueue();
        if (!m_queue.isEmpty())
            return;
    }
    if (now - m_lastBootstrap > kBootstrapRetryMs) {
        m_lastBootstrap = now;
        m_bootstrapped = false;
        bootstrap();
    }
}

QByteArray Dht::nextTransaction()
{
    QByteArray transaction(2, '\0');
    do {
        const quint32 value = QRandomGenerator::global()->generate();
        transaction[0] = char(value & 0xFF);
        transaction[1] = char((value >> 8) & 0xFF);
    } while (m_queries.contains(transaction));
    return transaction;
}
