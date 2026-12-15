#include "ui/TitleBar.h"

#include "ui/BrandLogo.h"
#include "ui/IconButton.h"
#include "ui/Theme.h"

#include <QFontMetrics>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QWindow>

#include <algorithm>

TitleBar::TitleBar(QWidget* parent)
    : QFrame(parent)
{
    setFixedHeight(52);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setMouseTracking(true);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(20, 0, 10, 0);
    layout->setSpacing(8);

    auto* brand = new QWidget(this);
    brand->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    auto* brandLayout = new QHBoxLayout(brand);
    brandLayout->setContentsMargins(0, 0, 0, 0);
    brandLayout->setSpacing(9);

    auto* mark = new QLabel(brand);
    mark->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    mark->setFixedSize(24, 24);
    QPixmap markPixmap = BrandLogo::pixmap(48, false);
    markPixmap.setDevicePixelRatio(2.0);
    mark->setPixmap(markPixmap);
    mark->setScaledContents(false);
    auto* brandLabel = new QLabel(QStringLiteral("MATRIX PLAYER"), brand);
    brandLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    brandLabel->setStyleSheet(QStringLiteral(
        "color: rgba(235,239,248,215); font-size: 11px; font-weight: 700;"
        "letter-spacing: 2px;"));
    brandLayout->addWidget(mark);
    brandLayout->addWidget(brandLabel);

    auto* versionLabel =
        new QLabel(QStringLiteral("v%1").arg(QCoreApplication::applicationVersion()), brand);
    versionLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    versionLabel->setStyleSheet(
        QStringLiteral("color: rgba(190,197,214,120); font-size: 10px; font-weight: 600;"));
    brandLayout->addWidget(versionLabel);

    layout->addWidget(brand);
    layout->addStretch(1);

    m_titleLabel = new QLabel(this);
    m_titleLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_titleLabel->setAlignment(Qt::AlignCenter);
    m_titleLabel->setStyleSheet(QStringLiteral("color: rgba(220,225,238,180); font-size: 12px;"));
    m_titleLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_titleLabel->setMinimumWidth(80);
    layout->addWidget(m_titleLabel, 2);
    layout->addStretch(1);

    m_miniButton = new IconButton(IconButton::Icon::Mini, this);
    m_miniButton->setIconSize(13);
    m_miniButton->setCheckable(true);
    m_miniButton->setToolTip(QStringLiteral("无边框模式 (Ctrl+Shift+M)"));
    m_minimizeButton = new IconButton(IconButton::Icon::Minimize, this);
    m_minimizeButton->setIconSize(14);
    m_minimizeButton->setToolTip(QStringLiteral("最小化"));
    m_maximizeButton = new IconButton(IconButton::Icon::Maximize, this);
    m_maximizeButton->setIconSize(13);
    m_maximizeButton->setToolTip(QStringLiteral("最大化"));
    m_closeButton = new IconButton(IconButton::Icon::Close, this);
    m_closeButton->setIconSize(13);
    m_closeButton->setToolTip(QStringLiteral("关闭"));

    layout->addWidget(m_miniButton);
    layout->addWidget(m_minimizeButton);
    layout->addWidget(m_maximizeButton);
    layout->addWidget(m_closeButton);

    connect(m_miniButton, &QAbstractButton::clicked, this, &TitleBar::miniClicked);
    connect(m_minimizeButton, &QAbstractButton::clicked, this, &TitleBar::minimizeClicked);
    connect(m_maximizeButton, &QAbstractButton::clicked, this, &TitleBar::maximizeToggle);
    connect(m_closeButton, &QAbstractButton::clicked, this, &TitleBar::closeClicked);
}

void TitleBar::setTitle(const QString& title)
{
    m_fullTitle = title;
    updateElidedTitle();
}

void TitleBar::setMaximized(bool maximized)
{
    m_maximizeButton->setIconType(maximized ? IconButton::Icon::Restore
                                            : IconButton::Icon::Maximize);
    m_maximizeButton->setToolTip(maximized ? QStringLiteral("还原") : QStringLiteral("最大化"));
}

void TitleBar::setMiniMode(bool mini)
{
    m_miniMode = mini;
    m_miniButton->setChecked(mini);
    m_miniButton->setToolTip(mini ? QStringLiteral("退出无边框模式 (Ctrl+Shift+M)")
                                  : QStringLiteral("无边框模式 (Ctrl+Shift+M)"));
}

void TitleBar::updateElidedTitle()
{
    if (!m_titleLabel)
        return;
    const QFontMetrics metrics(m_titleLabel->font());
    const int available = std::max(60, m_titleLabel->width() - 8);
    m_titleLabel->setText(metrics.elidedText(m_fullTitle, Qt::ElideMiddle, available));
}

void TitleBar::resizeEvent(QResizeEvent* event)
{
    QFrame::resizeEvent(event);
    updateElidedTitle();
}

void TitleBar::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    QLinearGradient gradient(0, 0, 0, height());
    if (m_miniMode) {
        // 迷你模式标题栏是浮在画面上的半透明层：更淡更透明，
        // 让视频透出来，logo 与窗口按钮仍清晰可见。
        gradient.setColorAt(0.0, QColor(5, 6, 10, 90));
        gradient.setColorAt(0.7, QColor(5, 6, 10, 34));
        gradient.setColorAt(1.0, QColor(5, 6, 10, 0));
    } else {
        gradient.setColorAt(0.0, QColor(5, 6, 10, 205));
        gradient.setColorAt(0.72, QColor(5, 6, 10, 110));
        gradient.setColorAt(1.0, QColor(5, 6, 10, 0));
    }
    painter.fillRect(rect(), gradient);
}

void TitleBar::mousePressEvent(QMouseEvent* event)
{
    // 拖动由 MainWindow 统一处理（手动拖动兜底），这里不拦截鼠标事件，
    // 否则 startSystemMove 失败时会导致窗口完全拖不动。
    QFrame::mousePressEvent(event);
}

void TitleBar::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        emit maximizeToggle();
        event->accept();
        return;
    }
    QFrame::mouseDoubleClickEvent(event);
}
