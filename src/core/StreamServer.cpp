#include "core/StreamServer.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QMetaObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>

#include <memory>

namespace {

// 单次从文件读出的块大小，以及允许积压在 socket 内核缓冲里的上限。
// 本地回环很快，但解码速度有限，留出余量避免频繁唤醒。
constexpr qint64 kChunkSize = 256 * 1024;
constexpr qint64 kMaxPendingBytes = 4 * 1024 * 1024;

QByteArray chunkFrame(const QByteArray& data)
{
    QByteArray frame;
    frame.reserve(data.size() + 24);
    frame += QByteArray::number(data.size(), 16).toUpper();
    frame += "\r\n";
    frame += data;
    frame += "\r\n";
    return frame;
}

} // namespace

// 实际干活的线程对象：监听端口、写文件、向播放器推数据。
class StreamWorker : public QObject {
    Q_OBJECT

public:
    explicit StreamWorker(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    ~StreamWorker() override { release(); }

    Q_INVOKABLE QString start(const QString& filePath, const QByteArray& contentType)
    {
        release();

        const QFileInfo info(filePath);
        if (!QDir().mkpath(info.absolutePath()))
            return QString();

        m_writer = std::make_unique<QFile>(filePath);
        if (!m_writer->open(QIODevice::WriteOnly | QIODevice::Truncate))
            return QString();

        m_filePath = filePath;
        m_contentType = contentType;
        m_writePos = 0;
        m_active = true;

        if (!m_server) {
            m_server = new QTcpServer(this);
            connect(m_server, &QTcpServer::newConnection, this,
                    &StreamWorker::onNewConnection);
        }
        if (!m_server->isListening() && !m_server->listen(QHostAddress::LocalHost, 0)) {
            m_active = false;
            m_writer.reset();
            return QString();
        }
        return QStringLiteral("http://127.0.0.1:%1/stream.mkv").arg(m_server->serverPort());
    }

public slots:
    void appendData(const QByteArray& data)
    {
        if (!m_active || data.isEmpty())
            return;
        if (m_writer) {
            const qint64 written = m_writer->write(data);
            if (written > 0)
                m_writePos += written;
            // 播放器用独立句柄从头读，必须先把写入刷到系统缓存。
            m_writer->flush();
        }
        pumpAll();
    }

    void finishStream()
    {
        if (!m_active)
            return;
        pumpAll();

        for (Client* client : m_clients) {
            if (!client->socket)
                continue;
            // chunked 终止块，让解复用器知道数据到此为止。
            client->socket->write("0\r\n\r\n");
            client->socket->flush();
            client->socket->disconnectFromHost();
        }
        // 客户端列表留到 disconnected 回调里回收，这里直接清空会泄漏 socket。
        if (m_writer) {
            m_writer->flush();
            m_writer->close();
            m_writer.reset();
        }
        m_active = false;
    }

    void stopStream() { release(); }

private:
    struct Client {
        QTcpSocket* socket = nullptr;
        std::unique_ptr<QFile> reader;
        qint64 sent = 0;
    };

    void onNewConnection()
    {
        while (m_server && m_server->hasPendingConnections()) {
            QTcpSocket* socket = m_server->nextPendingConnection();
            if (!socket)
                break;
            if (!m_active) {
                socket->abort();
                socket->deleteLater();
                continue;
            }

            socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);

            auto* client = new Client;
            client->socket = socket;
            client->reader = std::make_unique<QFile>(m_filePath);
            if (!client->reader->open(QIODevice::ReadOnly))
                client->reader.reset();

            // 声明 chunked：长度未知，解复用器按到达顺序边读边解。
            QByteArray header = QByteArrayLiteral("HTTP/1.1 200 OK\r\n");
            header += "Content-Type: " + m_contentType + "\r\n";
            header += QByteArrayLiteral("Transfer-Encoding: chunked\r\n");
            header += QByteArrayLiteral("Cache-Control: no-store\r\n");
            header += QByteArrayLiteral("Accept-Ranges: none\r\n");
            header += QByteArrayLiteral("Connection: close\r\n\r\n");
            socket->write(header);

            m_clients.append(client);

            connect(socket, &QTcpSocket::bytesWritten, this, &StreamWorker::pumpAll);
            connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
                removeBySocket(socket);
            });
            connect(socket, &QTcpSocket::errorOccurred, this,
                    [this, socket](QAbstractSocket::SocketError) {
                        removeBySocket(socket);
                    });

            pumpClient(*client);
        }
    }

    void pumpClient(Client& client)
    {
        if (!client.socket || !client.reader)
            return;

        while (client.sent < m_writePos &&
               client.socket->bytesToWrite() < kMaxPendingBytes) {
            const qint64 remaining = m_writePos - client.sent;
            const qint64 want = qMin(kChunkSize, remaining);
            if (!client.reader->seek(client.sent))
                break;
            const QByteArray chunk = client.reader->read(want);
            if (chunk.isEmpty())
                break;
            client.socket->write(chunkFrame(chunk));
            client.sent += chunk.size();
        }
    }

    void pumpAll()
    {
        for (Client* client : m_clients)
            pumpClient(*client);
    }

    void removeBySocket(QTcpSocket* socket)
    {
        for (int i = 0; i < m_clients.size(); ++i) {
            if (m_clients[i]->socket == socket) {
                Client* client = m_clients.takeAt(i);
                if (client->socket) {
                    client->socket->disconnect(this);
                    client->socket->abort();
                    client->socket->deleteLater();
                }
                delete client;
                return;
            }
        }
    }

    void release()
    {
        for (Client* client : m_clients) {
            if (client->socket) {
                client->socket->disconnect(this);
                client->socket->abort();
                client->socket->deleteLater();
            }
            delete client;
        }
        m_clients.clear();

        if (m_writer) {
            m_writer->close();
            m_writer.reset();
        }
        m_active = false;
        m_writePos = 0;
        m_filePath.clear();
    }

    QTcpServer* m_server = nullptr;
    std::unique_ptr<QFile> m_writer;
    QList<Client*> m_clients;
    QString m_filePath;
    QByteArray m_contentType = QByteArrayLiteral("video/x-matroska");
    qint64 m_writePos = 0;
    bool m_active = false;
};

StreamServer::StreamServer(QObject* parent)
    : QObject(parent)
{
    m_thread = new QThread(this);
    m_worker = new StreamWorker;
    m_worker->moveToThread(m_thread);
    m_thread->start();
}

StreamServer::~StreamServer()
{
    abort();
    if (m_thread) {
        m_thread->quit();
        m_thread->wait(3000);
    }
    delete m_worker;
    m_worker = nullptr;
}

QString StreamServer::begin(const QString& filePath, const QByteArray& contentType)
{
    abort();
    if (!m_worker)
        return QString();

    QString url;
    // 只在这里同步等待：listen 是一次系统调用，耗时可以忽略。
    const bool ok = QMetaObject::invokeMethod(
        m_worker, "start", Qt::BlockingQueuedConnection, Q_RETURN_ARG(QString, url),
        Q_ARG(QString, filePath), Q_ARG(QByteArray, contentType));
    if (!ok || url.isEmpty())
        return QString();

    m_url = url;
    m_filePath = filePath;
    m_bytes = 0;
    m_active = true;
    return url;
}

void StreamServer::append(const QByteArray& data)
{
    if (!m_active || !m_worker)
        return;
    m_bytes += data.size();
    // 队列投递：主线程不能等写盘和 socket 发送，否则会拖慢解码。
    QMetaObject::invokeMethod(m_worker, "appendData", Qt::QueuedConnection,
                              Q_ARG(QByteArray, data));
}

void StreamServer::end()
{
    if (!m_active || !m_worker)
        return;
    QMetaObject::invokeMethod(m_worker, "finishStream", Qt::BlockingQueuedConnection);
    m_active = false;
}

void StreamServer::abort()
{
    if (!m_active || !m_worker) {
        m_active = false;
        m_url.clear();
        return;
    }
    QMetaObject::invokeMethod(m_worker, "stopStream", Qt::BlockingQueuedConnection);
    m_active = false;
    m_url.clear();
    m_filePath.clear();
}

#include "StreamServer.moc"
