#include "SetupWindow.h"

#include "InstallWorker.h"
#include "Widgets.h"
#include "ui/BrandLogo.h"

#include <QDir>
#include <QFileInfo>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>

namespace {

constexpr int Shadow = 18;
constexpr int PanelRadius = 16;
constexpr int TitleHeight = 52;
constexpr int SidebarWidth = 252;
constexpr int InstalledSizeMb = 238;

QFont uiFont(int pixelSize, QFont::Weight weight = QFont::Normal)
{
    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setPixelSize(pixelSize);
    font.setWeight(weight);
    return font;
}

QLabel* makeLabel(const QString& text, const QString& style, QWidget* parent,
                  bool wrap = false)
{
    auto* label = new QLabel(text, parent);
    label->setStyleSheet(style);
    label->setWordWrap(wrap);
    label->setAttribute(Qt::WA_NoSystemBackground);
    return label;
}

QWidget* makeFeatureRow(QWidget* parent, const QString& title, const QString& description)
{
    auto* row = new QWidget(parent);
    row->setAttribute(Qt::WA_NoSystemBackground);

    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 5, 0, 0);
    layout->setSpacing(14);

    auto* dot = new QLabel(row);
    dot->setFixedSize(8, 8);
    dot->setStyleSheet(QStringLiteral(
        "background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #7C5CFF,stop:1 #35CFFF);"
        "border-radius:4px;"));

    auto* texts = new QVBoxLayout;
    texts->setContentsMargins(0, 0, 0, 0);
    texts->setSpacing(3);
    texts->addWidget(makeLabel(title, QStringLiteral("color:#E4E9F4;font-size:13px;"
                                                     "font-weight:600;background:transparent;"),
                               row));
    texts->addWidget(makeLabel(description, QStringLiteral("color:#8E98AE;font-size:12px;"
                                                           "background:transparent;"),
                               row, true));

    layout->addWidget(dot, 0, Qt::AlignTop);
    layout->addLayout(texts, 1);
    return row;
}

bool isUnder(const QString& path, const QString& base)
{
    if (base.isEmpty())
        return false;
    QString normalizedPath = QDir::fromNativeSeparators(path).toLower();
    QString normalizedBase = QDir::fromNativeSeparators(base).toLower();
    while (normalizedBase.endsWith(QLatin1Char('/')))
        normalizedBase.chop(1);
    if (normalizedBase.isEmpty())
        return false;
    return normalizedPath == normalizedBase
        || normalizedPath.startsWith(normalizedBase + QLatin1Char('/'));
}

bool needsElevation(const QString& dir)
{
    const QStringList bases = {
        qEnvironmentVariable("ProgramW6432"),
        qEnvironmentVariable("ProgramFiles"),
        qEnvironmentVariable("ProgramFiles(x86)"),
    };
    for (const QString& base : bases) {
        if (isUnder(dir, base))
            return true;
    }

    const QFileInfo info(dir);
    if (info.exists())
        return !info.isWritable();
    const QFileInfo parent(info.absolutePath());
    return parent.exists() && !parent.isWritable();
}

QRect panelRectFor(const QRect& windowRect)
{
    return windowRect.adjusted(Shadow, Shadow, -Shadow, -Shadow);
}

// ---------------------------------------------------------------------------
// 自绘标题栏
// ---------------------------------------------------------------------------
class SetupTitleBar : public QWidget {
public:
    explicit SetupTitleBar(SetupWindow* owner, QWidget* parent)
        : QWidget(parent)
        , m_owner(owner)
    {
        setFixedHeight(TitleHeight);
        setMouseTracking(true);
        setAttribute(Qt::WA_NoSystemBackground);
    }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        painter.setPen(QPen(QColor(255, 255, 255, 12), 1.0));
        painter.drawLine(QPointF(0, height() - 0.5), QPointF(width(), height() - 0.5));

        painter.setFont(uiFont(12, QFont::DemiBold));
        painter.setPen(QColor(0xC5, 0xCD, 0xDF));
        painter.drawText(QRectF(24, 0, width() - 140, height()),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         QStringLiteral("矩阵播放器 · 安装程序"));

        paintWindowButton(painter, minimizeRect(), false, m_hover == 1);
        paintWindowButton(painter, closeRect(), true, m_hover == 2);
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        int hover = 0;
        if (minimizeRect().contains(event->pos()))
            hover = 1;
        else if (closeRect().contains(event->pos()))
            hover = 2;
        if (hover != m_hover) {
            m_hover = hover;
            setCursor(hover ? Qt::PointingHandCursor : Qt::ArrowCursor);
            update();
        }
        QWidget::mouseMoveEvent(event);
    }

    void leaveEvent(QEvent* event) override
    {
        if (m_hover != 0) {
            m_hover = 0;
            update();
        }
        QWidget::leaveEvent(event);
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton) {
            QWidget::mousePressEvent(event);
            return;
        }
        if (closeRect().contains(event->pos())) {
            m_owner->requestClose();
            return;
        }
        if (minimizeRect().contains(event->pos())) {
            m_owner->showMinimized();
            return;
        }
        if (window()->windowHandle())
            window()->windowHandle()->startSystemMove();
    }

private:
    QRect minimizeRect() const { return QRect(width() - 88, 14, 30, 30); }
    QRect closeRect() const { return QRect(width() - 48, 14, 30, 30); }

    void paintWindowButton(QPainter& painter, const QRectF& rect, bool close, bool hover)
    {
        if (hover) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(close ? QColor(0xE5, 0x48, 0x4D, 220)
                                   : QColor(255, 255, 255, 22));
            painter.drawRoundedRect(rect, 8, 8);
        }

        painter.setPen(QPen(close && hover ? QColor(255, 255, 255)
                                           : QColor(255, 255, 255, 180),
                            1.5, Qt::SolidLine, Qt::RoundCap));
        const QPointF center = rect.center();
        if (close) {
            painter.drawLine(center + QPointF(-4, -4), center + QPointF(4, 4));
            painter.drawLine(center + QPointF(4, -4), center + QPointF(-4, 4));
        } else {
            painter.drawLine(center + QPointF(-5, 0), center + QPointF(5, 0));
        }
    }

    SetupWindow* m_owner = nullptr;
    int m_hover = 0;
};

// ---------------------------------------------------------------------------
// 左侧品牌栏
// ---------------------------------------------------------------------------
class BrandSidebar : public QWidget {
public:
    explicit BrandSidebar(QWidget* parent = nullptr)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_NoSystemBackground);
        setFixedWidth(SidebarWidth);
    }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF bounds = rect();
        QPainterPath clip;
        const qreal radius = PanelRadius;
        clip.moveTo(bounds.right(), bounds.top());
        clip.lineTo(bounds.left() + radius, bounds.top());
        clip.arcTo(QRectF(bounds.left(), bounds.top(), radius * 2, radius * 2), 90, 90);
        clip.lineTo(bounds.left(), bounds.bottom() - radius);
        clip.arcTo(QRectF(bounds.left(), bounds.bottom() - radius * 2, radius * 2, radius * 2),
                   180, 90);
        clip.lineTo(bounds.right(), bounds.bottom());
        clip.closeSubpath();

        QLinearGradient gradient(bounds.topLeft(), bounds.bottomLeft());
        gradient.setColorAt(0.0, QColor(0x19, 0x1D, 0x29));
        gradient.setColorAt(1.0, QColor(0x0F, 0x11, 0x19));
        painter.setPen(Qt::NoPen);
        painter.setBrush(gradient);
        painter.drawPath(clip);

        painter.setPen(QPen(QColor(255, 255, 255, 16), 1.0));
        painter.drawLine(QPointF(bounds.width() - 0.5, 0),
                         QPointF(bounds.width() - 0.5, bounds.height()));

        BrandLogo::paint(painter, QRectF(40, 44, 84, 84), true, 0.35);

        painter.setPen(QColor(0xF0, 0xF3, 0xFA));
        painter.setFont(uiFont(20, QFont::Bold));
        painter.drawText(QRectF(40, 148, bounds.width() - 60, 32),
                         Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("矩阵播放器"));

        QFont letterFont = uiFont(10, QFont::DemiBold);
        letterFont.setLetterSpacing(QFont::AbsoluteSpacing, 2.2);
        painter.setFont(letterFont);
        painter.setPen(QColor(0x7C, 0x86, 0x9E));
        painter.drawText(QRectF(41, 180, bounds.width() - 60, 20),
                         Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("MATRIX PLAYER"));

        painter.setFont(uiFont(11));
        painter.setPen(QColor(0x5F, 0x6A, 0x82));
        painter.drawText(QRectF(41, 202, bounds.width() - 60, 18),
                         Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("版本 1.0.1"));

        painter.setPen(QPen(QColor(255, 255, 255, 14), 1.0));
        painter.drawLine(QPointF(40, 238), QPointF(bounds.width() - 40, 238));

        painter.setFont(uiFont(12));
        const QStringList features = {
            QStringLiteral("本地 4K · 硬件解码"),
            QStringLiteral("字幕 · 多音轨 · 动态壁纸"),
            QStringLiteral("自绘暗色界面"),
        };
        qreal y = 262;
        for (const QString& feature : features) {
            QLinearGradient dotGradient(40, y, 47, y + 7);
            dotGradient.setColorAt(0.0, QColor(0x7C, 0x5C, 0xFF));
            dotGradient.setColorAt(1.0, QColor(0x35, 0xCF, 0xFF));
            painter.setPen(Qt::NoPen);
            painter.setBrush(dotGradient);
            painter.drawEllipse(QRectF(40, y + 5, 7, 7));

            painter.setPen(QColor(0x98, 0xA2, 0xB8));
            painter.drawText(QRectF(58, y, bounds.width() - 78, 20),
                             Qt::AlignLeft | Qt::AlignVCenter, feature);
            y += 30;
        }

        painter.setFont(uiFont(10));
        painter.setPen(QColor(0x53, 0x5C, 0x72));
        painter.drawText(QRectF(40, bounds.height() - 42, bounds.width() - 60, 20),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         QStringLiteral("GPLv3 · 开源许可"));
    }
};

} // namespace

// ---------------------------------------------------------------------------
// SetupWindow
// ---------------------------------------------------------------------------

SetupWindow::SetupWindow(const QString& payloadExe, const QString& defaultDir, QWidget* parent)
    : QWidget(parent)
    , m_payloadExe(payloadExe)
{
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setWindowTitle(QStringLiteral("矩阵播放器 安装程序"));
    setFixedSize(960, 620);
    setMouseTracking(true);
    setObjectName(QStringLiteral("SetupWindow"));

    m_defaultDir = defaultDir;
    if (m_defaultDir.isEmpty()) {
        QString base = qEnvironmentVariable("ProgramW6432");
        if (base.isEmpty())
            base = qEnvironmentVariable("ProgramFiles");
        if (base.isEmpty())
            base = QStringLiteral("C:/Program Files");
        m_defaultDir = QDir::fromNativeSeparators(base) + QStringLiteral("/MatrixPlayer");
    }
    m_targetDir = QDir::cleanPath(m_defaultDir);

    buildUi();

    m_worker = new InstallWorker(m_payloadExe, this);
    connect(m_worker, &InstallWorker::launched, this, [this] {
        m_installDetail->setText(QStringLiteral("正在安装，请稍候…"));
    });
    connect(m_worker, &InstallWorker::denied, this, [this] {
        showInstallError(QStringLiteral("未获得管理员权限，无法写入系统目录。"
                                        "你可以改用当前用户目录安装，无需管理员授权。"),
                         true);
    });
    connect(m_worker, &InstallWorker::failed, this, [this](const QString& message) {
        showInstallError(message, false);
    });
    connect(m_worker, &InstallWorker::finished, this, &SetupWindow::onInstallFinished);

    m_fakeTimer = new QTimer(this);
    m_fakeTimer->setInterval(120);
    connect(m_fakeTimer, &QTimer::timeout, this, [this] {
        m_fakeValue = qMin(92, m_fakeValue + qMax(1, (92 - m_fakeValue) / 14));
        m_progress->setValue(m_fakeValue);
        m_installPercent->setText(QStringLiteral("%1%").arg(m_fakeValue));
    });

    m_detailTimer = new QTimer(this);
    m_detailTimer->setInterval(1600);
    connect(m_detailTimer, &QTimer::timeout, this, [this] {
        if (!m_installing)
            return;
        static const QStringList details = {
            QStringLiteral("正在复制运行库…"),
            QStringLiteral("正在写入程序文件…"),
            QStringLiteral("正在创建快捷方式…"),
            QStringLiteral("正在注册卸载信息…"),
        };
        m_detailIndex = (m_detailIndex + 1) % details.size();
        m_installDetail->setText(details.at(m_detailIndex));
    });
}

void SetupWindow::buildUi()
{
    m_shell = new QWidget(this);
    m_shell->setAttribute(Qt::WA_NoSystemBackground);

    auto* rootLayout = new QVBoxLayout(m_shell);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    auto* titleBar = new SetupTitleBar(this, m_shell);
    rootLayout->addWidget(titleBar);

    auto* body = new QHBoxLayout;
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(0);

    auto* sidebar = new BrandSidebar(m_shell);
    body->addWidget(sidebar);

    m_stack = new QStackedWidget(m_shell);
    m_stack->setStyleSheet(QStringLiteral("background:transparent;"));
    m_stack->addWidget(createMainPage());
    m_stack->addWidget(createProgressPage());
    m_stack->addWidget(createFinishPage());
    body->addWidget(m_stack, 1);

    rootLayout->addLayout(body, 1);
    m_stack->setCurrentIndex(PageMain);
}

QWidget* SetupWindow::createMainPage()
{
    auto* page = new QWidget;
    page->setAttribute(Qt::WA_NoSystemBackground);

    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(46, 42, 46, 30);
    layout->setSpacing(0);

    layout->addWidget(makeLabel(QStringLiteral("MATRIXPLAYER SETUP"),
                                QStringLiteral("color:#8C74FF;font-size:10px;"
                                               "font-weight:700;background:transparent;"),
                                page));
    layout->addSpacing(12);
    layout->addWidget(makeLabel(QStringLiteral("矩阵播放器"),
                                QStringLiteral("color:#F2F5FB;font-size:30px;"
                                               "font-weight:700;background:transparent;"),
                                page));
    layout->addSpacing(8);
    layout->addWidget(makeLabel(QStringLiteral("为本地观影打造的高性能播放器"),
                                QStringLiteral("color:#C6CDDE;font-size:15px;"
                                               "background:transparent;"),
                                page));
    layout->addSpacing(12);
    layout->addWidget(makeLabel(
        QStringLiteral("安装包已内置 Qt、FFmpeg、SDL2 等全部运行库，"
                       "安装完成后即可直接播放。"),
        QStringLiteral("color:#A7B0C4;font-size:13px;background:transparent;"), page, true));
    layout->addSpacing(30);

    layout->addWidget(makeFeatureRow(
        page, QStringLiteral("解码内核"),
        QStringLiteral("FFmpeg 全格式解码，D3D11VA 硬件加速，失败时自动回退软解。")));
    layout->addSpacing(16);
    layout->addWidget(makeFeatureRow(
        page, QStringLiteral("渲染与声音"),
        QStringLiteral("OpenGL 渲染视频画面，SDL2 输出音频，倍速下保持音画同步。")));
    layout->addSpacing(16);
    layout->addWidget(makeFeatureRow(
        page, QStringLiteral("完整体验"),
        QStringLiteral("字幕、多音轨、动态壁纸、截图录制与自绘暗色界面。")));

    layout->addStretch(1);

    auto* footer = new QHBoxLayout;
    footer->setContentsMargins(0, 0, 0, 0);
    footer->setSpacing(10);
    footer->addWidget(makeLabel(
        QStringLiteral("版本 1.0.1 · 安装后约占用 %1 MB").arg(InstalledSizeMb),
        QStringLiteral("color:#5F6A82;font-size:11px;background:transparent;"), page));
    footer->addStretch(1);

    auto* closeButton = new FlatButton(QStringLiteral("关闭"), FlatButton::Role::Ghost, page);
    auto* installButton = new FlatButton(QStringLiteral("安装"), FlatButton::Role::Primary, page);
    footer->addWidget(closeButton);
    footer->addWidget(installButton);
    layout->addLayout(footer);

    connect(closeButton, &QAbstractButton::clicked, this, &SetupWindow::requestClose);
    connect(installButton, &QAbstractButton::clicked, this, &SetupWindow::startInstall);
    return page;
}

QWidget* SetupWindow::createProgressPage()
{
    auto* page = new QWidget;
    page->setAttribute(Qt::WA_NoSystemBackground);

    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(46, 42, 46, 30);
    layout->setSpacing(0);

    m_installTitle = makeLabel(QStringLiteral("正在安装矩阵播放器"),
                               QStringLiteral("color:#F2F5FB;font-size:24px;"
                                              "font-weight:700;background:transparent;"),
                               page);
    layout->addWidget(m_installTitle);
    layout->addSpacing(10);
    m_installDetail = makeLabel(QStringLiteral("正在请求必要的权限…"),
                                QStringLiteral("color:#8E98AE;font-size:13px;"
                                               "background:transparent;"),
                                page, true);
    layout->addWidget(m_installDetail);
    layout->addStretch(1);

    m_progress = new ProgressStrip(page);
    layout->addWidget(m_progress);
    layout->addSpacing(10);

    m_installPercent = makeLabel(QStringLiteral("0%"),
                                 QStringLiteral("color:#A7B0C4;font-size:12px;"
                                                "background:transparent;"),
                                 page);
    m_installPercent->setAlignment(Qt::AlignRight);
    layout->addWidget(m_installPercent);
    layout->addSpacing(14);

    m_installError = makeLabel(QString(), QStringLiteral("color:#FF8A9A;font-size:12px;"
                                                         "background:transparent;"),
                               page, true);
    m_installError->hide();
    layout->addWidget(m_installError);
    layout->addSpacing(8);

    auto* actions = new QHBoxLayout;
    actions->setContentsMargins(0, 0, 0, 0);
    actions->setSpacing(10);
    m_retryButton = new FlatButton(QStringLiteral("重试"), FlatButton::Role::Ghost, page);
    m_userDirButton =
        new FlatButton(QStringLiteral("安装到当前用户目录"), FlatButton::Role::Primary, page);
    m_retryButton->hide();
    m_userDirButton->hide();
    actions->addWidget(m_retryButton);
    actions->addWidget(m_userDirButton);
    actions->addStretch(1);
    layout->addLayout(actions);

    layout->addStretch(1);
    layout->addWidget(makeLabel(QStringLiteral("安装过程中请勿关闭窗口。"),
                                QStringLiteral("color:#5F6A82;font-size:11px;"
                                               "background:transparent;"),
                                page));

    connect(m_retryButton, &QAbstractButton::clicked, this, &SetupWindow::retryInstall);
    connect(m_userDirButton, &QAbstractButton::clicked, this, &SetupWindow::installToUserDir);
    return page;
}

QWidget* SetupWindow::createFinishPage()
{
    auto* page = new QWidget;
    page->setAttribute(Qt::WA_NoSystemBackground);

    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(46, 42, 46, 30);
    layout->setSpacing(0);

    auto* check = new QLabel(QStringLiteral("✓"), page);
    check->setFixedSize(58, 58);
    check->setAlignment(Qt::AlignCenter);
    check->setStyleSheet(QStringLiteral(
        "background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #9B7BFF,stop:1 #35CFFF);"
        "border-radius:29px;color:#FFFFFF;font-size:30px;font-weight:700;"));
    layout->addWidget(check);
    layout->addSpacing(22);

    layout->addWidget(makeLabel(QStringLiteral("安装完成"),
                                QStringLiteral("color:#F2F5FB;font-size:26px;"
                                               "font-weight:700;background:transparent;"),
                                page));
    layout->addSpacing(10);
    layout->addWidget(makeLabel(QStringLiteral("矩阵播放器已成功安装到："),
                                QStringLiteral("color:#A7B0C4;font-size:13px;"
                                               "background:transparent;"),
                                page));
    layout->addSpacing(6);

    m_finishPath = makeLabel(QString(), QStringLiteral("color:#BFD0FF;font-size:12px;"
                                                       "background:transparent;"),
                             page, true);
    m_finishPath->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_finishPath);
    layout->addSpacing(10);
    layout->addWidget(makeLabel(
        QStringLiteral("你可以立即启动播放器，也可以稍后从桌面快捷方式打开。"),
        QStringLiteral("color:#7C869E;font-size:12px;background:transparent;"), page, true));
    layout->addStretch(1);

    auto* footer = new QHBoxLayout;
    footer->setContentsMargins(0, 0, 0, 0);
    footer->setSpacing(10);
    auto* closeButton = new FlatButton(QStringLiteral("关闭"), FlatButton::Role::Ghost, page);
    auto* launchButton = new FlatButton(QStringLiteral("立即启动"), FlatButton::Role::Primary,
                                        page);
    footer->addStretch(1);
    footer->addWidget(closeButton);
    footer->addWidget(launchButton);
    layout->addLayout(footer);

    connect(closeButton, &QAbstractButton::clicked, this, &QWidget::close);
    connect(launchButton, &QAbstractButton::clicked, this, &SetupWindow::launchInstalledApp);
    return page;
}

void SetupWindow::goTo(Page page)
{
    m_stack->setCurrentIndex(page);
    if (page == PageFinish)
        m_finishPath->setText(QDir::toNativeSeparators(m_targetDir));
}

void SetupWindow::startInstallNow()
{
    startInstall();
}

void SetupWindow::startInstall()
{
    m_installing = true;
    m_fakeValue = 0;
    m_detailIndex = 0;

    m_progress->setIndeterminate(true);
    m_progress->setValue(0);
    m_installPercent->setText(QStringLiteral("0%"));
    m_installTitle->setText(QStringLiteral("正在安装矩阵播放器"));
    m_installDetail->setText(QStringLiteral("正在请求必要的权限…"));
    m_installError->hide();
    m_retryButton->hide();
    m_userDirButton->hide();

    goTo(PageProgress);
    m_fakeTimer->start();
    m_detailTimer->start();

    QTimer::singleShot(120, this, [this] { beginInstall(m_targetDir); });
}

void SetupWindow::beginInstall(const QString& dir)
{
    const bool elevate = needsElevation(dir);
    m_installDetail->setText(elevate ? QStringLiteral("正在等待管理员授权…")
                                     : QStringLiteral("正在安装，请稍候…"));
    if (elevate)
        m_worker->installElevated(dir);
    else
        m_worker->installLocal(dir);
}

void SetupWindow::retryInstall()
{
    m_installing = true;
    m_fakeValue = 0;
    m_installTitle->setText(QStringLiteral("正在安装矩阵播放器"));
    m_installDetail->setText(QStringLiteral("正在重试…"));
    m_installError->hide();
    m_retryButton->hide();
    m_userDirButton->hide();
    m_progress->setIndeterminate(true);
    m_progress->setValue(0);
    m_installPercent->setText(QStringLiteral("0%"));
    m_fakeTimer->start();
    m_detailTimer->start();
    QTimer::singleShot(120, this, [this] { beginInstall(m_targetDir); });
}

void SetupWindow::installToUserDir()
{
    QString base = qEnvironmentVariable("LOCALAPPDATA");
    if (base.isEmpty())
        base = QDir::homePath() + QStringLiteral("/AppData/Local");
    m_targetDir =
        QDir::cleanPath(QDir::fromNativeSeparators(base) + QStringLiteral("/MatrixPlayer"));

    m_installing = true;
    m_fakeValue = 0;
    m_installTitle->setText(QStringLiteral("正在安装矩阵播放器"));
    m_installDetail->setText(QStringLiteral("正在安装到当前用户目录…"));
    m_installError->hide();
    m_retryButton->hide();
    m_userDirButton->hide();
    m_progress->setIndeterminate(true);
    m_progress->setValue(0);
    m_installPercent->setText(QStringLiteral("0%"));
    m_fakeTimer->start();
    m_detailTimer->start();
    QTimer::singleShot(120, this, [this] { beginInstall(m_targetDir); });
}

void SetupWindow::showInstallError(const QString& message, bool allowFallback)
{
    m_installing = false;
    m_fakeTimer->stop();
    m_detailTimer->stop();

    m_progress->setIndeterminate(false);
    m_installTitle->setText(QStringLiteral("安装未完成"));
    m_installDetail->setText(QStringLiteral("请查看下面的提示后重试。"));
    m_installError->setText(message);
    m_installError->show();
    m_retryButton->setVisible(!allowFallback);
    m_userDirButton->setVisible(allowFallback);
}

void SetupWindow::onInstallFinished(int exitCode)
{
    if (!m_installing)
        return;

    if (exitCode == 0) {
        m_installing = false;
        m_fakeTimer->stop();
        m_detailTimer->stop();

        m_progress->setIndeterminate(false);
        m_progress->setValue(100);
        m_installPercent->setText(QStringLiteral("100%"));
        m_installTitle->setText(QStringLiteral("安装完成"));
        m_installDetail->setText(QStringLiteral("正在收尾…"));
        QTimer::singleShot(600, this, [this] {
            m_finishPath->setText(QDir::toNativeSeparators(m_targetDir));
            goTo(PageFinish);
        });
    } else {
        showInstallError(QStringLiteral("安装程序返回错误码 %1，请重试。").arg(exitCode),
                         false);
    }
}

void SetupWindow::launchInstalledApp()
{
    const QString exe = m_targetDir + QStringLiteral("/MatrixPlayer.exe");
    if (QFileInfo::exists(exe))
        QProcess::startDetached(exe, QStringList());
    close();
}

void SetupWindow::requestClose()
{
    if (m_installing)
        return;
    close();
}

void SetupWindow::showPreviewPage(const QString& page, const QString& dir)
{
    const QString key = page.trimmed().toLower();
    if (key.isEmpty() || key == QStringLiteral("main") || key == QStringLiteral("welcome")) {
        goTo(PageMain);
        return;
    }

    if (!dir.isEmpty())
        m_targetDir = QDir::cleanPath(QDir::fromNativeSeparators(dir));

    if (key == QStringLiteral("progress")) {
        goTo(PageProgress);
        m_progress->setIndeterminate(false);
        m_progress->setValue(62);
        m_installPercent->setText(QStringLiteral("62%"));
        m_installTitle->setText(QStringLiteral("正在安装矩阵播放器"));
        m_installDetail->setText(QStringLiteral("正在复制运行库与程序文件…"));
        m_installError->hide();
        m_retryButton->hide();
        m_userDirButton->hide();
        return;
    }

    if (key == QStringLiteral("finish")) {
        goTo(PageFinish);
    }
}

void SetupWindow::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF panel = panelRectFor(rect());

    painter.setPen(Qt::NoPen);
    for (int i = 12; i >= 1; --i) {
        painter.setBrush(QColor(0, 0, 0, 7));
        painter.drawRoundedRect(panel.adjusted(-i, -i + 3, i, i + 4),
                                PanelRadius + i, PanelRadius + i);
    }

    QLinearGradient gradient(panel.topLeft(), panel.bottomLeft());
    gradient.setColorAt(0.0, QColor(0x16, 0x19, 0x24));
    gradient.setColorAt(1.0, QColor(0x0E, 0x10, 0x17));
    painter.setBrush(gradient);
    painter.drawRoundedRect(panel, PanelRadius, PanelRadius);

    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(255, 255, 255, 24), 1.0));
    painter.drawRoundedRect(panel.adjusted(0.5, 0.5, -0.5, -0.5), PanelRadius, PanelRadius);
}

void SetupWindow::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (m_shell)
        m_shell->setGeometry(panelRectFor(rect()));
}
