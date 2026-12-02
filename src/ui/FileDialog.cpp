#include "ui/FileDialog.h"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace {

const QStringList& videoExtensions()
{
    static const QStringList exts = {
        QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("avi"),
        QStringLiteral("mov"), QStringLiteral("wmv"), QStringLiteral("flv"),
        QStringLiteral("webm"), QStringLiteral("m4v"), QStringLiteral("ts"),
        QStringLiteral("mpg"), QStringLiteral("mpeg"), QStringLiteral("rmvb"),
        QStringLiteral("3gp"), QStringLiteral("m2ts"),
    };
    return exts;
}

bool isVideoFile(const QFileInfo& info)
{
    return info.isFile() && videoExtensions().contains(info.suffix().toLower());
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

class FileItemDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        const bool selected = option.state & QStyle::State_Selected;
        const bool hovered = option.state & QStyle::State_MouseOver;
        const QRect r = option.rect.adjusted(2, 2, -2, -2);

        if (selected || hovered) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(selected ? QColor(124, 92, 255, 60)
                                       : QColor(255, 255, 255, 14));
            painter->drawRoundedRect(r, 8, 8);
        }

        const bool isDir = index.data(Qt::UserRole).toBool();
        const QString name = index.data(Qt::DisplayRole).toString();
        const QString detail = index.data(Qt::UserRole + 1).toString();

        // 图标
        const QRectF iconRect(r.left() + 10, r.center().y() - 11, 22, 22);
        painter->setPen(QPen(selected ? QColor(0xC9, 0xB6, 0xFF) : QColor(0x8F, 0x98, 0xAD), 1.6,
                             Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->setBrush(Qt::NoBrush);
        if (isDir) {
            QPainterPath p;
            p.moveTo(iconRect.left(), iconRect.top() + 5);
            p.lineTo(iconRect.left() + 8, iconRect.top() + 5);
            p.lineTo(iconRect.left() + 10, iconRect.top() + 8);
            p.lineTo(iconRect.right(), iconRect.top() + 8);
            p.lineTo(iconRect.right(), iconRect.bottom());
            p.lineTo(iconRect.left(), iconRect.bottom());
            p.closeSubpath();
            painter->drawPath(p);
        } else {
            painter->drawRoundedRect(iconRect.adjusted(1, 2, -1, -2), 4, 4);
            painter->setBrush(selected ? QColor(0xC9, 0xB6, 0xFF) : QColor(0xB6, 0xBE, 0xD0));
            painter->setPen(Qt::NoPen);
            QPainterPath tri;
            tri.moveTo(iconRect.center().x() - 3, iconRect.center().y() - 4);
            tri.lineTo(iconRect.center().x() + 4, iconRect.center().y());
            tri.lineTo(iconRect.center().x() - 3, iconRect.center().y() + 4);
            tri.closeSubpath();
            painter->drawPath(tri);
        }

        // 名称
        const int textLeft = int(iconRect.right()) + 12;
        const int detailWidth = 92;
        QRect nameRect(textLeft, r.top(), r.width() - textLeft - detailWidth - 8, r.height());
        QFont f = option.font;
        f.setPixelSize(13);
        painter->setFont(f);
        painter->setPen(selected ? Qt::white : QColor(0xE6, 0xEA, 0xF2));
        const QString elided =
            painter->fontMetrics().elidedText(name, Qt::ElideMiddle, nameRect.width());
        painter->drawText(nameRect, Qt::AlignVCenter | Qt::AlignLeft, elided);

        // 右侧详情
        QFont small = option.font;
        small.setPixelSize(11);
        painter->setFont(small);
        painter->setPen(QColor(255, 255, 255, 95));
        painter->drawText(QRect(r.right() - detailWidth, r.top(), detailWidth - 6, r.height()),
                          Qt::AlignVCenter | Qt::AlignRight, detail);
        painter->restore();
    }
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
    setModal(true);
    resize(860, 560);

    const QString start = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    m_currentDir = QDir(start.isEmpty() ? QDir::homePath() : start).absolutePath();

    buildUi();
    navigateTo(m_currentDir);
}

QStringList FileDialog::pickFiles(QWidget* parent, const QString& startDir)
{
    FileDialog dialog(Mode::OpenFiles, parent);
    if (!startDir.isEmpty())
        dialog.navigateTo(startDir);
    if (dialog.exec() != QDialog::Accepted)
        return {};
    return dialog.property("selectedFiles").toStringList();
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
    bar->setFixedHeight(46);
    auto* layout = new QHBoxLayout(bar);
    layout->setContentsMargins(18, 0, 12, 0);

    auto* title = new QLabel(m_mode == Mode::OpenFiles ? QStringLiteral("打开视频")
                                                       : QStringLiteral("选择文件夹"),
                             bar);
    title->setStyleSheet(QStringLiteral("color:#F2F4FA;font-size:14px;font-weight:700;"));
    layout->addWidget(title);
    layout->addStretch(1);

    auto* close = new QPushButton(QStringLiteral("✕"), bar);
    close->setFixedSize(30, 30);
    close->setCursor(Qt::PointingHandCursor);
    close->setStyleSheet(
        QStringLiteral("QPushButton{background:transparent;border:none;color:#9AA3B5;"
                       "font-size:14px;border-radius:8px;}"
                       "QPushButton:hover{background:#3A2430;color:#FF9AA8;}"));
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    layout->addWidget(close);

    bar->installEventFilter(this);
    m_titleBar = bar;
    return bar;
}

QWidget* FileDialog::createSidebar()
{
    auto* side = new QWidget(this);
    side->setFixedWidth(176);
    auto* layout = new QVBoxLayout(side);
    layout->setContentsMargins(10, 8, 10, 12);
    layout->setSpacing(4);

    struct Place {
        QString name;
        QStandardPaths::StandardLocation location;
    };
    const Place places[] = {
        { QStringLiteral("桌面"), QStandardPaths::DesktopLocation },
        { QStringLiteral("下载"), QStandardPaths::DownloadLocation },
        { QStringLiteral("视频"), QStandardPaths::MoviesLocation },
        { QStringLiteral("主目录"), QStandardPaths::HomeLocation },
    };
    for (const Place& place : places) {
        const QString path =
            QStandardPaths::writableLocation(place.location);
        if (path.isEmpty())
            continue;
        auto* button = new QPushButton(place.name, side);
        button->setCursor(Qt::PointingHandCursor);
        button->setStyleSheet(
            QStringLiteral("QPushButton{text-align:left;padding:8px 12px;border:none;"
                           "border-radius:8px;color:#C9D0DE;background:transparent;}"
                           "QPushButton:hover{background:rgba(255,255,255,16);color:white;}"));
        connect(button, &QPushButton::clicked, this, [this, path] { navigateTo(path); });
        layout->addWidget(button);
    }

    layout->addSpacing(8);
    auto* drivesLabel = new QLabel(QStringLiteral("此电脑"), side);
    drivesLabel->setStyleSheet(QStringLiteral("color:rgba(255,255,255,90);font-size:11px;"
                                              "padding:4px 12px;"));
    layout->addWidget(drivesLabel);
    for (const QFileInfo& drive : QDir::drives()) {
        auto* button = new QPushButton(drive.absoluteFilePath(), side);
        button->setCursor(Qt::PointingHandCursor);
        button->setStyleSheet(
            QStringLiteral("QPushButton{text-align:left;padding:7px 12px;border:none;"
                           "border-radius:8px;color:#B9C1D2;background:transparent;}"
                           "QPushButton:hover{background:rgba(255,255,255,16);color:white;}"));
        const QString path = drive.absoluteFilePath();
        connect(button, &QPushButton::clicked, this, [this, path] { navigateTo(path); });
        layout->addWidget(button);
    }
    layout->addStretch(1);
    return side;
}

QWidget* FileDialog::createToolbar()
{
    auto* bar = new QWidget(this);
    auto* layout = new QHBoxLayout(bar);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    const QString navStyle =
        QStringLiteral("QPushButton{background:rgba(255,255,255,12);border:none;border-radius:8px;"
                       "color:#CDD3E1;padding:0 12px;height:32px;}"
                       "QPushButton:hover{background:rgba(255,255,255,24);color:white;}");

    auto* up = new QPushButton(QStringLiteral("↑"), bar);
    up->setFixedSize(34, 32);
    up->setStyleSheet(navStyle);
    up->setToolTip(QStringLiteral("返回上级 (Backspace)"));
    connect(up, &QPushButton::clicked, this, [this] {
        QDir dir(m_currentDir);
        if (dir.cdUp())
            navigateTo(dir.absolutePath());
    });
    layout->addWidget(up);

    m_addressEdit = new QLineEdit(bar);
    m_addressEdit->setFixedHeight(32);
    m_addressEdit->setStyleSheet(
        QStringLiteral("QLineEdit{background:rgba(255,255,255,10);border:1px solid rgba(255,255,255,16);"
                       "border-radius:8px;color:#E8ECF5;padding:0 10px;font-size:12px;}"
                       "QLineEdit:focus{border-color:#7C5CFF;}"));
    connect(m_addressEdit, &QLineEdit::returnPressed, this, [this] {
        navigateTo(m_addressEdit->text().trimmed());
    });
    layout->addWidget(m_addressEdit, 1);

    m_filterCombo = new QComboBox(bar);
    m_filterCombo->setFixedHeight(32);
    m_filterCombo->addItem(QStringLiteral("视频文件"));
    m_filterCombo->addItem(QStringLiteral("所有文件"));
    m_filterCombo->setStyleSheet(
        QStringLiteral("QComboBox{background:rgba(255,255,255,10);border:1px solid rgba(255,255,255,16);"
                       "border-radius:8px;color:#E8ECF5;padding:0 10px;font-size:12px;}"
                       "QComboBox QAbstractItemView{background:#1E2129;color:#E8ECF5;"
                       "selection-background-color:#5B49C9;border:1px solid rgba(255,255,255,18);}"));
    connect(m_filterCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { refresh(); });
    layout->addWidget(m_filterCombo);

    if (m_mode == Mode::OpenFiles) {
        m_modeButton = new QPushButton(QStringLiteral("选择文件夹"), bar);
        m_modeButton->setFixedHeight(32);
        m_modeButton->setStyleSheet(navStyle);
        connect(m_modeButton, &QPushButton::clicked, this, [this] {
            m_mode = Mode::PickDirectory;
            m_modeButton->setVisible(false);
            m_okButton->setText(QStringLiteral("选择此文件夹"));
            m_filterCombo->setVisible(false);
            update();
        });
        layout->addWidget(m_modeButton);
    }
    return bar;
}

QWidget* FileDialog::createBottomBar()
{
    auto* bar = new QWidget(this);
    auto* layout = new QHBoxLayout(bar);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    auto* label = new QLabel(m_mode == Mode::OpenFiles ? QStringLiteral("文件名")
                                                       : QStringLiteral("文件夹"),
                             bar);
    label->setStyleSheet(QStringLiteral("color:rgba(255,255,255,120);font-size:12px;"));
    layout->addWidget(label);

    m_nameEdit = new QLineEdit(bar);
    m_nameEdit->setFixedHeight(34);
    m_nameEdit->setStyleSheet(
        QStringLiteral("QLineEdit{background:rgba(255,255,255,10);border:1px solid rgba(255,255,255,18);"
                       "border-radius:8px;color:#F2F4FA;padding:0 10px;font-size:12px;}"
                       "QLineEdit:focus{border-color:#7C5CFF;}"));
    connect(m_nameEdit, &QLineEdit::returnPressed, this, &FileDialog::acceptSelection);
    layout->addWidget(m_nameEdit, 1);

    auto* cancel = new QPushButton(QStringLiteral("取消"), bar);
    cancel->setFixedSize(88, 34);
    cancel->setCursor(Qt::PointingHandCursor);
    cancel->setStyleSheet(
        QStringLiteral("QPushButton{background:rgba(255,255,255,10);border:1px solid rgba(255,255,255,16);"
                       "border-radius:8px;color:#D6DBE7;font-size:12px;}"
                       "QPushButton:hover{background:rgba(255,255,255,20);color:white;}"));
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    layout->addWidget(cancel);

    m_okButton = new QPushButton(m_mode == Mode::OpenFiles ? QStringLiteral("打开")
                                                           : QStringLiteral("选择此文件夹"),
                                 bar);
    m_okButton->setFixedSize(118, 34);
    m_okButton->setCursor(Qt::PointingHandCursor);
    m_okButton->setStyleSheet(
        QStringLiteral("QPushButton{background:#6C55E0;border:none;border-radius:8px;color:white;"
                       "font-size:12px;font-weight:600;}"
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
        QStringLiteral("QWidget#dialogPanel{background:#1A1A1F;border:1px solid rgba(255,255,255,22);"
                       "border-radius:14px;}"));
    outer->addWidget(panel);

    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(createTitleBar());

    auto* content = new QWidget(panel);
    auto* contentLayout = new QHBoxLayout(content);
    contentLayout->setContentsMargins(14, 8, 16, 10);
    contentLayout->setSpacing(12);
    contentLayout->addWidget(createSidebar());

    auto* right = new QWidget(content);
    auto* rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(8);
    rightLayout->addWidget(createToolbar());

    m_list = new QListWidget(right);
    m_list->setItemDelegate(new FileItemDelegate(m_list));
    m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_list->setMouseTracking(true);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setStyleSheet(
        QStringLiteral("QListWidget{background:rgba(0,0,0,60);border:1px solid rgba(255,255,255,12);"
                       "border-radius:10px;padding:6px;outline:none;}"));
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        const QString path = item->data(Qt::UserRole + 2).toString();
        const QFileInfo info(path);
        if (info.isDir()) {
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
    rightLayout->addWidget(createBottomBar());

    contentLayout->addWidget(right, 1);
    layout->addWidget(content, 1);
}

void FileDialog::navigateTo(const QString& path)
{
    const QFileInfo info(path);
    if (!info.exists() || !info.isDir())
        return;
    m_currentDir = QDir(path).absolutePath();
    m_addressEdit->setText(QDir::toNativeSeparators(m_currentDir));
    m_nameEdit->clear();
    refresh();
}

void FileDialog::refresh()
{
    if (!m_list)
        return;
    m_list->clear();

    QDir dir(m_currentDir);
    QFileInfoList entries;
    if (m_mode == Mode::PickDirectory || m_filterCombo->currentIndex() == 0) {
        entries = dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot,
                                    QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
    } else {
        entries = dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot,
                                    QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
    }

    for (const QFileInfo& info : entries) {
        const bool isDir = info.isDir();
        if (!isDir) {
            if (m_mode == Mode::PickDirectory)
                continue;
            if (m_filterCombo->currentIndex() == 0 && !isVideoFile(info))
                continue;
        }
        auto* item = new QListWidgetItem();
        item->setText(info.fileName());
        item->setData(Qt::UserRole, isDir);
        item->setData(Qt::UserRole + 1,
                      isDir ? QStringLiteral("文件夹") : humanSize(info.size()));
        item->setData(Qt::UserRole + 2, info.absoluteFilePath());
        m_list->addItem(item);
    }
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
