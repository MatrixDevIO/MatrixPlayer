#pragma once

#include <QObject>
#include <QStringList>

class PlaylistManager : public QObject {
    Q_OBJECT

public:
    enum class LoopMode {
        Sequential = 0, // 顺序播放：播完整个列表后停止
        ListLoop,       // 列表播放：播完整个列表后从头继续
        SingleLoop,     // 单个循环：当前视频循环播放
        SinglePlay,     // 单个播放：播放完当前视频后停止
        Random,         // 随机播放
    };
    Q_ENUM(LoopMode)

    explicit PlaylistManager(QObject* parent = nullptr);

    void setFiles(const QStringList& files);
    int addFile(const QString& file);
    int addFiles(const QStringList& files);
    // 扫描目录并将视频追加到现有列表（保留已有条目），返回新增数量。
    int scanDirectory(const QString& directory, bool recursive = true);
    void clear();

    int count() const { return m_files.size(); }
    QString fileAt(int index) const;
    QStringList files() const { return m_files; }

    int currentIndex() const { return m_current; }
    void setCurrentIndex(int index);
    void setCurrentPath(const QString& path);
    QString currentFile() const;

    int nextIndex(bool autoAdvance = false) const;
    int previousIndex() const;

    void setLoopMode(LoopMode mode);
    LoopMode loopMode() const { return m_loop; }

    void removeAt(int index);

    // 按文件名自然排序（数字按数值比较），保持当前播放项不变。
    void sortFiles(bool ascending);

    static bool isVideoFile(const QString& path);
    static bool isAudioFile(const QString& path);
    // 视频 + 音频：播放列表 / 打开对话框 / 文件夹扫描按媒体文件统一判断。
    static bool isMediaFile(const QString& path);
    // 图片：交给图片浏览模式（不加入播放列表）。
    static bool isImageFile(const QString& path);
    // 支持的压缩包：zip / rar / 7z，打开后展示包内音视频列表。
    static bool isArchiveFile(const QString& path);
    static bool isNetworkUrl(const QString& path);
    static QStringList videoFilters();
    static QStringList audioFilters();
    static QStringList mediaFilters();
    static QStringList imageFilters();
    static QStringList archiveFilters();

signals:
    void playlistChanged();
    void currentChanged(int index);

private:
    QStringList m_files;
    int m_current = -1;
    LoopMode m_loop = LoopMode::ListLoop;
};
