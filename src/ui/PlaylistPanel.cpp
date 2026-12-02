#include "ui/PlaylistPanel.h"

#include "core/PlaylistManager.h"
#include "ui/IconButton.h"
#include "ui/Theme.h"

#include <QDir>
#include <QFileInfo>
#include <QFontMetrics>
#include <QAction>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QUrl>
#include <QPushButton>
#include <QResizeEvent>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr int PathRole = Qt::UserRole + 1;
constexpr int PlayingRole = Qt::UserRole + 2;

void styleMenu(QMenu& menu)
{
    menu.setWindowFlags(menu.windowFlags() | Qt::FramelessWindowHint
                        | Qt::NoDropShadowWindowHint);
    menu.setAttribute(Qt::WA_TranslucentBackground, true);
    menu.setStyleSheet(QStringLiteral(
        "QMenu{background:#161A24;border:1px solid rgba(255,255,255,26);"
        "border-radius:10px;padding:6px;color:#DDE1EC;font-size:12px;}"
        "QMenu::item{padding:7px 26px 7px 14px;border-radius:6px;}"
        "QMenu::item:selected{background:rgba(124,92,255,120);color:#FFFFFF;}"
        "QMenu::separator{height:1px;background:rgba(255,255,255,16);margin:5px 8px;}"));
}

class PlaylistDelegate : public QStyledItemDelegate {
public:
    explicit PlaylistDelegate(QObject* parent)
        : QStyledItemDelegate(parent) {}

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        Q_UNUSED(index);
        return QSize(option.rect.width(), 58);
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const bool selected = option.state & QStyle::State_Selected;
        const bool hovered = option.state & QStyle::State_MouseOver;
        const bool playing = index.data(PlayingRole).toBool();

        QRectF box = option.rect.adjusted(6, 3, -6, -3);

        if (playing || selected || hovered) {
            QColor background = QColor(255, 255, 255, 10);
            if (playing)
                background = QColor(124, 92, 255, 38);
            else if (selected)
                background = QColor(255, 255, 255, 22);
            painter->setPen(Qt::NoPen);
            painter->setBrush(background);
            painter->drawRoundedRect(box, 10, 10);
        }

        if (playing) {
            painter->setBrush(Theme::accent());
            painter->drawRoundedRect(QRectF(box.left() + 1.5, box.top() + 14, 3,
                                            box.height() - 28),
                                     1.5, 1.5);
        }

        const QString path = index.data(PathRole).toString();
        QString title;
        QString folder;
        if (PlaylistManager::isNetworkUrl(path)) {
            const QUrl url(path);
            title = QFileInfo(url.path()).fileName();
            if (title.isEmpty())
                title = url.host();
            folder = url.host();
        } else {
            const QFileInfo info(path);
            title = info.fileName();
            folder = info.dir().dirName();
        }

        QFont indexFont = option.font;
        indexFont.setPixelSize(11);
        indexFont.setBold(false);
        painter->setFont(indexFont);
        painter->setPen(QColor(255, 255, 255, 90));
        painter->drawText(QRectF(box.left() + 14, box.top(), 24, box.height()),
                          Qt::AlignVCenter | Qt::AlignLeft,
                          QStringLiteral("%1").arg(index.row() + 1, 2, 10, QLatin1Char('0')));

        QFont titleFont = option.font;
        titleFont.setPixelSize(13);
        titleFont.setBold(playing);
        painter->setFont(titleFont);
        painter->setPen(playing ? QColor(255, 255, 255) : QColor(0xDA, 0xDE, 0xE9));

        const int textLeft = static_cast<int>(box.left()) + 42;
        const int textRight = static_cast<int>(box.right()) - (playing ? 26 : 10);
        const int textWidth = std::max(20, textRight - textLeft);
        const QFontMetrics titleMetrics(titleFont);
        painter->drawText(QRect(textLeft, static_cast<int>(box.top()) + 10, textWidth, 18),
                          Qt::AlignVCenter | Qt::AlignLeft,
                          titleMetrics.elidedText(title, Qt::ElideMiddle, textWidth));

        QFont subFont = option.font;
        subFont.setPixelSize(11);
        painter->setFont(subFont);
        painter->setPen(QColor(255, 255, 255, 95));
        const QFontMetrics subMetrics(subFont);
        painter->drawText(QRect(textLeft, static_cast<int>(box.top()) + 30, textWidth, 16),
                          Qt::AlignVCenter | Qt::AlignLeft,
                          subMetrics.elidedText(folder, Qt::ElideMiddle, textWidth));

        if (playing) {
            const double baseX = box.right() - 17;
            const double centerY = box.center().y();
            painter->setPen(Qt::NoPen);
            painter->setBrush(Theme::accentSecondary());
            painter->drawRoundedRect(QRectF(baseX - 6, centerY - 4, 2, 8), 1, 1);
            painter->drawRoundedRect(QRectF(baseX - 2, centerY - 7, 2, 14), 1, 1);
            painter->drawRoundedRect(QRectF(baseX + 2, centerY - 2, 2, 4), 1, 1);
        }

        painter->restore();
    }
};

} // namespace

PlaylistPanel::PlaylistPanel(QWidget* parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("playlistPanel"));
    setStyleSheet(QStringLiteral(
        "QFrame#playlistPanel { background: rgba(16,18,25,246);"
        " border-left: 1px solid rgba(255,255,255,18);"
        " border-top-left-radius: 16px; border-bottom-left-radius: 16px; }"
        "QListWidget { background: transparent; border: none; outline: none; }"
        "QListWidget::item { border: none; }"));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 16, 14, 14);
    root->setSpacing(10);

    m_headerWidget = new QWidget(this);
    auto* header = new QHBoxLayout(m_headerWidget);
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(5);

    auto* collapseButton = new IconButton(IconButton::Icon::ChevronLeft, this);
    collapseButton->setIconSize(14);
    collapseButton->setToolTip(QStringLiteral("折叠播放列表"));

    auto* closeButton = new IconButton(IconButton::Icon::Close, this);
    closeButton->setIconSize(14);
    closeButton->setToolTip(QStringLiteral("收起播放列表"));

    auto* title = new QLabel(QStringLiteral("视频列表"), this);
    title->setStyleSheet(QStringLiteral("color: #F1F3F9; font-size: 15px; font-weight: 700;"));
    m_countLabel = new QLabel(QStringLiteral("0"), this);
    m_countLabel->setStyleSheet(QStringLiteral(
        "color: rgba(255,255,255,110); font-size: 11px; background: rgba(255,255,255,12);"
        "border-radius: 8px; padding: 2px 7px;"));

    auto* addButton = new IconButton(IconButton::Icon::FilePlus, this);
    addButton->setIconSize(17);
    addButton->setToolTip(QStringLiteral("添加文件 / 目录"));
    auto* sortButton = new IconButton(IconButton::Icon::Sort, this);
    sortButton->setIconSize(17);
    sortButton->setToolTip(QStringLiteral("排序列表"));
    m_modeButton = new IconButton(IconButton::Icon::LoopAll, this);
    m_modeButton->setIconSize(17);
    m_modeButton->setCheckable(true);
    auto* clearButton = new IconButton(IconButton::Icon::Trash, this);
    clearButton->setIconSize(15);
    clearButton->setToolTip(QStringLiteral("清空列表"));

    header->addWidget(collapseButton);
    header->addWidget(closeButton);
    header->addWidget(title);
    header->addWidget(m_countLabel);
    header->addStretch(1);
    header->addWidget(addButton);
    header->addWidget(sortButton);
    header->addWidget(m_modeButton);
    header->addWidget(clearButton);
    root->addWidget(m_headerWidget);

    m_stack = new QStackedWidget(this);
    m_stack->setStyleSheet(QStringLiteral("background: transparent;"));

    m_list = new QListWidget(m_stack);
    m_list->setItemDelegate(new PlaylistDelegate(m_list));
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setMouseTracking(true);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    m_stack->addWidget(m_list);

    auto* empty = new QWidget(m_stack);
    auto* emptyLayout = new QVBoxLayout(empty);
    emptyLayout->setContentsMargins(20, 20, 20, 20);
    emptyLayout->addStretch(1);
    auto* emptyTitle = new QLabel(QStringLiteral("播放列表为空"), empty);
    emptyTitle->setAlignment(Qt::AlignCenter);
    emptyTitle->setStyleSheet(QStringLiteral("color: rgba(230,235,245,150); font-size: 14px;"));
    auto* emptyHint = new QLabel(QStringLiteral("拖入视频文件，或添加一个文件夹"), empty);
    emptyHint->setAlignment(Qt::AlignCenter);
    emptyHint->setWordWrap(true);
    emptyHint->setStyleSheet(QStringLiteral("color: rgba(255,255,255,80); font-size: 12px;"));
    auto* emptyButton = new QPushButton(QStringLiteral("添加文件夹"), empty);
    emptyButton->setObjectName(QStringLiteral("accentButton"));
    emptyButton->setCursor(Qt::PointingHandCursor);
    emptyButton->setFixedHeight(34);
    emptyLayout->addWidget(emptyTitle);
    emptyLayout->addSpacing(4);
    emptyLayout->addWidget(emptyHint);
    emptyLayout->addSpacing(14);
    emptyLayout->addWidget(emptyButton, 0, Qt::AlignHCenter);
    emptyLayout->addStretch(2);
    m_stack->addWidget(empty);

    root->addWidget(m_stack, 1);

    connect(m_list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        emit fileActivated(m_list->row(item));
    });
    connect(m_list, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QListWidgetItem* item = m_list->itemAt(pos);
        emit contextMenuRequested(item ? m_list->row(item) : -1,
                                  m_list->viewport()->mapToGlobal(pos));
    });
    connect(addButton, &QAbstractButton::clicked, this, [this, addButton] {
        QMenu menu(this);
        styleMenu(menu);
        QAction* addFiles = menu.addAction(QStringLiteral("添加文件…"));
        QAction* addFolder = menu.addAction(QStringLiteral("添加目录…"));
        QAction* chosen = menu.exec(addButton->mapToGlobal(QPoint(0, addButton->height() + 4)));
        if (chosen == addFiles)
            emit addFilesRequested();
        else if (chosen == addFolder)
            emit addFolderRequested();
    });
    connect(sortButton, &QAbstractButton::clicked, this, [this, sortButton] {
        QMenu menu(this);
        styleMenu(menu);
        QAction* ascending = menu.addAction(QStringLiteral("按名称升序"));
        QAction* descending = menu.addAction(QStringLiteral("按名称降序"));
        QAction* chosen =
            menu.exec(sortButton->mapToGlobal(QPoint(0, sortButton->height() + 4)));
        if (chosen == ascending)
            emit sortRequested(true);
        else if (chosen == descending)
            emit sortRequested(false);
    });
    connect(m_modeButton, &QAbstractButton::clicked, this, [this] {
        struct ModeItem {
            int mode;
            const char* label;
        };
        static const ModeItem items[] = {
            {0, "顺序播放"}, {1, "列表播放"}, {2, "单个循环"}, {3, "单个播放"}, {4, "随机播放"},
        };

        QMenu menu(this);
        styleMenu(menu);
        for (const ModeItem& item : items) {
            QAction* action = menu.addAction(QString::fromUtf8(item.label));
            action->setCheckable(true);
            action->setChecked(item.mode == m_playMode);
            action->setData(item.mode);
        }
        QAction* result =
            menu.exec(m_modeButton->mapToGlobal(QPoint(0, m_modeButton->height() + 4)));
        if (result) {
            const int mode = result->data().toInt();
            setPlayMode(mode);
            emit playModeChanged(mode);
        }
    });
    connect(clearButton, &QAbstractButton::clicked, this, &PlaylistPanel::clearRequested);
    connect(closeButton, &QAbstractButton::clicked, this, &PlaylistPanel::closeRequested);
    connect(collapseButton, &QAbstractButton::clicked, this, [this] {
        emit collapseToggled(true);
    });
    connect(emptyButton, &QPushButton::clicked, this, &PlaylistPanel::addFolderRequested);

    m_expandButton = new IconButton(IconButton::Icon::ChevronRight, this);
    m_expandButton->setIconSize(14);
    m_expandButton->setToolTip(QStringLiteral("展开播放列表"));
    m_expandButton->hide();
    connect(m_expandButton, &QAbstractButton::clicked, this, [this] {
        emit collapseToggled(false);
    });

    m_stack->setCurrentIndex(1);
}

void PlaylistPanel::setFiles(const QStringList& files, int currentIndex, int playingIndex)
{
    m_playingIndex = playingIndex;
    m_list->blockSignals(true);
    m_list->clear();
    for (const QString& file : files) {
        auto* item = new QListWidgetItem(m_list);
        item->setData(PathRole, file);
        item->setData(PlayingRole, false);
        item->setToolTip(file);
    }
    if (playingIndex >= 0 && playingIndex < m_list->count())
        m_list->item(playingIndex)->setData(PlayingRole, true);
    m_list->blockSignals(false);

    if (currentIndex >= 0 && currentIndex < m_list->count())
        m_list->setCurrentRow(currentIndex);
    else
        m_list->setCurrentRow(-1);

    rebuildCount();
    m_stack->setCurrentIndex(files.isEmpty() ? 1 : 0);
    m_list->viewport()->update();
}

void PlaylistPanel::setPlayingIndex(int index)
{
    if (m_playingIndex == index)
        return;
    if (m_playingIndex >= 0 && m_playingIndex < m_list->count())
        m_list->item(m_playingIndex)->setData(PlayingRole, false);
    m_playingIndex = index;
    if (m_playingIndex >= 0 && m_playingIndex < m_list->count())
        m_list->item(m_playingIndex)->setData(PlayingRole, true);
    m_list->viewport()->update();
}

void PlaylistPanel::setCurrentIndex(int index)
{
    if (index >= 0 && index < m_list->count())
        m_list->setCurrentRow(index);
    else
        m_list->setCurrentRow(-1);
}

void PlaylistPanel::setPlayMode(int mode)
{
    m_playMode = mode;

    QString text;
    switch (mode) {
    case 0:
        text = QStringLiteral("顺序播放");
        break;
    case 2:
        text = QStringLiteral("单个循环");
        break;
    case 3:
        text = QStringLiteral("单个播放");
        break;
    case 4:
        text = QStringLiteral("随机播放");
        break;
    default:
        text = QStringLiteral("列表播放");
        break;
    }

    if (m_modeButton) {
        m_modeButton->setIconType(mode == 2 || mode == 3 ? IconButton::Icon::LoopOne
                                                         : IconButton::Icon::LoopAll);
        m_modeButton->setToolTip(QStringLiteral("播放类型：%1").arg(text));
        m_modeButton->setChecked(mode != 0);
    }
}

void PlaylistPanel::setCollapsed(bool collapsed)
{
    if (m_collapsed == collapsed)
        return;

    m_collapsed = collapsed;
    m_headerWidget->setVisible(!collapsed);
    m_stack->setVisible(!collapsed);
    m_expandButton->setFixedSize(24, 64);
    m_expandButton->setVisible(collapsed);

    if (auto* layout = qobject_cast<QVBoxLayout*>(this->layout())) {
        layout->setContentsMargins(collapsed ? 0 : 14, collapsed ? 0 : 16,
                                   collapsed ? 0 : 14, collapsed ? 0 : 14);
        layout->setSpacing(collapsed ? 0 : 10);
    }

    if (collapsed) {
        m_expandButton->raise();
        m_expandButton->show();
    }
    update();
}

void PlaylistPanel::resizeEvent(QResizeEvent* event)
{
    QFrame::resizeEvent(event);
    if (m_expandButton)
        m_expandButton->setGeometry((width() - 24) / 2, (height() - 64) / 2, 24, 64);
}

void PlaylistPanel::rebuildCount()
{
    m_countLabel->setText(QString::number(m_list->count()));
}
