#include "ui/FileDialog.h"

#include "ui/Theme.h"

#include <QAbstractButton>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>
#include <QScrollBar>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace {

constexpr int kRowHeight = 44; // 逻辑像素，Qt 会随 DPI 自动缩放

const QStringList& videoExtensions()
{
    static const QStringList exts = {
        QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("avi"),
        QStringLiteral("mov"), QStringLiteral("wmv"), QStringLiteral("flv"),
        QStringLiteral("webm"), QStringLiteral("m4v"), QStringLiteral("ts"),
        QStringLiteral("mpg"), QStringLiteral("mpeg"), QStringLiteral("rmvb"),
        QStringLiteral("3gp"), QStringLiteral("m2ts"),
        QStringLiteral("m3u8"), QStringLiteral("m3u"),
        // 音乐文件：在音乐播放模式中打开
        QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("wav"),
        QStringLiteral("aac"), QStringLiteral("m4a"), QStringLiteral("ape"),
        QStringLiteral("ogg"), QStringLiteral("oga"), QStringLiteral("opus"),
        QStringLiteral("wma"), QStringLiteral("aiff"), QStringLiteral("aif"),
        QStringLiteral("mka"),
    };
    return exts;
}

bool isVideoFile(const QFileInfo& info)
{
    return info.isFile() && videoExtensions().contains(info.suffix().toLower());
}

bool isTorrentFile(const QFileInfo& info)
{
    return info.isFile() &&
           info.suffix().compare(QStringLiteral("torrent"), Qt::CaseInsensitive) == 0;
}

bool isArchiveFile(const QFileInfo& info)
{
    if (!info.isFile())
        return false;
    const QString suffix = info.suffix().toLower();
    return suffix == QStringLiteral("zip") || suffix == QStringLiteral("rar") ||
           suffix == QStringLiteral("7z");
}

bool isImageFile(const QFileInfo& info)
{
    if (!info.isFile())
        return false;
    const QString suffix = info.suffix().toLower();
    static const QStringList exts = {
        QStringLiteral("png"),  QStringLiteral("jpg"),  QStringLiteral("jpeg"),
        QStringLiteral("jfif"), QStringLiteral("bmp"),  QStringLiteral("gif"),
        QStringLiteral("webp"), QStringLiteral("tif"),  QStringLiteral("tiff"),
        QStringLiteral("ico"),  QStringLiteral("ppm"),  QStringLiteral("pgm"),
        QStringLiteral("pbm"),  QStringLiteral("xbm"),  QStringLiteral("xpm"),
    };
    return exts.contains(suffix);
}

QString humanSize(qint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(bytes / 1024);
    if (bytes < qint64(1024) * 1024 * 1024)
        return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
    return QStringLiteral("%1 GB").arg(bytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}

// 绘制统一的线性图标（文件夹 / 视频 / 桌面 / 下载 / 视频目录 / 主目录 / 磁盘）。
QPixmap placePixmap(const QString& kind, const QColor& color, int side = 20)
{
    QPixmap pix(side * 2, side * 2);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.scale(2.0, 2.0);
    p.setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    const double s = side;

    if (kind == QLatin1String("video")) {
        p.drawRoundedRect(QRectF(2, 3, s - 4, s - 6), 3, 3);
        p.setBrush(color);
        p.setPen(Qt::NoPen);
        QPainterPath tri;
        tri.moveTo(s * 0.42, s * 0.36);
        tri.lineTo(s * 0.66, s * 0.5);
        tri.lineTo(s * 0.42, s * 0.64);
        tri.closeSubpath();
        p.drawPath(tri);
    } else if (kind == QLatin1String("drive")) {
        p.drawRoundedRect(QRectF(2, 4, s - 4, s - 8), 3, 3);
        p.drawLine(QPointF(2, s - 7), QPointF(s - 2, s - 7));
    } else if (kind == QLatin1String("home")) {
        p.drawLine(QPointF(2, s * 0.5), QPointF(s * 0.5, 3));
        p.drawLine(QPointF(s * 0.5, 3), QPointF(s - 2, s * 0.5));
        p.drawRect(QRectF(4, s * 0.5, s - 8, s * 0.42));
    } else if (kind == QLatin1String("download")) {
        p.drawLine(QPointF(s * 0.5, 2), QPointF(s * 0.5, s * 0.62));
        p.drawLine(QPointF(s * 0.28, s * 0.44), QPointF(s * 0.5, s * 0.66));
        p.drawLine(QPointF(s * 0.72, s * 0.44), QPointF(s * 0.5, s * 0.66));
        p.drawLine(QPointF(3, s - 4), QPointF(s - 3, s - 4));
    } else if (kind == QLatin1String("desktop")) {
        p.drawRoundedRect(QRectF(2, 3, s - 4, s - 8), 2, 2);
        p.drawLine(QPointF(s * 0.35, s - 2), QPointF(s * 0.65, s - 2));
        p.drawLine(QPointF(s * 0.5, s - 5), QPointF(s * 0.5, s - 2));
    } else { // folder
        QPainterPath path;
        path.moveTo(2, 5);
        path.lineTo(s * 0.42, 5);
        path.lineTo(s * 0.52, 7.5);
        path.lineTo(s - 2, 7.5);
        path.lineTo(s - 2, s - 4);
        path.lineTo(2, s - 4);
        path.closeSubpath();
        p.drawPath(path);
    }
    p.end();
    pix.setDevicePixelRatio(2.0);
    return pix;
}

QIcon iconFor(const QString& kind, const QColor& color)
{
    return QIcon(placePixmap(kind, color));
}

// 自绘关闭按钮：不依赖字体里的 ✕ 字形，也不会被全局按钮样式里的
// padding（8px 18px）挤压到 30x30 的盒子外面导致“显示异常”。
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
            painter.setBrush(isDown() ? QColor(255, 110, 130, 64)
                                      : QColor(255, 110, 130, 32));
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

// 左侧位置栏与文件列表共用同一套行高与绘制规则，保证不重叠。
class RowDelegate : public QStyledItemDelegate {
public:
    enum Kind { Places, Files };

    explicit RowDelegate(Kind kind, QObject* parent = nullptr)
        : QStyledItemDelegate(parent), m_kind(kind) {}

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
        const bool playing = index.data(Qt::UserRole + 10).toBool();
        const QRect row = option.rect;

        // 行底不透明填充，避免透明 viewport 叠加残影。
        painter->fillRect(row, Theme::field());

        const QRectF box = QRectF(row).adjusted(4, 3, -4, -3);
        if (playing) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(Theme::withAlpha(Theme::accent(), 40));
            painter->drawRoundedRect(box, 10, 10);
            painter->setPen(QPen(Theme::withAlpha(Theme::accent(), 110), 1.0));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
        } else if (selected) {
            painter->setPen(QPen(Theme::withAlpha(Theme::accent(), 120), 1.0));
            painter->setBrush(Theme::withAlpha(Theme::accent(), 45));
            painter->drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
        } else if (hovered) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor(255, 255, 255, 14));
            painter->drawRoundedRect(box, 10, 10);
        }

        if (m_kind == Places) {
            const QString name = index.data(Qt::DisplayRole).toString();
            const QString kind = index.data(Qt::UserRole).toString();
            const QIcon icon = iconFor(kind, selected ? QColor(0xD9, 0xCE, 0xFF)
                                                      : QColor(0x99, 0xA2, 0xB4));
            const QRect iconRect(row.left() + 14, row.center().y() - 10, 20, 20);
            icon.paint(painter, iconRect, Qt::AlignCenter);
            QFont f = option.font;
            f.setPixelSize(14);
            painter->setFont(f);
            painter->setPen(selected ? Qt::white : QColor(0xC5, 0xCC, 0xD9));
            painter->drawText(QRect(iconRect.right() + 14, row.top(),
                                    row.width() - iconRect.right() - 26, row.height()),
                              Qt::AlignVCenter | Qt::AlignLeft, name);
            painter->restore();
            return;
        }

        const bool isDir = index.data(Qt::UserRole).toBool();
        const QString name = index.data(Qt::DisplayRole).toString();
        const QString detail = index.data(Qt::UserRole + 1).toString();

        const QRect iconRect(row.left() + 14, row.center().y() - 11, 22, 22);
        const QIcon icon = iconFor(isDir ? QStringLiteral("folder") : QStringLiteral("video"),
                                   selected ? QColor(0xD9, 0xCE, 0xFF)
                                            : QColor(0x9A, 0xA3, 0xB5));
        icon.paint(painter, iconRect, Qt::AlignCenter);

        const int detailWidth = 96;
        const int textLeft = iconRect.right() + 14;
        QRect nameRect(textLeft, row.top() + 5,
                       row.width() - textLeft - detailWidth - 18, kRowHeight / 2);
        QFont titleFont = option.font;
        titleFont.setPixelSize(14);
        painter->setFont(titleFont);
        painter->setPen(selected ? Qt::white : QColor(0xE6, 0xEA, 0xF2));
        painter->drawText(nameRect, Qt::AlignVCenter | Qt::AlignLeft,
                          painter->fontMetrics().elidedText(name, Qt::ElideMiddle,
                                                            nameRect.width()));

        QRect subRect = nameRect;
        subRect.moveTop(kRowHeight / 2 - 1);
        subRect.setHeight(kRowHeight / 2);
        QFont subFont = option.font;
        subFont.setPixelSize(12);
        painter->setFont(subFont);
        painter->setPen(QColor(255, 255, 255, 105));
        painter->drawText(subRect, Qt::AlignVCenter | Qt::AlignLeft, detail);

        painter->restore();
    }

private:
    Kind m_kind;
};

QStringList videoNameFilters()
{
    QStringList patterns;
    for (const QString& ext : videoExtensions())
        patterns << QStringLiteral("*.%1").arg(ext);
    return patterns;
}

} // namespace

FileDialog::FileDialog(Mode mode, QWidget* parent)
    : QDialog(parent)
    , m_mode(mode)
{
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAutoFillBackground(false);
    setModal(true);
    resize(900, 600);

    const QString start = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    m_currentDir = QDir(start.isEmpty() ? QDir::homePath() : start).absolutePath();

    buildUi();
    navigateTo(m_currentDir);
}

QStringList FileDialog::pickFiles(QWidget* parent, const QString& startDir, int filterIndex)
{
    FileDialog dialog(Mode::OpenFiles, parent);
    if (!startDir.isEmpty())
        dialog.navigateTo(startDir);
    if (filterIndex > 0 && dialog.m_filterCombo &&
        filterIndex < dialog.m_filterCombo->count()) {
        dialog.m_filterCombo->setCurrentIndex(filterIndex);
    }
    if (dialog.exec() != QDialog::Accepted)
        return {};
    return dialog.property("selectedFiles").toStringList();
}

QStringList FileDialog::pickImageFiles(QWidget* parent, const QString& startDir)
{
    return pickFiles(parent, startDir, 3);
}

QString FileDialog::pickDirectory(QWidget* parent, const QString& startDir)
{
    FileDialog dialog(Mode::PickDirectory, parent);
    if (!startDir.isEmpty())
        dialog.navigateTo(startDir);
    if (dialog.exec() != QDialog::Accepted)
        return {};
    return dialog.property("selectedDir").toString();
}

QWidget* FileDialog::createTitleBar()
{
    auto* bar = new QWidget(this);
    bar->setFixedHeight(48);
    auto* layout = new QHBoxLayout(bar);
    layout->setContentsMargins(20, 0, 14, 0);

    auto* title = new QLabel(m_mode == Mode::OpenFiles ? QStringLiteral("打开视频")
                                                       : QStringLiteral("选择文件夹"),
                             bar);
    title->setStyleSheet(QStringLiteral("color:#F2F4FA;font-size:15px;font-weight:700;"));
    layout->addWidget(title);
    layout->addStretch(1);

    auto* close = new CloseButton(bar);
    connect(close, &QAbstractButton::clicked, this, &QDialog::reject);
    layout->addWidget(close);

    bar->installEventFilter(this);
    m_titleBar = bar;
    return bar;
}

QWidget* FileDialog::createSidebar()
{
    m_places = new QListWidget(this);
    m_places->setFixedWidth(196);
    m_places->setFrameShape(QFrame::NoFrame);
    m_places->setItemDelegate(new RowDelegate(RowDelegate::Places, m_places));
    m_places->setSelectionMode(QAbstractItemView::SingleSelection);
    m_places->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_places->setUniformItemSizes(true);
    m_places->setSpacing(0);
    m_places->setStyleSheet(
        QStringLiteral("QListWidget{background:transparent;border:none;outline:none;}"
                       "QScrollBar:vertical{width:6px;background:transparent;margin:2px;}"
                       "QScrollBar::handle:vertical{background:rgba(255,255,255,40);"
                       "border-radius:3px;min-height:24px;}"
                       "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}"));
    m_places->setGridSize(QSize(0, kRowHeight));

    struct Place {
        QString name;
        QString kind;
        QString path;
    };
    QList<Place> places;
    const auto addStd = [&places](const QString& name, const QString& kind,
                                  QStandardPaths::StandardLocation location) {
        const QString path = QStandardPaths::writableLocation(location);
        if (!path.isEmpty())
            places.append({ name, kind, path });
    };
    addStd(QStringLiteral("桌面"), QStringLiteral("desktop"),
           QStandardPaths::DesktopLocation);
    addStd(QStringLiteral("下载"), QStringLiteral("download"),
           QStandardPaths::DownloadLocation);
    addStd(QStringLiteral("视频"), QStringLiteral("video"),
           QStandardPaths::MoviesLocation);
    addStd(QStringLiteral("主目录"), QStringLiteral("home"), QStandardPaths::HomeLocation);

    for (const QFileInfo& drive : QDir::drives()) {
        places.append({ drive.absoluteFilePath().left(2), QStringLiteral("drive"),
                        drive.absoluteFilePath() });
    }

    for (const Place& place : places) {
        auto* item = new QListWidgetItem(place.name, m_places);
        item->setData(Qt::UserRole, place.kind);
        item->setData(Qt::UserRole + 1, place.path);
        item->setSizeHint(QSize(0, kRowHeight));
    }

    connect(m_places, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        navigateTo(item->data(Qt::UserRole + 1).toString());
    });
    return m_places;
}

QWidget* FileDialog::createToolbar()
{
    auto* bar = new QWidget(this);
    auto* layout = new QHBoxLayout(bar);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    const QString navStyle =
        QStringLiteral("QPushButton{background:rgba(255,255,255,12);border:none;border-radius:8px;"
                       "color:#CDD3E1;padding:0 12px;height:34px;}"
                       "QPushButton:hover{background:rgba(255,255,255,24);color:white;}");

    auto* up = new QPushButton(QStringLiteral("↑"), bar);
    up->setFixedSize(36, 34);
    up->setStyleSheet(navStyle);
    up->setToolTip(QStringLiteral("返回上级 (Backspace)"));
    connect(up, &QPushButton::clicked, this, [this] {
        QDir dir(m_currentDir);
        if (dir.cdUp())
            navigateTo(dir.absolutePath());
    });
    layout->addWidget(up);

    m_breadcrumb = new QWidget(bar);
    auto* crumbLayout = new QHBoxLayout(m_breadcrumb);
    crumbLayout->setContentsMargins(6, 0, 6, 0);
    crumbLayout->setSpacing(2);
    m_breadcrumb->setStyleSheet(
        QStringLiteral("QWidget{background:rgba(255,255,255,9);border-radius:10px;}"));
    layout->addWidget(m_breadcrumb, 1);
    rebuildBreadcrumb();

    m_filterCombo = new QComboBox(bar);
    m_filterCombo->setFixedHeight(34);
    m_filterCombo->addItem(QStringLiteral("媒体文件"));
    m_filterCombo->addItem(QStringLiteral("压缩包"));
    m_filterCombo->addItem(QStringLiteral("种子文件"));
    m_filterCombo->addItem(QStringLiteral("图片文件"));
    m_filterCombo->addItem(QStringLiteral("所有文件"));
    m_filterCombo->setStyleSheet(
        QStringLiteral("QComboBox{background:rgba(255,255,255,10);border:1px solid rgba(255,255,255,16);"
                       "border-radius:9px;color:#E8ECF5;padding:0 12px;font-size:13px;}"
                       "QComboBox QAbstractItemView{background:#1E2129;color:#E8ECF5;"
                       "selection-background-color:#5B49C9;border:1px solid rgba(255,255,255,18);}"));
    connect(m_filterCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { populate(); });
    layout->addWidget(m_filterCombo);
    return bar;
}

QWidget* FileDialog::createBottomBar()
{
    auto* bar = new QWidget(this);
    auto* layout = new QHBoxLayout(bar);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    auto* label = new QLabel(m_mode == Mode::OpenFiles ? QStringLiteral("文件名")
                                                       : QStringLiteral("文件夹"),
                             bar);
    label->setStyleSheet(QStringLiteral("color:rgba(255,255,255,120);font-size:12px;"));
    layout->addWidget(label);

    m_nameEdit = new QLineEdit(bar);
    m_nameEdit->setFixedHeight(36);
    m_nameEdit->setStyleSheet(
        QStringLiteral("QLineEdit{background:rgba(255,255,255,10);border:1px solid rgba(255,255,255,18);"
                       "border-radius:9px;color:#F2F4FA;padding:0 12px;font-size:13px;}"
                       "QLineEdit:focus{border-color:%1;}")
            .arg(Theme::accentHex()));
    connect(m_nameEdit, &QLineEdit::returnPressed, this, &FileDialog::acceptSelection);
    layout->addWidget(m_nameEdit, 1);

    auto* cancel = new QPushButton(QStringLiteral("取消"), bar);
    cancel->setFixedHeight(36);
    cancel->setMinimumWidth(72);
    cancel->setCursor(Qt::PointingHandCursor);
    cancel->setStyleSheet(
        QStringLiteral("QPushButton{background:transparent;border:none;color:#B9C1D2;"
                       "font-size:13px;padding:0 12px;}"
                       "QPushButton:hover{color:white;}"));
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    layout->addWidget(cancel);

    m_okButton = new QPushButton(m_mode == Mode::OpenFiles ? QStringLiteral("打开")
                                                           : QStringLiteral("选择此文件夹"),
                                 bar);
    m_okButton->setFixedHeight(36);
    m_okButton->setMinimumWidth(120);
    m_okButton->setCursor(Qt::PointingHandCursor);
    m_okButton->setStyleSheet(
        QStringLiteral("QPushButton{background:#6C55E0;border:none;border-radius:9px;color:white;"
                       "font-size:13px;font-weight:600;padding:0 18px;}"
                       "QPushButton:hover{background:#7C66EE;}"));
    connect(m_okButton, &QPushButton::clicked, this, &FileDialog::acceptSelection);
    layout->addWidget(m_okButton);
    return bar;
}

void FileDialog::buildUi()
{
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(18, 18, 18, 18);

    auto* panel = new QWidget(this);
    panel->setObjectName(QStringLiteral("dialogPanel"));
    panel->setStyleSheet(
        QStringLiteral("QWidget#dialogPanel{background:%1;"
                       "border:1px solid rgba(255,255,255,20);border-radius:16px;}")
            .arg(Theme::surface().name()));
    outer->addWidget(panel);

    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(createTitleBar());

    auto* content = new QWidget(panel);
    auto* contentLayout = new QHBoxLayout(content);
    contentLayout->setContentsMargins(18, 10, 20, 12);
    contentLayout->setSpacing(16);
    contentLayout->addWidget(createSidebar());

    auto* right = new QWidget(content);
    auto* rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(10);
    rightLayout->addWidget(createToolbar());

    m_list = new QListWidget(right);
    m_list->setItemDelegate(new RowDelegate(RowDelegate::Files, m_list));
    m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_list->setMouseTracking(true);
    m_list->setUniformItemSizes(true);
    m_list->setSpacing(0);
    m_list->setGridSize(QSize(0, kRowHeight));
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setStyleSheet(
        QStringLiteral("QListWidget{background:%1;border:1px solid rgba(255,255,255,12);"
                       "border-radius:12px;outline:none;padding:4px;}"
                       "QScrollBar:vertical{width:8px;background:transparent;margin:2px;}"
                       "QScrollBar::handle:vertical{background:rgba(255,255,255,45);"
                       "border-radius:4px;min-height:32px;}"
                       "QScrollBar::handle:vertical:hover{background:rgba(255,255,255,70);}"
                       "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}")
            .arg(Theme::field().name()));
    m_list->viewport()->setAutoFillBackground(true);
    QPalette listPalette = m_list->palette();
    listPalette.setColor(QPalette::Base, Theme::field());
    listPalette.setColor(QPalette::Window, Theme::field());
    m_list->setPalette(listPalette);

    connect(m_list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        const QString path = item->data(Qt::UserRole + 2).toString();
        if (QFileInfo(path).isDir()) {
            navigateTo(path);
        } else {
            setProperty("selectedFiles", QStringList{ path });
            accept();
        }
    });
    connect(m_list, &QListWidget::itemSelectionChanged, this, [this] {
        if (m_mode != Mode::OpenFiles)
            return;
        const auto selected = m_list->selectedItems();
        if (selected.size() == 1)
            m_nameEdit->setText(selected.first()->data(Qt::DisplayRole).toString());
    });
    rightLayout->addWidget(m_list, 1);

    m_emptyLabel = new QLabel(QStringLiteral("此文件夹没有可用的媒体文件"), right);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setStyleSheet(
        QStringLiteral("color:rgba(255,255,255,90);font-size:13px;background:%1;"
                       "border:1px solid rgba(255,255,255,12);border-radius:12px;")
            .arg(Theme::field().name()));
    m_emptyLabel->hide();
    rightLayout->addWidget(m_emptyLabel, 1);

    rightLayout->addWidget(createBottomBar());

    contentLayout->addWidget(right, 1);
    layout->addWidget(content, 1);
}

void FileDialog::rebuildBreadcrumb()
{
    if (!m_breadcrumb)
        return;
    auto* layout = qobject_cast<QHBoxLayout*>(m_breadcrumb->layout());
    if (!layout)
        return;
    while (QLayoutItem* child = layout->takeAt(0)) {
        if (QWidget* widget = child->widget()) {
            // 先隐藏并脱离父级，避免 deleteLater 生效前旧胶囊与新手柄重叠绘制。
            widget->hide();
            widget->setParent(nullptr);
            widget->deleteLater();
        }
        delete child;
    }

    QStringList parts = QDir::toNativeSeparators(m_currentDir).split(QLatin1Char('\\'),
                                                                    Qt::SkipEmptyParts);
    if (m_currentDir.startsWith(QLatin1Char('/')))
        parts = m_currentDir.split(QLatin1Char('/'), Qt::SkipEmptyParts);

    // 逐级累积出每个分段的完整路径
    QList<QPair<QString, QString>> crumbs; // 显示文本 / 目标路径
    QString built;
    for (int i = 0; i < parts.size(); ++i) {
        if (i > 0)
            built += QLatin1Char('/');
        built += parts.at(i);
        QString target = built;
        if (!target.isEmpty() && target.at(0).isLetter() && target.size() >= 2
            && target.at(1) == QLatin1Char(':'))
            target += QLatin1Char('/');
        crumbs.append({ parts.at(i), target });
    }

    // 路径过深时保留首段 + 省略号 + 最后 3 段，避免胶囊互相挤压重叠。
    QList<QPair<QString, QString>> visible;
    int ellipsisIndex = -1;
    if (crumbs.size() > 5) {
        visible.append(crumbs.first());
        visible.append({ QStringLiteral("…"), crumbs.at(crumbs.size() - 4).second });
        ellipsisIndex = 1;
        for (int i = crumbs.size() - 3; i < crumbs.size(); ++i)
            visible.append(crumbs.at(i));
    } else {
        visible = crumbs;
    }

    const QFontMetrics fm(m_breadcrumb->font());
    const auto pillStyle =
        QStringLiteral("QPushButton{background:transparent;border:none;color:#C8D0DE;"
                       "padding:0 6px;font-size:12px;height:34px;}"
                       "QPushButton:hover{background:rgba(255,255,255,16);color:white;"
                       "border-radius:8px;}");

    for (int i = 0; i < visible.size(); ++i) {
        const QString text = visible.at(i).first;
        const QString path = visible.at(i).second;
        auto* pill = new QPushButton(text, m_breadcrumb);
        pill->setCursor(Qt::PointingHandCursor);
        pill->setStyleSheet(pillStyle);
        const int maxWidth = 180;
        pill->setFixedWidth(qMin(fm.horizontalAdvance(text) + 20, maxWidth));
        pill->setToolTip(path);
        connect(pill, &QPushButton::clicked, this, [this, path] { navigateTo(path); });
        layout->addWidget(pill);
        if (i < visible.size() - 1) {
            auto* sep = new QLabel(QStringLiteral("›"), m_breadcrumb);
            sep->setStyleSheet(QStringLiteral("color:rgba(255,255,255,60);font-size:12px;"));
            layout->addWidget(sep);
        }
    }
    Q_UNUSED(ellipsisIndex);
    layout->addStretch(1);
}

void FileDialog::navigateTo(const QString& path)
{
    const QFileInfo info(path);
    if (!info.exists() || !info.isDir())
        return;
    m_currentDir = QDir(path).absolutePath();
    rebuildBreadcrumb();
    m_nameEdit->clear();
    populate();

    for (int i = 0; i < m_places->count(); ++i) {
        QListWidgetItem* item = m_places->item(i);
        if (QDir::cleanPath(item->data(Qt::UserRole + 1).toString())
            == QDir::cleanPath(m_currentDir)) {
            m_places->setCurrentItem(item);
            break;
        }
    }
    if (m_places->currentItem()
        && QDir::cleanPath(m_places->currentItem()->data(Qt::UserRole + 1).toString())
               != QDir::cleanPath(m_currentDir)) {
        m_places->clearSelection();
        m_places->setCurrentItem(nullptr);
    }
}

void FileDialog::populate()
{
    if (!m_list)
        return;
    m_list->clear();

    QDir dir(m_currentDir);
    // 迅雷等下载工具保存的 .torrent 通常带隐藏属性，若不显式包含 Hidden 就永远列不出来。
    const QFileInfoList entries =
        dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden,
                          QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);

    for (const QFileInfo& info : entries) {
        const bool isDir = info.isDir();
        // 只放行隐藏的种子文件，其他隐藏项（目录 / 系统文件）照旧不展示。
        if (info.isHidden() && (isDir || !isTorrentFile(info)))
            continue;
        if (!isDir) {
            if (m_mode == Mode::PickDirectory)
                continue;
            const int filter = m_filterCombo ? m_filterCombo->currentIndex() : 0;
            if (filter == 0 && !isVideoFile(info))
                continue;
            if (filter == 1 && !isArchiveFile(info))
                continue;
            if (filter == 2 && !isTorrentFile(info))
                continue;
            if (filter == 3 && !isImageFile(info))
                continue;
        }
        auto* item = new QListWidgetItem(info.fileName(), m_list);
        item->setData(Qt::UserRole, isDir);
        item->setData(Qt::UserRole + 1,
                      isDir ? QStringLiteral("文件夹") : humanSize(info.size()));
        item->setData(Qt::UserRole + 2, info.absoluteFilePath());
        item->setSizeHint(QSize(0, kRowHeight));
    }
    updateEmptyState();
}

void FileDialog::updateEmptyState()
{
    if (!m_emptyLabel || !m_list)
        return;
    const bool empty = m_list->count() == 0;
    const int filter = m_filterCombo ? m_filterCombo->currentIndex() : 0;
    m_emptyLabel->setText(filter == 1 ? QStringLiteral("此文件夹没有可用的压缩包")
                            : filter == 2 ? QStringLiteral("此文件夹没有可用的种子文件")
                            : filter == 3 ? QStringLiteral("此文件夹没有可用的图片")
                                          : QStringLiteral("此文件夹没有可用的媒体文件"));
    m_emptyLabel->setVisible(empty);
    m_list->setVisible(!empty);
}

void FileDialog::acceptSelection()
{
    if (m_mode == Mode::PickDirectory) {
        const auto selected = m_list->selectedItems();
        QString target = m_currentDir;
        if (selected.size() == 1
            && QFileInfo(selected.first()->data(Qt::UserRole + 2).toString()).isDir()) {
            target = selected.first()->data(Qt::UserRole + 2).toString();
        }
        setProperty("selectedDir", target);
        accept();
        return;
    }

    QStringList files;
    const QString typed = m_nameEdit->text().trimmed();
    if (!typed.isEmpty()) {
        QFileInfo info(QDir(m_currentDir).filePath(typed));
        if (info.exists())
            files << info.absoluteFilePath();
    }
    if (files.isEmpty()) {
        for (QListWidgetItem* item : m_list->selectedItems()) {
            const QString path = item->data(Qt::UserRole + 2).toString();
            if (QFileInfo(path).isFile())
                files << path;
        }
    }
    if (files.isEmpty())
        return;
    setProperty("selectedFiles", files);
    accept();
}

void FileDialog::keyPressEvent(QKeyEvent* event)
{
    switch (event->key()) {
    case Qt::Key_Escape:
        reject();
        return;
    case Qt::Key_Backspace:
        if (!m_nameEdit->hasFocus()) {
            QDir dir(m_currentDir);
            if (dir.cdUp())
                navigateTo(dir.absolutePath());
            return;
        }
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        acceptSelection();
        return;
    case Qt::Key_A:
        if (event->modifiers() & Qt::ControlModifier) {
            m_list->selectAll();
            return;
        }
        break;
    default:
        break;
    }
    QDialog::keyPressEvent(event);
}

bool FileDialog::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_titleBar) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            m_dragOffset = mouse->globalPosition().toPoint() - frameGeometry().topLeft();
            m_dragging = true;
            return true;
        }
        if (event->type() == QEvent::MouseMove && m_dragging) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->buttons() & Qt::LeftButton)
                move(mouse->globalPosition().toPoint() - m_dragOffset);
            return true;
        }
        if (event->type() == QEvent::MouseButtonRelease) {
            m_dragging = false;
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}
