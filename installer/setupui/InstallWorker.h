#pragma once

#include <QObject>
#include <QString>

class QProcess;
class QTimer;

// 负责真正执行安装：默认通过 UAC 提权调用安装包自身的静默模式（/S），
// 在不需要权限的目录下则直接以当前用户身份静默安装。
class InstallWorker : public QObject {
    Q_OBJECT

public:
    explicit InstallWorker(const QString& payloadExe, QObject* parent = nullptr);

    void installElevated(const QString& dir, bool associateVideo = true);
    void installLocal(const QString& dir, bool associateVideo = true);
    void cancel();

signals:
    void launched();
    void denied();
    void failed(const QString& message);
    void cancelled();
    void finished(int exitCode);

private:
    void beginPolling(quintptr processHandle);
    void poll();

    QString m_payloadExe;
    QTimer* m_pollTimer = nullptr;
    void* m_process = nullptr;
    QProcess* m_local = nullptr;
    bool m_cancelled = false;
};
