#include "ui/EpisodeDialog.h"

#include "ui/Theme.h"

#include <QAbstractButton>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace {

constexpr int kRowHeight = 46;

// 自绘关闭按钮：不依赖字体里的 ✕ 字形，避免被全局按钮样式挤变形。
class CloseButton : public QAbstractButton {
public:
    explicit CloseButton(QWidget* parent = nullptr)
        : QAbstractButton(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover, true);
        setFixedSize(32, 32);
        setToolTip(QStringLiteral("关闭 (Esc)"));
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF box = QRectF(rect()).adjusted(1, 1, -1, -1);
        const bool hot = underMouse() || isDown();
        if (hot) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(isDown() ? QColor(255, 110, 130, 64) : QColor(255, 110, 130, 32));
            painter.drawRoundedRect(box, 9, 9);
        }

        QPen pen(hot ? QColor(0xFF, 0xB4, 0xC0) : QColor(0x9A, 0xA3, 0xB5), 1.7,
                 Qt::SolidLine, Qt::RoundCap);
        painter.setPen(pen);
        const QPointF center = box.center();
        constexpr qreal half = 5.5;
        painter.drawLine(QPointF(center.x() - half, center.y() - half),
                         QPointF(center.x() + half, center.y() + half));
        painter.drawLine(QPointF(center.x() + half, center.y() - half),
                         QPointF(center.x() - half, center.y() + half));
    }
};

// 每行：左侧集数徽标 + 右侧标题，悬停 / 选中用紫色描边高亮。
class EpisodeDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        Q_UNUSED(option);
        Q_UNUSED(index);
        return QSize(0, kRowHeight);
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const bool selected = option.state & QStyle::State_Selected;
        const bool hovered = option.state & QStyle::State_MouseOver;
        const QRect row = option.rect;

        painter->fillRect(row, Theme::field());

        const QRectF box = QRectF(row).adjusted(6, 3, -6, -3);
        if (selected) {
            painter->setPen(QPen(Theme::withAlpha(Theme::accent(), 140), 1.0));
            painter->setBrush(Theme::withAlpha(Theme::accent(), 48));
            painter->drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 9, 9);
        } else if (hovered) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor(255, 255, 255, 14));
            painter->drawRoundedRect(box, 9, 9);
        }

        const int number = index.data(Qt::UserRole).toInt();
        const QString title = index.data(Qt::DisplayRole).toString();

        const QRectF badge(box.left() + 10, box.center().y() - 12, 38, 24);
        painter->setPen(Qt::NoPen);
        painter->setBrush(selected ? Theme::withAlpha(Theme::accent(), 200) : QColor(255, 255, 255, 20));
        painter->drawRoundedRect(badge, 7, 7);
        QFont numberFont = option.font;
        numberFont.setPixelSize(12);
        numberFont.setBold(true);
        painter->setFont(numberFont);
        painter->setPen(selected ? Qt::white : QColor(0xB6, 0xBE, 0xD0));
        painter->drawText(badge, Qt::AlignCenter,
                          QStringLiteral("%1").arg(number, 2, 10, QLatin1Char('0')));

        QFont titleFont = option.font;
        titleFont.setPixelSize(14);
        painter->setFont(titleFont);
        painter->setPen(selected ? Qt::white : QColor(0xDA, 0xDF, 0xEA));
        const QRect textRect(int(badge.right()) + 14, row.top(),
                             int(box.right() - badge.right()) - 26, row.height());
        const QString elided =
            QFontMetrics(titleFont).elidedText(title, Qt::ElideRight, textRect.width());
        painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, elided);

        painter->restore();
    }
};

} // namespace

EpisodeDialog::EpisodeDialog(const QString& title, const QList<UrlResolver::Episode>& episodes,
                             QWidget* parent)
    : QDialog(parent)
    , m_episodes(episodes)
{
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, false);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setWindowModality(Qt::WindowModal);
    setStyleSheet(QStringLiteral(
        "QDialog { background: %3; border: 1px solid #2C3242; }"
        "QLabel { color: #C9D0E0; }"
        "QListWidget { background: %4; border: 1px solid #242A36; border-radius: 10px;"
        " outline: none; }"
        "QListWidget::item { background: transparent; }"
        "QPushButton { background: %1; border: none; border-radius: 8px; color: white;"
        " padding: 8px 20px; font-weight: 600; font-size: 13px; }"
        "QPushButton:hover { background: %2; }"
        "QPushButton#secondary { background: %5; color: #C9D0E0; }"
        "QPushButton#secondary:hover { background: %6; }")
        .arg(Theme::accentHex(), Theme::hoverHex(), Theme::surface().name(),
             Theme::field().name(), Theme::elevated().name(),
             Theme::elevated().lighter(112).name()));

    const int itemCount = qMax(1, m_episodes.size());
    const int rows = qMin(itemCount, 11);
    int height = 140 + rows * kRowHeight;
    if (parent) {
        const int maxHeight = qMax(320, parent->height() - 80);
        height = qMin(height, maxHeight);
    }
    setFixedSize(620, height);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(22, 16, 22, 18);
    root->setSpacing(14);

    auto* header = new QHBoxLayout();
    header->setSpacing(10);

    auto* heading = new QLabel(title, this);
    heading->setStyleSheet(
        QStringLiteral("color: #F2F4FA; font-size: 16px; font-weight: 700;"));
    header->addWidget(heading, 1);

    auto* count = new QLabel(QStringLiteral("共 %1 集").arg(m_episodes.size()), this);
    count->setStyleSheet(QStringLiteral("color: #7E869B; font-size: 12px;"));
    header->addWidget(count);

    auto* close = new CloseButton(this);
    connect(close, &QAbstractButton::clicked, this, &QDialog::reject);
    header->addWidget(close);
    root->addLayout(header);

    m_list = new QListWidget(this);
    m_list->setItemDelegate(new EpisodeDelegate(m_list));
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_list->setMouseTracking(true);
    m_list->setFocusPolicy(Qt::StrongFocus);
    m_list->setStyleSheet(
        QStringLiteral("QScrollBar:vertical { background: transparent; width: 8px; margin: 4px; }"
                       "QScrollBar::handle:vertical { background: rgba(255,255,255,40);"
                       " border-radius: 4px; min-height: 24px; }"
                       "QScrollBar::handle:vertical:hover { background: rgba(255,255,255,72); }"
                       "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {"
                       " height: 0; }"
                       "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {"
                       " background: transparent; }"));
    for (int i = 0; i < m_episodes.size(); ++i) {
        const UrlResolver::Episode& episode = m_episodes.at(i);
        QString name = episode.title;
        // 部分站点分集标题只有序号（“1”“2”），避免重复显示。
        if (name.isEmpty() || name == QString::number(episode.number))
            name = QStringLiteral("第 %1 集").arg(episode.number);
        auto* item = new QListWidgetItem(name, m_list);
        item->setData(Qt::UserRole, episode.number);
        item->setToolTip(name);
    }
    if (m_list->count() > 0)
        m_list->setCurrentRow(0);
    root->addWidget(m_list, 1);

    auto* footer = new QHBoxLayout();
    footer->setSpacing(10);
    footer->addStretch(1);

    auto* addAll = new QPushButton(QStringLiteral("全部加入播放列表"), this);
    addAll->setObjectName(QStringLiteral("secondary"));
    addAll->setCursor(Qt::PointingHandCursor);
    connect(addAll, &QPushButton::clicked, this, [this] {
        m_addAll = true;
        accept();
    });
    footer->addWidget(addAll);

    auto* play = new QPushButton(QStringLiteral("播放选中"), this);
    play->setCursor(Qt::PointingHandCursor);
    play->setDefault(true);
    connect(play, &QPushButton::clicked, this, &QDialog::accept);
    footer->addWidget(play);
    root->addLayout(footer);

    connect(m_list, &QListWidget::itemDoubleClicked, this, &QDialog::accept);
    connect(m_list, &QListWidget::itemActivated, this, &QDialog::accept);
}

UrlResolver::Episode EpisodeDialog::selectedEpisode() const
{
    if (!m_list)
        return UrlResolver::Episode{};
    const int row = m_list->currentRow();
    if (row < 0 || row >= m_episodes.size())
        return UrlResolver::Episode{};
    return m_episodes.at(row);
}

void EpisodeDialog::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && event->position().y() < 64) {
        m_dragging = true;
        m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        return;
    }
    QDialog::mousePressEvent(event);
}

void EpisodeDialog::mouseMoveEvent(QMouseEvent* event)
{
    if (m_dragging) {
        move(event->globalPosition().toPoint() - m_dragOffset);
        return;
    }
    QDialog::mouseMoveEvent(event);
}

void EpisodeDialog::mouseReleaseEvent(QMouseEvent* event)
{
    m_dragging = false;
    QDialog::mouseReleaseEvent(event);
}
