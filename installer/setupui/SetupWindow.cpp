#include "SetupWindow.h"

#include "InstallWorker.h"
#include "Widgets.h"
#include "ui/BrandLogo.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QProcess>
#include <QRectF>
#include <QStackedWidget>
#include <QStringList>
#include <QTimer>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <QWindow>

namespace {

constexpr int Shadow = 28;
constexpr int PanelRadius = 16;
constexpr int TitleHeight = 52;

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

// 品牌 Logo，复用应用内同一套矢量绘制。
class LogoBadge : public QWidget {
public:
    explicit LogoBadge(QWidget* parent = nullptr)
        : QWidget(parent)
    {
        setFixedSize(56, 56);
        setAttribute(Qt::WA_NoSystemBackground);
    }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        BrandLogo::paint(painter, QRectF(rect()), true, 0.35);
    }
};

// 自动轮播的功能介绍卡片，交叉淡入淡出切换。
class FeatureCarousel : public QWidget {
public:
    explicit FeatureCarousel(QWidget* parent = nullptr)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_NoSystemBackground);
        setFixedHeight(78);

        m_timer = new QTimer(this);
        m_timer->setInterval(4200);
        connect(m_timer, &QTimer::timeout, this, &FeatureCarousel::advance);
        m_timer->start();

        m_animation = new QVariantAnimation(this);
        m_animation->setDuration(450);
        m_animation->setStartValue(0.0);
        m_animation->setEndValue(1.0);
        m_animation->setEasingCurve(QEasingCurve::InOutQuad);
        connect(m_animation, &QVariantAnimation::valueChanged, this,
                [this](const QVariant& value) {
                    m_fade = value.toReal();
                    update();
                });
        connect(m_animation, &QVariantAnimation::finished, this, [this] {
            m_index = m_next;
            m_fade = 0.0;
            update();
        });
    }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF card = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);

        if (m_fade <= 0.01) {
            paintSlide(painter, m_index, 1.0);
        } else {
            paintSlide(painter, m_index, 1.0 - m_fade);
            paintSlide(painter, m_next, m_fade);
        }
        paintDots(painter, card);
    }

private:
    static int slideCount() { return 3; }

    static QString slideTitle(int index)
    {
        static const QStringList titles = {
            QStringLiteral("硬件解码 · 流畅 4K"),
            QStringLiteral("字幕与多音轨"),
            QStringLiteral("动态壁纸 · 倍速播放"),
        };
        return titles.at(index % titles.size());
    }

    static QString slideDescription(int index)
    {
        static const QStringList descriptions = {
            QStringLiteral("全格式解码，D3D11VA 硬件加速，性能不足时自动回退软解。"),
            QStringLiteral("SRT / ASS 字幕样式可调，MKV 多音轨自由切换。"),
            QStringLiteral("支持设为动态壁纸，0.25×–4× 倍速保持音画同步，截图保存 PNG。"),
        };
        return descriptions.at(index % descriptions.size());
    }

    void advance()
    {
        if (m_animation->state() == QAbstractAnimation::Running)
            return;
        m_next = (m_index + 1) % slideCount();
        m_animation->start();
    }

    void paintSlide(QPainter& painter, int index, qreal opacity)
    {
        painter.save();
        painter.setOpacity(opacity);

        QLinearGradient dotGradient(20, 15, 26, 21);
        dotGradient.setColorAt(0.0, QColor(0x9B, 0x7B, 0xFF));
        dotGradient.setColorAt(1.0, QColor(0x35, 0xCF, 0xFF));
        painter.setPen(Qt::NoPen);
        painter.setBrush(dotGradient);
        painter.drawEllipse(QRectF(20, 15, 6, 6));

        painter.setFont(uiFont(13, QFont::DemiBold));
        painter.setPen(QColor(0xE8, 0xEC, 0xF7));
        painter.drawText(QRectF(34, 10, width() - 54, 20),
                         Qt::AlignLeft | Qt::AlignVCenter, slideTitle(index));

        painter.setFont(uiFont(11));
        painter.setPen(QColor(0x8E, 0x98, 0xAE));
        painter.drawText(QRectF(34, 31, width() - 54, 22),
                         Qt::AlignLeft | Qt::AlignTop, slideDescription(index));
        painter.restore();
    }

    void paintDots(QPainter& painter, const QRectF& card)
    {
        const int active = m_fade > 0.5 ? m_next : m_index;
        const qreal y = card.bottom() - 11.0;
        const qreal dotSize = 5.0;
        const qreal gap = 8.0;
        const qreal activeWidth = 14.0;
        const qreal total =
            activeWidth + (slideCount() - 1) * dotSize + (slideCount() - 1) * gap;
        qreal x = card.center().x() - total / 2.0;

        painter.setPen(Qt::NoPen);
        for (int i = 0; i < slideCount(); ++i) {
            if (i == active) {
                QLinearGradient gradient(x, y, x + activeWidth, y);
                gradient.setColorAt(0.0, QColor(0x9B, 0x7B, 0xFF));
                gradient.setColorAt(1.0, QColor(0x35, 0xCF, 0xFF));
                painter.setBrush(gradient);
                painter.drawRoundedRect(QRectF(x, y, activeWidth, dotSize),
                                        dotSize / 2, dotSize / 2);
                x += activeWidth + gap;
            } else {
                painter.setBrush(QColor(255, 255, 255, 46));
                painter.drawEllipse(QRectF(x, y, dotSize, dotSize));
                x += dotSize + gap;
            }
        }
    }

    int m_index = 0;
    int m_next = 0;
    qreal m_fade = 0.0;
    QTimer* m_timer = nullptr;
    QVariantAnimation* m_animation = nullptr;
};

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
    setFixedSize(680, 520);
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
        m_status->setText(QStringLiteral("正在安装，请稍候…"));
    });
    connect(m_worker, &InstallWorker::denied, this, [this] {
        showInstallError(QStringLiteral("未获得管理员权限，无法写入该目录。"
                                        "请选择其他目录后重试。"));
    });
    connect(m_worker, &InstallWorker::failed, this, [this](const QString& message) {
        showInstallError(message);
    });
    connect(m_worker, &InstallWorker::cancelled, this, [this] {
        if (!m_installing)
            return;
        m_installing = false;
        setBusy(false);
        m_error->setText(QStringLiteral("已取消安装。"));
        m_error->show();
    });
    connect(m_worker, &InstallWorker::finished, this, &SetupWindow::onInstallFinished);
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

    m_stack = new QStackedWidget(m_shell);
    m_stack->setStyleSheet(QStringLiteral("background:transparent;"));

    auto* page = new QWidget(m_stack);
    page->setAttribute(Qt::WA_NoSystemBackground);

    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(46, 26, 46, 20);
    layout->setSpacing(0);

    // 内容包在弹性容器里：空闲时接近撑满页面、按钮区贴底；
    // 安装过程中隐藏项收起后，剩余内容自动垂直居中。
    layout->addStretch(1);

    auto* content = new QWidget(page);
    content->setAttribute(Qt::WA_NoSystemBackground);
    auto* contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);

    auto* header = new QWidget(content);
    header->setAttribute(Qt::WA_NoSystemBackground);
    auto* headerLayout = new QVBoxLayout(header);
    headerLayout->setContentsMargins(0, 0, 0, 0);
    headerLayout->setSpacing(0);

    headerLayout->addWidget(new LogoBadge(header), 0, Qt::AlignHCenter);
    headerLayout->addSpacing(10);

    auto* title = makeLabel(QStringLiteral("矩阵播放器"),
                            QStringLiteral("color:#F2F5FB;font-size:24px;"
                                           "font-weight:700;background:transparent;"),
                            header);
    title->setAlignment(Qt::AlignHCenter);
    headerLayout->addWidget(title);
    headerLayout->addSpacing(5);

    auto* intro = makeLabel(
        QStringLiteral("为本地观影打造的高性能播放器，安装完成后即可直接播放。"),
        QStringLiteral("color:#8E98AE;font-size:12px;background:transparent;"), header, true);
    intro->setAlignment(Qt::AlignHCenter);
    headerLayout->addWidget(intro);
    headerLayout->addSpacing(14);

    contentLayout->addWidget(header);

    m_carousel = new FeatureCarousel(content);
    contentLayout->addWidget(m_carousel);
    contentLayout->addSpacing(14);

    m_selector = new QWidget(content);
    m_selector->setAttribute(Qt::WA_NoSystemBackground);
    auto* selectorLayout = new QHBoxLayout(m_selector);
    selectorLayout->setContentsMargins(0, 0, 0, 0);
    selectorLayout->setSpacing(10);

    auto* dirLabel = makeLabel(QStringLiteral("安装目录"),
                               QStringLiteral("color:#A7B0C4;font-size:12px;"
                                              "font-weight:600;background:transparent;"),
                               m_selector);

    m_dirEdit = new QLineEdit(QDir::toNativeSeparators(m_targetDir), m_selector);
    m_dirEdit->setFixedHeight(40);
    m_dirEdit->setStyleSheet(QStringLiteral(
        "QLineEdit{background:#1B1F2D;border:1px solid rgba(255,255,255,24);"
        "border-radius:10px;padding:0 14px;color:#E4E9F4;font-size:13px;"
        "selection-background-color:#7C5CFF;}"
        "QLineEdit:focus{border:1px solid #7C5CFF;}"));
    m_browseButton = new FlatButton(QStringLiteral("浏览…"), FlatButton::Role::Ghost, m_selector);

    selectorLayout->addWidget(dirLabel);
    selectorLayout->addWidget(m_dirEdit, 1);
    selectorLayout->addWidget(m_browseButton);
    contentLayout->addWidget(m_selector);

    contentLayout->addSpacing(6);
    m_assocCheck = new CheckRow(
        QStringLiteral("关联常见视频格式（mp4 / mkv / avi 等），双击即可播放"), content);
    m_assocCheck->setChecked(true);
    contentLayout->addWidget(m_assocCheck, 0, Qt::AlignHCenter);

    contentLayout->addSpacing(8);
    m_error = makeLabel(QString(), QStringLiteral("color:#FF8A9A;font-size:12px;"
                                                  "background:transparent;"),
                        content, true);
    m_error->setAlignment(Qt::AlignHCenter);
    m_error->hide();
    contentLayout->addWidget(m_error);

    m_progress = new ProgressStrip(content);
    m_progress->hide();
    contentLayout->addWidget(m_progress);
    contentLayout->addSpacing(10);

    m_status = makeLabel(QStringLiteral("正在安装，请稍候…"),
                         QStringLiteral("color:#8E98AE;font-size:12px;"
                                        "background:transparent;"),
                         content);
    m_status->setAlignment(Qt::AlignHCenter);
    m_status->hide();
    contentLayout->addWidget(m_status);

    layout->addWidget(content);

    // 按钮区固定在面板底部：「取消安装」不随内容收起而上浮。
    layout->addStretch(1);

    auto* footer = new QHBoxLayout;
    footer->setContentsMargins(0, 0, 0, 0);
    footer->setSpacing(10);
    footer->addStretch(1);
    m_installButton = new FlatButton(QStringLiteral("立即安装"), FlatButton::Role::Primary, page);
    m_cancelButton = new FlatButton(QStringLiteral("取消安装"), FlatButton::Role::Ghost, page);
    m_cancelButton->hide();
    footer->addWidget(m_cancelButton);
    footer->addWidget(m_installButton);
    footer->addStretch(1);
    layout->addLayout(footer);

    m_stack->addWidget(page);
    m_stack->addWidget(createSuccessPage());
    rootLayout->addWidget(m_stack, 1);

    connect(m_browseButton, &QAbstractButton::clicked, this, &SetupWindow::browseDirectory);
    connect(m_cancelButton, &QAbstractButton::clicked, this, &SetupWindow::cancelInstall);
    connect(m_installButton, &QAbstractButton::clicked, this, &SetupWindow::onPrimaryAction);
}

QWidget* SetupWindow::createSuccessPage()
{
    auto* page = new QWidget;
    page->setAttribute(Qt::WA_NoSystemBackground);

    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(46, 26, 46, 20);
    layout->setSpacing(0);

    layout->addStretch(1);

    auto* check = new QLabel(QStringLiteral("✓"), page);
    check->setFixedSize(84, 84);
    check->setAlignment(Qt::AlignCenter);
    check->setStyleSheet(QStringLiteral(
        "background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #4ADE80,stop:1 #16A34A);"
        "border-radius:42px;color:#FFFFFF;font-size:42px;font-weight:700;"));
    layout->addWidget(check, 0, Qt::AlignHCenter);

    layout->addSpacing(18);

    auto* doneLabel = makeLabel(QStringLiteral("恭喜你，安装完成"),
                                QStringLiteral("color:#F2F5FB;font-size:20px;"
                                               "font-weight:700;background:transparent;"),
                                page);
    doneLabel->setAlignment(Qt::AlignHCenter);
    layout->addWidget(doneLabel);

    layout->addSpacing(16);

    auto* launchCheck = new CheckRow(QStringLiteral("立即启动"), page);
    layout->addWidget(launchCheck, 0, Qt::AlignHCenter);

    // 上方留白小于下方，成功内容整体上移一档，「完成」按钮仍在底部。
    layout->addStretch(2);

    auto* footer = new QHBoxLayout;
    footer->setContentsMargins(0, 0, 0, 0);
    footer->setSpacing(10);
    footer->addStretch(1);
    auto* doneButton = new FlatButton(QStringLiteral("完成"), FlatButton::Role::Primary, page);
    footer->addWidget(doneButton);
    footer->addStretch(1);
    layout->addLayout(footer);
    layout->addSpacing(24);

    connect(doneButton, &QAbstractButton::clicked, this, [this, launchCheck] {
        if (launchCheck->isChecked())
            launchInstalledApp();
        close();
    });
    return page;
}

void SetupWindow::browseDirectory()
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, QStringLiteral("选择安装目录"),
        QDir::fromNativeSeparators(m_dirEdit->text().trimmed()),
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (!dir.isEmpty())
        m_dirEdit->setText(QDir::toNativeSeparators(QDir::cleanPath(dir)));
}

void SetupWindow::startInstallNow()
{
    startInstall();
}

void SetupWindow::startInstall()
{
    if (m_installing || m_completed)
        return;

    QString dir = m_dirEdit->text().trimmed();
    if (dir.isEmpty())
        dir = m_defaultDir;
    m_targetDir = QDir::cleanPath(QDir::fromNativeSeparators(dir));

    m_installing = true;
    setBusy(true);
    beginInstall(m_assocCheck && m_assocCheck->isChecked());
}

void SetupWindow::beginInstall(bool associateVideo)
{
    if (needsElevation(m_targetDir))
        m_worker->installElevated(m_targetDir, associateVideo);
    else
        m_worker->installLocal(m_targetDir, associateVideo);
}

void SetupWindow::cancelInstall()
{
    if (!m_installing)
        return;
    m_status->setText(QStringLiteral("正在取消安装…"));
    m_cancelButton->setEnabled(false);
    m_worker->cancel();
}

void SetupWindow::onPrimaryAction()
{
    if (m_completed) {
        close();
        return;
    }
    startInstall();
}

void SetupWindow::setBusy(bool busy)
{
    m_carousel->setVisible(!busy);
    m_selector->setVisible(!busy);
    if (m_assocCheck)
        m_assocCheck->setVisible(!busy);
    m_error->hide();
    m_progress->setVisible(busy);
    m_status->setVisible(busy);
    m_installButton->setVisible(!busy);
    m_installButton->setEnabled(!busy);
    m_cancelButton->setVisible(busy);
    m_cancelButton->setEnabled(busy);
    if (busy) {
        m_progress->setIndeterminate(true);
        m_status->setText(QStringLiteral("正在请求必要的权限…"));
    }
}

void SetupWindow::showInstallError(const QString& message)
{
    m_installing = false;
    setBusy(false);
    m_error->setText(message);
    m_error->show();
}

void SetupWindow::showInstallSuccess()
{
    m_installing = false;
    m_completed = true;
    m_error->hide();
    m_stack->setCurrentIndex(1);
}

void SetupWindow::launchInstalledApp()
{
    const QString exe = m_targetDir + QStringLiteral("/MatrixPlayer.exe");
    if (QFileInfo::exists(exe))
        QProcess::startDetached(exe, QStringList());
}

void SetupWindow::onInstallFinished(int exitCode)
{
    if (!m_installing)
        return;

    if (exitCode == 0)
        showInstallSuccess();
    else
        showInstallError(QStringLiteral("安装程序返回错误码 %1，请重试。").arg(exitCode));
}

void SetupWindow::requestClose()
{
    if (m_installing)
        return;
    close();
}

void SetupWindow::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF panel = panelRectFor(rect());

    // 多层低透明度外扩，模拟从窗口边缘向外逐渐消散的柔和阴影。
    painter.setPen(Qt::NoPen);
    constexpr int layers = 24;
    for (int i = layers; i >= 1; --i) {
        const qreal falloff = 1.0 - static_cast<qreal>(i) / layers;
        const int alpha = qMax(1, qRound(7.0 * falloff * falloff));
        painter.setBrush(QColor(0, 0, 0, alpha));
        painter.drawRoundedRect(panel.adjusted(-i, -i + 3, i, i + 3),
                                PanelRadius + i, PanelRadius + i);
    }

    QLinearGradient gradient(panel.topLeft(), panel.bottomLeft());
    gradient.setColorAt(0.0, QColor(0x16, 0x19, 0x24));
    gradient.setColorAt(1.0, QColor(0x0E, 0x10, 0x17));
    painter.setBrush(gradient);
    painter.drawRoundedRect(panel, PanelRadius, PanelRadius);
}

void SetupWindow::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (m_shell)
        m_shell->setGeometry(panelRectFor(rect()));
}
