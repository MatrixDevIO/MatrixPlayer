#pragma once

#include <QImage>
#include <QObject>
#include <QString>

class QWidget;

// 系统级播放控制：Windows 任务栏缩略图按钮（播放 / 暂停、上一首、下一首）与
// 系统媒体传输控制（SMTC）。SMTC 可用时系统媒体键由 SMTC 分发，不再注册全局热键。
class MediaSession : public QObject {
    Q_OBJECT

public:
    explicit MediaSession(QObject* parent = nullptr);
    ~MediaSession() override;

    void attach(QWidget* window);

    // 只有音乐播放模式开启时才把按钮与媒体会话暴露给系统。
    void setActive(bool active);
    void setPlaying(bool playing);
    void setTrack(const QString& title, const QString& artist, const QString& album);
    void setTimeline(qint64 positionMs, qint64 durationMs);

    // true：媒体键已由 SMTC 接管，调用方不需要再注册 VK_MEDIA_* 全局热键。
    bool ownsMediaKeys() const;

signals:
    void playPauseRequested();
    void nextRequested();
    void previousRequested();

private:
    struct Private;
    Private* d = nullptr;
};
