#pragma once

#include "core/UrlResolver.h"

#include <QFrame>
#include <QHash>
#include <QSet>
#include <QStringList>

class QListWidget;
class QLabel;
class QPushButton;
class QStackedWidget;
class IconButton;
class QGraphicsOpacityEffect;
class QPropertyAnimation;
class QTimer;

class PlaylistPanel : public QFrame {
    Q_OBJECT

public:
    explicit PlaylistPanel(QWidget* parent = nullptr);

    // 主题切换后重建面板 / 列表底色。
    void refreshTheme();

    void setFiles(const QStringList& files, int currentIndex, int playingIndex,
                  const QHash<QString, QString>& titles = QHash<QString, QString>());
    void setEpisodeGroup(const QString& pageUrl, const QList<UrlResolver::Episode>& episodes);
    // 种子文件子列表：Episode.url 里放内部 token，Episode.title 放文件名。
    void setFileGroup(const QString& groupKey, const QList<UrlResolver::Episode>& items);
    bool hasEpisodeGroup(const QString& pageUrl) const;
    bool hasFileGroup(const QString& groupKey) const { return m_fileGroups.contains(groupKey); }
    bool hasAnyGroup(const QString& key) const {
        return m_episodeGroups.contains(key) || m_fileGroups.contains(key);
    }
    // 反查某个剧集地址属于哪个分集组，返回该组全部剧集（保持列表顺序）。
    QList<UrlResolver::Episode> episodeGroupContaining(const QString& episodeUrl,
                                                       QString* groupUrl = nullptr) const;
    bool hasEpisodeGroups() const {
        return !m_episodeGroups.isEmpty() || !m_fileGroups.isEmpty();
    }
    void toggleEpisodeGroup(const QString& pageUrl);
    void expandAllEpisodeGroups();
    void collapseAllEpisodeGroups();
    void toggleAllEpisodeGroups();
    bool isAnyEpisodeGroupCollapsed() const;
    void setPlayingIndex(int index);
    // 直接播放的剧集不在播放列表里，用地址单独标记「正在播放」，让对应剧集行高亮。
    void setPlayingEpisode(const QString& url);
    void setCurrentIndex(int index);
    void setPlayMode(int mode);
    void setCollapsed(bool collapsed);
    bool isCollapsed() const { return m_collapsed; }
    void setExpandHandleVisible(bool visible);
signals:
    void fileActivated(int index);
    void addFilesRequested();
    void addFolderRequested();
    void addUrlRequested();
    // 弹窗输入磁力链接直接播放（种子不进播放列表）。
    void addMagnetRequested();
    void sortRequested(bool ascending);
    void playModeChanged(int mode);
    void clearRequested();
    void closeRequested();
    void collapseToggled(bool collapsed);
    void removeRequested(int index);
    void contextMenuRequested(int index, const QPoint& globalPos);
    void episodeActivated(const QString& url, const QString& title);
    // 双击一个还没有剧集组的条目：请求拉取整部剧的全集。
    void episodesRequested(const QString& pageUrl);
    void batchDownloadRequested(const QList<UrlResolver::Episode>& episodes);

protected:
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void applyTheme();
    void rebuildCount();
    void syncExpandAllButton();
    void rebuildItems();
    void updatePlayingRows();
    // 正在播放的条目右侧有跳动的音量条动画：按需开关定时器，只重绘那一行。
    void syncPlayAnimation();
    void repaintPlayingRows();
    bool isGroupedEpisode(const QString& path) const;
    int visibleFileCount() const;
    QList<UrlResolver::Episode> selectedEpisodes(const QString& groupUrl) const;

    QListWidget* m_list = nullptr;
    QStackedWidget* m_stack = nullptr;
    QLabel* m_countLabel = nullptr;
    QPushButton* m_expandAllButton = nullptr;
    IconButton* m_modeButton = nullptr;
    QWidget* m_headerWidget = nullptr;
    int m_playingIndex = -1;
    // 正在直接播放的剧集地址（不在播放列表里时用来高亮对应剧集行）。
    QString m_playingEpisodeUrl;
    int m_playMode = 1;
    bool m_collapsed = false;
    QStringList m_files;
    int m_currentIndex = -1;
    // 单击播放、双击展开：用一个短延时区分两者。
    QTimer* m_clickTimer = nullptr;
    int m_pendingClickIndex = -1;
    // 播放指示动画的相位，delegate 每帧通过指针读取。
    int m_playAnimPhase = 0;
    QTimer* m_playAnimTimer = nullptr;
    QHash<QString, QString> m_titles;
    QHash<QString, QList<UrlResolver::Episode>> m_episodeGroups;
    QHash<QString, QList<UrlResolver::Episode>> m_fileGroups;
    QSet<QString> m_expandedGroups;
    QSet<QString> m_selectedEpisodes;
};
