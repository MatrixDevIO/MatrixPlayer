#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>

class QUdpSocket;
class QTimer;

// 极简 DHT 客户端（BEP 5）：只做「按 info hash 找 peer 地址」这一件事。
// 不做完整路由表维护、不处理别人的查询、也不 announce_peer —— 磁力链接
// 只需要能从 DHT 里捞出可连的 peer，其余交给普通的 peer 协议。
class Dht : public QObject {
    Q_OBJECT

public:
    explicit Dht(QObject* parent = nullptr);
    ~Dht() override;

    // 绑定本地 UDP 端口并连接引导节点；失败时只是没有 DHT，不影响 tracker。
    void start();
    void stop();
    bool isRunning() const { return m_running; }

    // 持续为该 info hash 查找 peer，直到 stop()。
    void lookup(const QByteArray& infoHash);

signals:
    void peerFound(const QByteArray& ip, quint16 port);
    void statusMessage(const QString& message);

private:
    struct Node {
        QByteArray id;
        QByteArray ip;
        quint16 port = 0;
        qint64 lastQuery = 0;
        int failures = 0;
    };
    struct Query {
        QByteArray ip;
        quint16 port = 0;
        qint64 sentAt = 0;
    };

    void bootstrap();
    void sendFindNode(const QByteArray& ip, quint16 port, const QByteArray& target);
    void sendGetPeers(const QByteArray& ip, quint16 port);
    void sendPacket(const QByteArray& payload, const QByteArray& ip, quint16 port);
    void readSocket();
    void handleMessage(const QByteArray& packet, const QByteArray& fromIp, quint16 fromPort);
    void addNodes(const QByteArray& compact);
    void noteNode(const QByteArray& id, const QByteArray& ip, quint16 port);
    void refillQueue();
    void pump();
    QByteArray nextTransaction();

    QUdpSocket* m_socket = nullptr;
    QTimer* m_timer = nullptr;
    QByteArray m_nodeId;
    QHash<QByteArray, Node> m_nodes;    // key = "ip:port"
    QSet<QByteArray> m_queried;
    QList<QByteArray> m_queue;
    QHash<QByteArray, Query> m_queries; // key = transaction id
    QSet<QString> m_reported;
    QByteArray m_infoHash;
    bool m_running = false;
    bool m_bootstrapped = false;
    qint64 m_lastBootstrap = 0;
    qint64 m_lastRefill = 0;
    int m_round = 0;
};
