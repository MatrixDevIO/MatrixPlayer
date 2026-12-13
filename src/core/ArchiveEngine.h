#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QString>

class QFile;
class QProcess;
class QTimer;

// 压缩包直接播放：zip / rar / 7z 交给随包的 7-Zip 命令行处理。
//  - 先列出包内的音视频文件，播放列表按「压缩包名 → 文件列表」分组展示；
//  - 选中某个文件后解压到缓存目录，再作为普通本地文件交给播放器；
//  - 同一文件再次播放时直接命中缓存，不再解压。
// 解压组件与 7z.exe 使用相同的命令行约定，找不到组件时只提示，不影响其他播放功能。
class ArchiveEngine : public QObject {
    Q_OBJECT

public:
    struct File {
        QString path;    // 压缩包内的路径
        qint64 length = 0;
    };

    explicit ArchiveEngine(QObject* parent = nullptr);
    ~ArchiveEngine() override;

    // 判断输入是不是支持的压缩包：zip / rar / 7z。
    static bool looksLikeArchive(const QString& path);
    // 压缩包文件名（不含扩展名），用于播放列表标题。
    static QString displayName(const QString& path);

    // 读取压缩包目录；完成后发 metadataReady。
    void open(const QString& archivePath);
    // 解压并准备播放第 index 个条目；完成后发 ready。
    void play(int index);
    // 取消正在进行的列表 / 解压任务（已解压的缓存文件保留）。
    void stop();

    bool isActive() const { return m_active; }
    const QList<File>& files() const { return m_files; }
    int selectedFileIndex() const { return m_selectedFileIndex; }
    QString archivePath() const { return m_archivePath; }

signals:
    void metadataReady(const QString& title, const QList<ArchiveEngine::File>& files);
    void statusMessage(const QString& message);
    void failed(const QString& message);
    // 解压进度百分比（-1 表示未知）。
    void progress(int percent);
    void ready(const QString& localPath, const QString& title);

private:
    void startList();
    void handleListFinished();
    void startExtract(int index);
    void handleExtractData();
    void handleExtractFinished();
    void fail(const QString& message);
    void cancelProcess();
    void resetState();
    QString cachePathFor(const File& file) const;

    QString m_archivePath;
    QString m_title;
    QList<File> m_files;
    int m_selectedFileIndex = -1;
    QProcess* m_process = nullptr;
    QTimer* m_timeout = nullptr;
    QFile* m_output = nullptr;
    QString m_outputPath;
    qint64 m_written = 0;
    qint64 m_expected = 0;
    int m_lastPercent = -1;
    QByteArray m_errorOutput;
    bool m_listing = false;
    bool m_active = false;
};
