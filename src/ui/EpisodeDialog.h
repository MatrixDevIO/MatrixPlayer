#pragma once

#include "core/UrlResolver.h"

#include <QDialog>
#include <QList>

class QListWidget;
class QLabel;

// 分集列表：剧集 / 多 P 视频粘贴后展示所有分集，用户可挑一集播放，
// 也可以把整季一次性加入播放列表。样式与播放器深色主题保持一致。
class EpisodeDialog : public QDialog {
    Q_OBJECT

public:
    EpisodeDialog(const QString& title, const QList<UrlResolver::Episode>& episodes,
                  QWidget* parent = nullptr);

    UrlResolver::Episode selectedEpisode() const;
    bool addAllRequested() const { return m_addAll; }

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    QListWidget* m_list = nullptr;
    QList<UrlResolver::Episode> m_episodes;
    bool m_addAll = false;
    bool m_dragging = false;
    QPoint m_dragOffset;
};
