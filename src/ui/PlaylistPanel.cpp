#include "ui/PlaylistPanel.h"

#include "core/PlaylistManager.h"
#include "core/TorrentEngine.h"
#include "ui/IconButton.h"
#include "ui/Theme.h"

#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QFontMetrics>
#include <QAction>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QPropertyAnimation>
#include <QUrl>
#include <QPushButton>
#include <QResizeEvent>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

constexpr int PathRole = Qt::UserRole + 1;
constexpr int PlayingRole = Qt::UserRole + 2;
constexpr int TitleRole = Qt::UserRole + 3;
constexpr int PlaylistIndexRole = Qt::UserRole + 4;
constexpr int EpisodeNumberRole = Qt::UserRole + 5;
constexpr int GroupUrlRole = Qt::UserRole + 6;
constexpr int RowTypeRole = Qt::UserRole + 7;

enum class PlaylistRowType { Video, Episode, FileChild, DownloadSelected, DownloadAll };

bool isChildRow(PlaylistRowType type)
{
    return type == PlaylistRowType::Episode || type == PlaylistRowType::FileChild;
}

QRectF episodeCheckRect(const QRectF& row)
{
    // 勾选框独占行内最右侧：播放指示不再画在这儿，避免两个小图标挤在一起。
    return QRectF(row.right() - 24.0, row.center().y() - 8.0, 16.0, 16.0);
}

// 行内删除按钮的命中区域（与绘制保持一致）。
QRectF deleteButtonRect(const QRectF& box)
{
    constexpr double size = 20.0;
    return QRectF(box.right() - size - 7.0, box.center().y() - size / 2.0, size, size);
}

// 剧集分组行右侧「集数 + 箭头」的命中区域：点这里展开/收起，不会触发播放。
// 悬停时删除按钮会把集数与箭头整体往左挤，命中区域同步变宽，避免点到标题。
QRectF episodeToggleRect(const QRectF& box, bool hovered)
{
    const double width = hovered ? 96.0 : 64.0;
    return QRectF(box.right() - width, box.top(), width - 4.0, box.height());
}

// 行内绘制区域：绘制与命中判定共用，剧集行额外左右内缩形成缩进层级。
QRectF rowBoxFor(const QRectF& rowRect, PlaylistRowType type)
{
    QRectF box = rowRect.adjusted(6, 3, -6, -3);
    if (isChildRow(type))
        box.adjust(14, 0, -4, 0);
    return box;
}

// 剧集地址比对时忽略查询参数（同一集可能带 tvid / 追踪参数）。
QString pageKeyOf(QString url)
{
    const int query = url.indexOf(QLatin1Char('?'));
    if (query > 0)
        url.truncate(query);
    while (url.endsWith(QLatin1Char('/')))
        url.chop(1);
    return url;
}

void styleMenu(QMenu& menu){
    menu.setWindowFlags(menu.windowFlags() | Qt::FramelessWindowHint
                        | Qt::NoDropShadowWindowHint);
    menu.setAttribute(Qt::WA_TranslucentBackground, true);
    menu.setStyleSheet(QStringLiteral(
        "QMenu{background:%1;border:1px solid rgba(255,255,255,26);"
        "border-radius:10px;padding:6px;color:#DDE1EC;font-size:12px;}"
        "QMenu::item{padding:7px 26px 7px 14px;border-radius:6px;}"
        "QMenu::item:selected{background:%2;color:#FFFFFF;}"
        "QMenu::separator{height:1px;background:rgba(255,255,255,16);margin:5px 8px;}")
        .arg(Theme::elevated().name(), Theme::colorRgba(Theme::accent(), 120)));
}

class PlaylistDelegate : public QStyledItemDelegate {
public:
    // phase 由 PlaylistPanel 的动画定时器推进，delegate 只读相位绘制。
    explicit PlaylistDelegate(const int* phase, QObject* parent)
        : QStyledItemDelegate(parent)
        , m_phase(phase) {}

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const auto type = static_cast<PlaylistRowType>(index.data(RowTypeRole).toInt());
        // 子列表行：52 让标题+副标题两行作为一个整体在行内垂直居中。
        if (isChildRow(type))
            return QSize(option.rect.width(), 52);
        if (type == PlaylistRowType::DownloadSelected || type == PlaylistRowType::DownloadAll)
            return QSize(option.rect.width(), 42);
        return QSize(option.rect.width(), 58);
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const bool selected = option.state & QStyle::State_Selected;
        const bool hovered = option.state & QStyle::State_MouseOver;
        const auto type = static_cast<PlaylistRowType>(index.data(RowTypeRole).toInt());
        if (type == PlaylistRowType::DownloadSelected || type == PlaylistRowType::DownloadAll) {
            painter->setRenderHint(QPainter::Antialiasing, true);
            const QRectF button = QRectF(option.rect).adjusted(12, 4, -12, -4);
            const bool enabled = type == PlaylistRowType::DownloadAll ||
                                 index.data(Qt::UserRole + 9).toInt() > 0;
            painter->setPen(Qt::NoPen);
            painter->setBrush(enabled ? Theme::withAlpha(Theme::accent(), hovered ? 230 : 180)
                                      : QColor(255, 255, 255, 18));
            painter->drawRoundedRect(button, 8, 8);
            painter->setPen(enabled ? Qt::white : QColor(255, 255, 255, 90));
            painter->setFont(option.font);
            painter->drawText(button, Qt::AlignCenter, index.data(Qt::DisplayRole).toString());
            painter->restore();
            return;
        }

        const bool playing = index.data(PlayingRole).toBool();

        // 每行先铺不透明底色，避免透明 viewport 叠加旧内容导致文字重影/残影。
        painter->fillRect(option.rect, Theme::field());

        QRectF box = rowBoxFor(option.rect, type);

        if (playing || selected || hovered) {
            QColor background = QColor(255, 255, 255, 10);
            if (playing)
                background = Theme::withAlpha(Theme::accent(), 38);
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

        // 子项行播放时再描一圈主题色边框：列表里高亮的是具体文件，比底色更容易认。
        if (playing && isChildRow(type)) {
            painter->setPen(QPen(Theme::withAlpha(Theme::accent(), 160), 1.0));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
        }

        const QString path = index.data(PathRole).toString();
        QString title = index.data(TitleRole).toString().trimmed();
        const bool episode = isChildRow(type);
        const bool checkable = type == PlaylistRowType::Episode;
        const bool hasEpisodeGroup = index.data(Qt::UserRole + 10).toBool();
        QString folder;
        if (type == PlaylistRowType::FileChild) {
            folder = index.data(Qt::UserRole + 14).toString();
        } else if (episode) {
            folder = QUrl(index.data(GroupUrlRole).toString()).host();
        } else if (TorrentEngine::looksLikeTorrent(path)) {
            if (title.isEmpty())
                title = TorrentEngine::displayName(path);
            folder = path.startsWith(QStringLiteral("magnet:"), Qt::CaseInsensitive)
                         ? QStringLiteral("磁力链接")
                         : QFileInfo(path).absolutePath();
        } else if (PlaylistManager::isNetworkUrl(path)) {
            const QUrl url(path);
            if (title.isEmpty()) {
                title = QFileInfo(url.path()).fileName();
                if (title.isEmpty())
                    title = url.host();
            }
            folder = url.host();
        } else {
            const QFileInfo info(path);
            if (title.isEmpty())
                title = info.fileName();
            folder = info.dir().dirName();
        }

        QFont indexFont = option.font;
        indexFont.setPixelSize(11);
        indexFont.setBold(false);
        painter->setFont(indexFont);
        painter->setPen(QColor(255, 255, 255, 90));
        const int displayNumber = episode ? index.data(EpisodeNumberRole).toInt()
                                          : index.data(PlaylistIndexRole).toInt() + 1;
        painter->drawText(QRectF(box.left() + 14, box.top(), 24, box.height()),
                          Qt::AlignVCenter | Qt::AlignLeft,
                          QStringLiteral("%1").arg(displayNumber, 2, 10, QLatin1Char('0')));

        QFont titleFont = option.font;
        titleFont.setPixelSize(13);
        titleFont.setBold(playing);
        painter->setFont(titleFont);
        painter->setPen(playing ? QColor(255, 255, 255) : QColor(0xDA, 0xDE, 0xE9));

        const int textLeft = static_cast<int>(box.left()) + 42;

        // 分组行右侧集群：集数文字 + 展开箭头；悬停时最右侧让位给删除按钮。
        // 先量出集数宽度再排版，保证「36 集」和箭头不会叠在一起。
        QFont subFont = option.font;
        subFont.setPixelSize(11);
        const QFontMetrics subMetrics(subFont);
        const QString episodeCountText =
            (hasEpisodeGroup && !episode)
                ? (index.data(Qt::UserRole + 13).toBool()
                       ? QStringLiteral("%1 个文件").arg(index.data(Qt::UserRole + 11).toInt())
                       : QStringLiteral("%1 集").arg(index.data(Qt::UserRole + 11).toInt()))
                : QString();
        const int episodeCountWidth =
            episodeCountText.isEmpty() ? 0 : subMetrics.horizontalAdvance(episodeCountText);
        const qreal toggleCenterX = box.right() - (hovered ? 46.0 : 18.0);
        const qreal episodeCountRight = toggleCenterX - 10.0;

        int rightReserve = 0;
        if (checkable) {
            // 右侧给勾选框留位：勾选框左边 8px 之外才是标题。
            rightReserve = 32;
        } else if (hasEpisodeGroup) {
            // 预留：集数文字 + 间隙；悬停时删除按钮占的位置已经体现在 toggleCenterX 里。
            // 额外多留 6px，保证标题不会被右侧展开/收起的点击热区盖到。
            rightReserve =
                static_cast<int>(box.right() - (episodeCountRight - episodeCountWidth)) + 14;
        } else {
            rightReserve = hovered ? 32 : (playing ? 26 : 10);
        }

        const int textRight = static_cast<int>(box.right()) - rightReserve;
        const int textWidth = std::max(20, textRight - textLeft);
        const QFontMetrics titleMetrics(titleFont);
        // 子列表（剧集 / 种子文件）的标题+副标题作为一个整体在行内垂直居中。
        constexpr int kChildTitleHeight = 18;
        constexpr int kChildSubtitleHeight = 16;
        constexpr int kChildLineGap = 2;
        int titleTop = static_cast<int>(box.top()) + 10;
        int subtitleTop = static_cast<int>(box.top()) + 30;
        if (isChildRow(type)) {
            const int blockHeight = kChildTitleHeight + kChildLineGap + kChildSubtitleHeight;
            titleTop = static_cast<int>(box.top())
                     + (static_cast<int>(box.height()) - blockHeight) / 2;
            subtitleTop = titleTop + kChildTitleHeight + kChildLineGap;
        }
        painter->drawText(QRect(textLeft, titleTop, textWidth, kChildTitleHeight),
                          Qt::AlignVCenter | Qt::AlignLeft,
                          titleMetrics.elidedText(title, Qt::ElideMiddle, textWidth));

        painter->setFont(subFont);
        painter->setPen(QColor(255, 255, 255, 95));
        painter->drawText(QRect(textLeft, subtitleTop, textWidth, kChildSubtitleHeight),
                          Qt::AlignVCenter | Qt::AlignLeft,
                          subMetrics.elidedText(folder, Qt::ElideMiddle, textWidth));

        if (checkable) {
            const QRectF check = episodeCheckRect(box);
            painter->setPen(QPen(QColor(255, 255, 255, 115), 1.2));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(check, 4, 4);
            if (index.data(Qt::CheckStateRole).toInt() == Qt::Checked) {
                QPen checkPen(QColor(255, 255, 255), 1.8);
                checkPen.setCapStyle(Qt::RoundCap);
                checkPen.setJoinStyle(Qt::RoundJoin);
                painter->setPen(checkPen);
                painter->drawLine(check.left() + 3.5, check.center().y(),
                                  check.left() + 6.5, check.bottom() - 3.5);
                painter->drawLine(check.left() + 6.5, check.bottom() - 3.5,
                                  check.right() - 2.5, check.top() + 3.5);
            }
        } else if (hasEpisodeGroup) {
            painter->setFont(subFont);
            painter->setPen(QColor(255, 255, 255, 150));
            const QRectF info(episodeCountRight - episodeCountWidth,
                              box.center().y() - 10.0, episodeCountWidth, 20.0);
            painter->drawText(info, Qt::AlignRight | Qt::AlignVCenter, episodeCountText);
            const qreal cx = toggleCenterX;
            const qreal cy = box.center().y();
            QPen arrowPen(QColor(255, 255, 255, 170), 1.5, Qt::SolidLine, Qt::RoundCap);
            painter->setPen(arrowPen);
            const bool expanded = index.data(Qt::UserRole + 12).toBool();
            if (expanded) {
                painter->drawLine(QPointF(cx - 4, cy - 2), QPointF(cx, cy + 2));
                painter->drawLine(QPointF(cx, cy + 2), QPointF(cx + 4, cy - 2));
            } else {
                painter->drawLine(QPointF(cx - 2, cy - 4), QPointF(cx + 2, cy));
                painter->drawLine(QPointF(cx + 2, cy), QPointF(cx - 2, cy + 4));
            }
        }

        // 悬停时在右侧显示删除按钮；正在播放的指示条只在未悬停时显示，避免重叠。
        if (hovered && !episode) {
            const QRectF deleteRect = deleteButtonRect(box);
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor(255, 255, 255, 26));
            painter->drawEllipse(deleteRect);

            QPen pen(QColor(240, 243, 250, 210), 1.4);
            pen.setCapStyle(Qt::RoundCap);
            painter->setPen(pen);
            const QPointF center = deleteRect.center();
            constexpr double arm = 3.6;
            painter->drawLine(QPointF(center.x() - arm, center.y() - arm),
                              QPointF(center.x() + arm, center.y() + arm));
            painter->drawLine(QPointF(center.x() - arm, center.y() + arm),
                              QPointF(center.x() + arm, center.y() - arm));
        } else if (playing && !hasEpisodeGroup && !episode) {
            // 分组行右侧是「集数 + 箭头」，剧集行右侧是勾选框；
            // 这两类行的播放状态交给左侧色条、底色和紫色边框，不再往右堆图标。
            // 普通条目的播放图标：三根上下跳动的音量条，相位由面板定时器推进。
            const double baseX = box.right() - 17;
            const double centerY = box.center().y();
            const int phase = m_phase ? *m_phase : 0;
            painter->setPen(Qt::NoPen);
            painter->setBrush(Theme::accentSecondary());
            constexpr double barWidth = 2.0;
            constexpr double minHeight = 4.0;
            constexpr double maxHeight = 14.0;
            for (int i = 0; i < 3; ++i) {
                const double wave = std::sin(phase * 0.62 + i * 2.1);
                const double span = (maxHeight - minHeight) * (i == 1 ? 1.0 : 0.8);
                const double height = minHeight + span * (0.5 + 0.5 * wave);
                painter->drawRoundedRect(
                    QRectF(baseX - 6 + i * 4, centerY - height / 2.0, barWidth, height), 1, 1);
            }
        }

        painter->restore();
    }

private:
    const int* m_phase = nullptr;
};

} // namespace

PlaylistPanel::PlaylistPanel(QWidget* parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("playlistPanel"));
    applyTheme();

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 16, 14, 14);
    root->setSpacing(10);

    m_headerWidget = new QWidget(this);
    auto* header = new QHBoxLayout(m_headerWidget);
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(2);

    m_countLabel = new QLabel(QStringLiteral("视频列表 · 0"), this);
    m_countLabel->setStyleSheet(
        QStringLiteral("color:#F1F3F9;font-size:14px;font-weight:700;background:transparent;"));

    m_expandAllButton = new QPushButton(QStringLiteral("展开全部"), this);
    m_expandAllButton->setObjectName(QStringLiteral("expandAllButton"));
    m_expandAllButton->setCursor(Qt::PointingHandCursor);
    m_expandAllButton->setFixedHeight(24);
    m_expandAllButton->setStyleSheet(QStringLiteral(
        "QPushButton#expandAllButton { background: rgba(124,92,255,26);"
        " border: 1px solid rgba(124,92,255,90); border-radius: 6px;"
        " color: #B9A8FF; font-size: 11px; padding: 0 8px; }"
        "QPushButton#expandAllButton:hover { background: rgba(124,92,255,56);"
        " color: #DCD4FF; }"));
    m_expandAllButton->setToolTip(QStringLiteral("展开或收起播放列表中的所有剧集"));
    m_expandAllButton->setVisible(false);

    auto* addButton = new IconButton(IconButton::Icon::FilePlus, this);
    addButton->setIconSize(16);
    addButton->setFixedSize(26, 26);
    addButton->setToolTip(QStringLiteral("添加文件 / 目录 / 视频地址 / 磁力链接"));
    auto* sortButton = new IconButton(IconButton::Icon::Sort, this);
    sortButton->setIconSize(16);
    sortButton->setFixedSize(26, 26);
    sortButton->setToolTip(QStringLiteral("排序列表"));
    m_modeButton = new IconButton(IconButton::Icon::LoopAll, this);
    m_modeButton->setIconSize(16);
    m_modeButton->setFixedSize(26, 26);
    m_modeButton->setCheckable(true);
    auto* clearButton = new IconButton(IconButton::Icon::Trash, this);
    clearButton->setIconSize(15);
    clearButton->setFixedSize(26, 26);
    clearButton->setToolTip(QStringLiteral("清空列表"));

    header->addWidget(m_countLabel);
    header->addWidget(m_expandAllButton);
    header->addStretch(1);
    header->addWidget(addButton);
    header->addWidget(sortButton);
    header->addWidget(m_modeButton);
    header->addWidget(clearButton);
    root->addWidget(m_headerWidget);

    m_stack = new QStackedWidget(this);
    m_stack->setStyleSheet(QStringLiteral("background: transparent;"));

    m_list = new QListWidget(m_stack);
    m_list->setItemDelegate(new PlaylistDelegate(&m_playAnimPhase, m_list));
    // 播放指示动画：90ms 一帧，只重绘正在播放的那一行。
    m_playAnimTimer = new QTimer(this);
    m_playAnimTimer->setInterval(90);
    connect(m_playAnimTimer, &QTimer::timeout, this, [this] {
        m_playAnimPhase = (m_playAnimPhase + 1) % 1024;
        repaintPlayingRows();
    });
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setUniformItemSizes(false);
    m_list->viewport()->setAutoFillBackground(true);
    QPalette listPalette = m_list->palette();
    listPalette.setColor(QPalette::Base, Theme::field());
    listPalette.setColor(QPalette::Window, Theme::field());
    m_list->setPalette(listPalette);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setMouseTracking(true);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    m_list->viewport()->setMouseTracking(true);
    m_list->viewport()->installEventFilter(this);
    m_list->installEventFilter(this);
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

    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        const auto type = static_cast<PlaylistRowType>(item->data(RowTypeRole).toInt());
        if (type == PlaylistRowType::Video) {
            // 单击播放；延时一小段，等双击判定，避免双击先触发播放。
            m_pendingClickIndex = item->data(PlaylistIndexRole).toInt();
            if (!m_clickTimer) {
                m_clickTimer = new QTimer(this);
                m_clickTimer->setSingleShot(true);
                m_clickTimer->setInterval(220);
                connect(m_clickTimer, &QTimer::timeout, this, [this] {
                    const int index = m_pendingClickIndex;
                    m_pendingClickIndex = -1;
                    if (index >= 0)
                        emit fileActivated(index);
                });
            }
            m_clickTimer->start();
            return;
        }
        if (isChildRow(type)) {
            emit episodeActivated(item->data(PathRole).toString(),
                                  item->data(TitleRole).toString());
        } else if (type == PlaylistRowType::DownloadSelected) {
            const QList<UrlResolver::Episode> episodes =
                selectedEpisodes(item->data(GroupUrlRole).toString());
            if (!episodes.isEmpty())
                emit batchDownloadRequested(episodes);
        } else if (type == PlaylistRowType::DownloadAll) {
            const QString groupUrl = item->data(GroupUrlRole).toString();
            emit batchDownloadRequested(m_episodeGroups.value(groupUrl));
        }
    });
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        const auto type = static_cast<PlaylistRowType>(item->data(RowTypeRole).toInt());
        if (type != PlaylistRowType::Video)
            return;
        // 双击是「展开/收起剧集」，已排队的单击播放取消。
        if (m_clickTimer)
            m_clickTimer->stop();
        m_pendingClickIndex = -1;
        const QString path = item->data(PathRole).toString();
        if (hasAnyGroup(path))
            toggleEpisodeGroup(path);
        else
            emit episodesRequested(path);
    });
    connect(m_list, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QListWidgetItem* item = m_list->itemAt(pos);
        const int row = item && item->data(RowTypeRole).toInt() ==
                                    static_cast<int>(PlaylistRowType::Video)
                            ? item->data(PlaylistIndexRole).toInt()
                            : -1;
        emit contextMenuRequested(row,
                                  m_list->viewport()->mapToGlobal(pos));
    });
    connect(addButton, &QAbstractButton::clicked, this, [this, addButton] {
        QMenu menu(this);
        styleMenu(menu);
        QAction* addFiles = menu.addAction(QStringLiteral("添加文件…"));
        QAction* addFolder = menu.addAction(QStringLiteral("添加目录…"));
        QAction* addUrl = menu.addAction(QStringLiteral("添加视频地址…"));
        QAction* addMagnet = menu.addAction(QStringLiteral("添加磁力链接播放…"));
        QAction* chosen = menu.exec(addButton->mapToGlobal(QPoint(0, addButton->height() + 4)));
        if (chosen == addFiles)
            emit addFilesRequested();
        else if (chosen == addFolder)
            emit addFolderRequested();
        else if (chosen == addUrl)
            emit addUrlRequested();
        else if (chosen == addMagnet)
            emit addMagnetRequested();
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
    connect(emptyButton, &QPushButton::clicked, this, &PlaylistPanel::addFolderRequested);
    connect(m_expandAllButton, &QPushButton::clicked, this,
            &PlaylistPanel::toggleAllEpisodeGroups);

    m_stack->setCurrentIndex(1);
}

void PlaylistPanel::applyTheme()
{
    setStyleSheet(QStringLiteral(
        "QFrame#playlistPanel { background: %1;"
        " border-left: 1px solid rgba(255,255,255,18);"
        " border-top-left-radius: 16px; border-bottom-left-radius: 16px; }"
        "QListWidget { background: %2; border: none; outline: none;"
        " border-radius: 10px; }"
        "QListWidget::item { border: none; }")
        .arg(Theme::background().lighter(106).name(), Theme::field().name()));
}

void PlaylistPanel::refreshTheme()
{
    applyTheme();
    if (m_list) {
        QPalette listPalette = m_list->palette();
        listPalette.setColor(QPalette::Base, Theme::field());
        listPalette.setColor(QPalette::Window, Theme::field());
        m_list->setPalette(listPalette);
    }
    update();
}

void PlaylistPanel::setFiles(const QStringList& files, int currentIndex, int playingIndex,
                             const QHash<QString, QString>& titles)
{
    m_playingIndex = playingIndex;
    m_files = files;
    m_currentIndex = currentIndex;
    m_titles = titles;

    QSet<QString> validFiles(files.begin(), files.end());
    for (auto it = m_episodeGroups.begin(); it != m_episodeGroups.end();) {
        if (!validFiles.contains(it.key())) {
            m_expandedGroups.remove(it.key());
            for (const UrlResolver::Episode& episode : it.value())
                m_selectedEpisodes.remove(episode.url);
            it = m_episodeGroups.erase(it);
        } else {
            ++it;
        }
    }

    for (auto it = m_fileGroups.begin(); it != m_fileGroups.end();) {
        if (!validFiles.contains(it.key())) {
            m_expandedGroups.remove(it.key());
            it = m_fileGroups.erase(it);
        } else {
            ++it;
        }
    }

    rebuildItems();

    rebuildCount();
    m_stack->setCurrentIndex(files.isEmpty() ? 1 : 0);
    m_list->viewport()->update();
}

void PlaylistPanel::setEpisodeGroup(const QString& pageUrl,
                                    const QList<UrlResolver::Episode>& episodes)
{
    if (pageUrl.isEmpty() || episodes.isEmpty())
        return;
    m_episodeGroups.insert(pageUrl, episodes);
    m_expandedGroups.insert(pageUrl);
    rebuildItems();
    rebuildCount();
    m_stack->setCurrentIndex(m_files.isEmpty() ? 1 : 0);
}

void PlaylistPanel::setFileGroup(const QString& groupKey,
                                 const QList<UrlResolver::Episode>& items)
{
    if (groupKey.isEmpty() || items.isEmpty())
        return;
    m_episodeGroups.remove(groupKey);
    m_fileGroups.insert(groupKey, items);
    m_expandedGroups.insert(groupKey);
    rebuildItems();
    rebuildCount();
    m_stack->setCurrentIndex(m_files.isEmpty() ? 1 : 0);
}

bool PlaylistPanel::hasEpisodeGroup(const QString& pageUrl) const
{
    return m_episodeGroups.contains(pageUrl);
}

QList<UrlResolver::Episode> PlaylistPanel::episodeGroupContaining(const QString& episodeUrl,
                                                                  QString* groupUrl) const
{
    if (episodeUrl.isEmpty())
        return {};
    const QString wanted = pageKeyOf(episodeUrl);
    for (auto it = m_episodeGroups.constBegin(); it != m_episodeGroups.constEnd(); ++it) {
        for (const UrlResolver::Episode& episode : it.value()) {
            if (pageKeyOf(episode.url) != wanted)
                continue;
            if (groupUrl)
                *groupUrl = it.key();
            return it.value();
        }
    }
    return {};
}

void PlaylistPanel::toggleEpisodeGroup(const QString& pageUrl)
{
    if (!hasAnyGroup(pageUrl))
        return;
    if (m_expandedGroups.contains(pageUrl))
        m_expandedGroups.remove(pageUrl);
    else
        m_expandedGroups.insert(pageUrl);
    rebuildItems();
    syncExpandAllButton();
}

void PlaylistPanel::rebuildItems()
{
    // 列表要重排，之前排队的单击播放作废（索引已经不可靠）。
    if (m_clickTimer)
        m_clickTimer->stop();
    m_pendingClickIndex = -1;
    m_list->blockSignals(true);
    m_list->clear();
    for (int fileIndex = 0; fileIndex < m_files.size(); ++fileIndex) {
        const QString& file = m_files.at(fileIndex);
        if (isGroupedEpisode(file))
            continue;
        auto* item = new QListWidgetItem(m_list);
        item->setData(PathRole, file);
        item->setData(PlaylistIndexRole, fileIndex);
        item->setData(RowTypeRole, static_cast<int>(PlaylistRowType::Video));
        const QString title = m_titles.value(file).trimmed();
        if (!title.isEmpty())
            item->setData(TitleRole, title);
        const bool hasEpisodes = m_episodeGroups.contains(file);
        const bool hasFiles = m_fileGroups.contains(file);
        const bool grouped = hasEpisodes || hasFiles;
        const QList<UrlResolver::Episode> children =
            hasFiles ? m_fileGroups.value(file) : m_episodeGroups.value(file);
        item->setData(Qt::UserRole + 10, grouped);
        item->setData(Qt::UserRole + 11, children.size());
        item->setData(Qt::UserRole + 12, m_expandedGroups.contains(file));
        item->setData(Qt::UserRole + 13, hasFiles);
        QString tooltip = title.isEmpty() ? file : title + QLatin1Char('\n') + file;
        if (grouped)
            tooltip += QStringLiteral("\n双击或点击右侧箭头展开 / 收起子列表");
        else if (UrlResolver::isSupportedSiteUrl(file))
            tooltip += QStringLiteral("\n双击读取剧集列表");
        item->setToolTip(tooltip);

        if (!m_expandedGroups.contains(file))
            continue;

        if (hasFiles) {
            for (const UrlResolver::Episode& child : children) {
                auto* childItem = new QListWidgetItem(m_list);
                childItem->setData(PathRole, child.url);
                childItem->setData(PlaylistIndexRole, -1);
                childItem->setData(RowTypeRole, static_cast<int>(PlaylistRowType::FileChild));
                childItem->setData(EpisodeNumberRole, child.number);
                childItem->setData(GroupUrlRole, file);
                childItem->setData(TitleRole, child.title);
                childItem->setData(Qt::UserRole + 14, child.subtitle);
                childItem->setToolTip(child.title +
                                      (child.subtitle.isEmpty()
                                           ? QString()
                                           : QLatin1Char('\n') + child.subtitle));
            }
            continue;
        }

        const QList<UrlResolver::Episode>& episodes = m_episodeGroups.value(file);
        for (const UrlResolver::Episode& episode : episodes) {
            auto* episodeItem = new QListWidgetItem(m_list);
            episodeItem->setData(PathRole, episode.url);
            episodeItem->setData(PlaylistIndexRole, m_files.indexOf(episode.url));
            episodeItem->setData(RowTypeRole, static_cast<int>(PlaylistRowType::Episode));
            episodeItem->setData(EpisodeNumberRole, episode.number);
            episodeItem->setData(GroupUrlRole, file);
            // 站点没返回分集名称时用序号兜底，避免列表里出现空白标题。
            QString episodeTitle = episode.title.trimmed();
            if (episodeTitle.isEmpty() ||
                episodeTitle == QString::number(episode.number))
                episodeTitle = QStringLiteral("第 %1 集").arg(episode.number);
            episodeItem->setData(TitleRole, episodeTitle);
            episodeItem->setFlags(episodeItem->flags() | Qt::ItemIsUserCheckable);
            episodeItem->setCheckState(m_selectedEpisodes.contains(episode.url) ? Qt::Checked
                                                                                : Qt::Unchecked);
            episodeItem->setToolTip(episodeTitle + QLatin1Char('\n') + episode.url);
        }

        auto* selectedItem = new QListWidgetItem(m_list);
        selectedItem->setData(RowTypeRole, static_cast<int>(PlaylistRowType::DownloadSelected));
        selectedItem->setData(GroupUrlRole, file);
        const int checkedCount = selectedEpisodes(file).size();
        selectedItem->setData(Qt::UserRole + 9, checkedCount);
        selectedItem->setText(QStringLiteral("下载勾选的 %1 集").arg(checkedCount));

        auto* allItem = new QListWidgetItem(m_list);
        allItem->setData(RowTypeRole, static_cast<int>(PlaylistRowType::DownloadAll));
        allItem->setData(GroupUrlRole, file);
        allItem->setText(QStringLiteral("下载全部 %1 集").arg(episodes.size()));
    }
    m_list->blockSignals(false);

    int currentRow = -1;
    if (m_currentIndex >= 0 && m_currentIndex < m_files.size()) {
        for (int row = 0; row < m_list->count(); ++row) {
            const auto type = static_cast<PlaylistRowType>(
                m_list->item(row)->data(RowTypeRole).toInt());
            if ((type == PlaylistRowType::Video || isChildRow(type)) &&
                m_list->item(row)->data(PlaylistIndexRole).toInt() == m_currentIndex) {
                currentRow = row;
                break;
            }
        }
    }
    m_list->setCurrentRow(currentRow);
    updatePlayingRows();
}

void PlaylistPanel::setPlayingIndex(int index)
{
    m_playingIndex = index;
    updatePlayingRows();
}

void PlaylistPanel::setPlayingEpisode(const QString& url)
{
    if (m_playingEpisodeUrl == url) {
        // 同一个剧集重复设置时也要保证高亮是最新的（列表可能刚重建）。
        updatePlayingRows();
        return;
    }
    m_playingEpisodeUrl = url;
    updatePlayingRows();
    if (url.isEmpty())
        return;
    // 高亮的剧集可能在折叠的分组里或滚动区外，把它滚进可见范围。
    for (int row = 0; row < m_list->count(); ++row) {
        QListWidgetItem* item = m_list->item(row);
        if (            isChildRow(static_cast<PlaylistRowType>(item->data(RowTypeRole).toInt())) &&
            item->data(PathRole).toString() == url) {
            m_list->scrollToItem(item, QAbstractItemView::EnsureVisible);
            break;
        }
    }
}

// 统一决定每一行是不是「正在播放」：
// 列表条目按播放索引判断，剧集条目额外支持「不在播放列表里、直接播放」的地址。
void PlaylistPanel::updatePlayingRows()
{
    for (int row = 0; row < m_list->count(); ++row) {
        QListWidgetItem* item = m_list->item(row);
        const auto type = static_cast<PlaylistRowType>(item->data(RowTypeRole).toInt());
        if (type != PlaylistRowType::Video && !isChildRow(type))
            continue;
        const bool byIndex = m_playingIndex >= 0 &&
            item->data(PlaylistIndexRole).toInt() == m_playingIndex;
        const bool byEpisode = !m_playingEpisodeUrl.isEmpty() &&
            item->data(PathRole).toString() == m_playingEpisodeUrl;
        item->setData(PlayingRole, byIndex || byEpisode);
    }
    m_list->viewport()->update();
    syncPlayAnimation();
}

// 有播放中的条目才跑动画；否则停表并把相位归零，避免空转重绘。
void PlaylistPanel::syncPlayAnimation()
{
    if (!m_playAnimTimer)
        return;
    bool anyPlaying = false;
    for (int row = 0; row < m_list->count(); ++row) {
        if (m_list->item(row)->data(PlayingRole).toBool()) {
            anyPlaying = true;
            break;
        }
    }
    if (anyPlaying) {
        if (!m_playAnimTimer->isActive())
            m_playAnimTimer->start();
    } else {
        m_playAnimTimer->stop();
        m_playAnimPhase = 0;
    }
}

void PlaylistPanel::repaintPlayingRows()
{
    for (int row = 0; row < m_list->count(); ++row) {
        QListWidgetItem* item = m_list->item(row);
        if (!item->data(PlayingRole).toBool())
            continue;
        const QRect rect = m_list->visualItemRect(item);
        if (rect.isValid())
            m_list->viewport()->update(rect);
    }
}

void PlaylistPanel::setCurrentIndex(int index)
{
    m_currentIndex = index;
    for (int row = 0; row < m_list->count(); ++row) {
        QListWidgetItem* item = m_list->item(row);
        const auto type = static_cast<PlaylistRowType>(item->data(RowTypeRole).toInt());
        if ((type == PlaylistRowType::Video || isChildRow(type)) &&
            item->data(PlaylistIndexRole).toInt() == index) {
            m_list->setCurrentRow(row);
            return;
        }
    }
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

    if (auto* layout = qobject_cast<QVBoxLayout*>(this->layout())) {
        layout->setContentsMargins(collapsed ? 0 : 26, collapsed ? 0 : 16,
                                   collapsed ? 0 : 14, collapsed ? 0 : 14);
        layout->setSpacing(collapsed ? 0 : 10);
    }

    update();
}

void PlaylistPanel::setExpandHandleVisible(bool visible)
{
    Q_UNUSED(visible); // 折叠手柄已改为 MainWindow 的浮动层
}

void PlaylistPanel::resizeEvent(QResizeEvent* event)
{
    QFrame::resizeEvent(event);
    // 宽度变化会影响标题栏能否容纳「展开全部」按钮。
    syncExpandAllButton();
}

bool PlaylistPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_list->viewport()) {
        if (event->type() == QEvent::MouseMove) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            QListWidgetItem* item = m_list->itemAt(mouse->pos());
            bool overButton = false;
            if (item) {
                const auto type = static_cast<PlaylistRowType>(item->data(RowTypeRole).toInt());
                const QRectF rowRect(m_list->visualItemRect(item));
                const QRectF box = rowBoxFor(rowRect, type);
                overButton = (type == PlaylistRowType::Episode &&
                              episodeCheckRect(box).contains(mouse->pos())) ||
                             (type == PlaylistRowType::Video && deleteButtonRect(box).contains(
                                                                     mouse->pos())) ||
                             (type == PlaylistRowType::Video &&
                              item->data(Qt::UserRole + 10).toBool() &&
                              episodeToggleRect(box, true).contains(mouse->pos()));
            }
            m_list->viewport()->setCursor(overButton ? Qt::PointingHandCursor : Qt::ArrowCursor);
        } else if (event->type() == QEvent::MouseButtonRelease) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() == Qt::LeftButton) {
                QListWidgetItem* item = m_list->itemAt(mouse->pos());
                if (!item)
                    return QFrame::eventFilter(watched, event);
                const auto type = static_cast<PlaylistRowType>(item->data(RowTypeRole).toInt());
                const QRectF box = rowBoxFor(QRectF(m_list->visualItemRect(item)), type);
                if (type == PlaylistRowType::Episode &&
                    episodeCheckRect(box).contains(mouse->pos())) {
                    const QString url = item->data(PathRole).toString();
                    if (m_selectedEpisodes.contains(url))
                        m_selectedEpisodes.remove(url);
                    else
                        m_selectedEpisodes.insert(url);
                    rebuildItems();
                    return true;
                }
                if (type == PlaylistRowType::Video &&
                    deleteButtonRect(box).contains(mouse->pos())) {
                    emit removeRequested(item->data(PlaylistIndexRole).toInt());
                    return true;
                }
                // 点右侧的「N 集 / 箭头」：就地展开或收起该剧集分组。
                if (type == PlaylistRowType::Video &&
                    item->data(Qt::UserRole + 10).toBool() &&
                    episodeToggleRect(box, true).contains(mouse->pos())) {
                    if (m_clickTimer)
                        m_clickTimer->stop();
                    m_pendingClickIndex = -1;
                    toggleEpisodeGroup(item->data(PathRole).toString());
                    return true;
                }
            }
        } else if (event->type() == QEvent::Leave) {
            m_list->viewport()->setCursor(Qt::ArrowCursor);
        }
    } else if (watched == m_list && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Delete) {
            const QListWidgetItem* item = m_list->currentItem();
            if (item && item->data(RowTypeRole).toInt() ==
                            static_cast<int>(PlaylistRowType::Video)) {
                emit removeRequested(item->data(PlaylistIndexRole).toInt());
                return true;
            }
        }
    }
    return QFrame::eventFilter(watched, event);
}

void PlaylistPanel::rebuildCount()
{
    m_countLabel->setText(QStringLiteral("视频列表 · %1").arg(visibleFileCount()));
    syncExpandAllButton();
}

void PlaylistPanel::syncExpandAllButton()
{
    if (!m_expandAllButton)
        return;
    // 面板被拖窄后标题栏放不下这个按钮，先隐藏，避免挤掉「视频列表 · N」；
    // 这种宽度下仍可从列表右键菜单展开/收起全部剧集。
    constexpr int kExpandButtonMinPanelWidth = 306;
    const bool roomEnough = width() >= kExpandButtonMinPanelWidth;
    const bool hasGroups = !m_episodeGroups.isEmpty() || !m_fileGroups.isEmpty();
    m_expandAllButton->setVisible(hasGroups && roomEnough);
    if (!hasGroups || !roomEnough)
        return;
    // 只要还有收起的分组，按钮就是「展开全部」；全部展开后变成「折叠全部」。
    const bool anyCollapsed = isAnyEpisodeGroupCollapsed();
    m_expandAllButton->setText(anyCollapsed ? QStringLiteral("展开全部")
                                            : QStringLiteral("折叠全部"));
    m_expandAllButton->setToolTip(anyCollapsed
                                      ? QStringLiteral("展开播放列表中所有收起的剧集")
                                      : QStringLiteral("收起播放列表中所有已展开的剧集"));
}

bool PlaylistPanel::isAnyEpisodeGroupCollapsed() const
{
    for (auto it = m_episodeGroups.cbegin(); it != m_episodeGroups.cend(); ++it) {
        if (!m_expandedGroups.contains(it.key()))
            return true;
    }
    for (auto it = m_fileGroups.cbegin(); it != m_fileGroups.cend(); ++it) {
        if (!m_expandedGroups.contains(it.key()))
            return true;
    }
    return false;
}

void PlaylistPanel::expandAllEpisodeGroups()
{
    if (m_episodeGroups.isEmpty() && m_fileGroups.isEmpty())
        return;
    for (auto it = m_episodeGroups.cbegin(); it != m_episodeGroups.cend(); ++it)
        m_expandedGroups.insert(it.key());
    for (auto it = m_fileGroups.cbegin(); it != m_fileGroups.cend(); ++it)
        m_expandedGroups.insert(it.key());
    rebuildItems();
    syncExpandAllButton();
}

void PlaylistPanel::collapseAllEpisodeGroups()
{
    if (m_expandedGroups.isEmpty())
        return;
    m_expandedGroups.clear();
    rebuildItems();
    syncExpandAllButton();
}

void PlaylistPanel::toggleAllEpisodeGroups()
{
    if (m_episodeGroups.isEmpty() && m_fileGroups.isEmpty())
        return;
    if (isAnyEpisodeGroupCollapsed())
        expandAllEpisodeGroups();
    else
        collapseAllEpisodeGroups();
}

bool PlaylistPanel::isGroupedEpisode(const QString& path) const
{
    for (auto it = m_episodeGroups.cbegin(); it != m_episodeGroups.cend(); ++it) {
        if (it.key() == path)
            continue;
        for (const UrlResolver::Episode& episode : it.value()) {
            if (episode.url == path)
                return true;
        }
    }
    return false;
}

int PlaylistPanel::visibleFileCount() const
{
    int count = 0;
    for (const QString& file : m_files) {
        if (!isGroupedEpisode(file))
            ++count;
    }
    return count;
}

QList<UrlResolver::Episode> PlaylistPanel::selectedEpisodes(const QString& groupUrl) const
{
    QList<UrlResolver::Episode> result;
    for (const UrlResolver::Episode& episode : m_episodeGroups.value(groupUrl)) {
        if (m_selectedEpisodes.contains(episode.url))
            result.append(episode);
    }
    return result;
}
