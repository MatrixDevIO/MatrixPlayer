#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

class QThread;
class StreamWorker;

// 本地流服务：把「正在下载」的音视频数据通过本地 HTTP 交给 FFmpeg，
// 从而在下载完成前就开始播放（边下边播）。
//
// 为什么单独开线程：avformat_open_input() 是阻塞调用，会把播放器主线程
// 的事件循环卡住；如果 HTTP 服务也跑在主线程，连接就没人受理，必然超时。
// 因此监听、写文件、推送数据全部放在独立线程里，主线程只投递数据。
//
// 数据同时写入磁盘：下载完成后该文件就是可复用的缓存，下次直接本地秒开。
class StreamServer : public QObject {
    Q_OBJECT

public:
    explicit StreamServer(QObject* parent = nullptr);
    ~StreamServer() override;

    // 开始一次新的流：创建（或截断）目标文件，返回可直接交给 FFmpeg 的地址。
    // 启动失败（端口占用等）时返回空字符串。
    QString begin(const QString& filePath,
                  const QByteArray& contentType = QByteArrayLiteral("video/x-matroska"));
    // 追加已下载的数据：写入文件并推送给所有已连接的播放器。
    void append(const QByteArray& data);
    // 下载结束：通知播放器数据已完结（发送 chunked 终止块）。
    void end();
    // 出错或切换视频：直接断开所有连接并清理现场。
    void abort();

    bool isActive() const { return m_active; }
    QString url() const { return m_url; }
    QString filePath() const { return m_filePath; }
    qint64 receivedBytes() const { return m_bytes; }

private:
    QThread* m_thread = nullptr;
    StreamWorker* m_worker = nullptr;
    QString m_url;
    QString m_filePath;
    qint64 m_bytes = 0;
    bool m_active = false;
};
