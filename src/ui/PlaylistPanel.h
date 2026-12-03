#pragma once

#include <QFrame>
#include <QHash>
#include <QStringList>

class QListWidget;
class QLabel;
class QStackedWidget;
class IconButton;
class QGraphicsOpacityEffect;
class QPropertyAnimation;

class PlaylistPanel : public QFrame {
    Q_OBJECT

public:
    explicit PlaylistPanel(QWidget* parent = nullptr);

    void setFiles(const QStringList& files, int currentIndex, int playingIndex,
                  const QHash<QString, QString>& titles = QHash<QString, QString>());
    void setPlayingIndex(int index);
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
    void sortRequested(bool ascending);
    void playModeChanged(int mode);
    void clearRequested();
    void closeRequested();
    void collapseToggled(bool collapsed);
    void removeRequested(int index);
    void contextMenuRequested(int index, const QPoint& globalPos);

protected:
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void rebuildCount();

    QListWidget* m_list = nullptr;
    QStackedWidget* m_stack = nullptr;
    QLabel* m_countLabel = nullptr;
    IconButton* m_modeButton = nullptr;
    QWidget* m_headerWidget = nullptr;
    int m_playingIndex = -1;
    int m_playMode = 1;
    bool m_collapsed = false;
};
