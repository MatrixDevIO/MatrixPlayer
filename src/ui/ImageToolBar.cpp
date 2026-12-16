#include "ui/ImageToolBar.h"

#include "ui/IconButton.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>

namespace {
constexpr int kToolBarHeight = 46;

QFrame* makeSeparator(QWidget* parent)
{
    auto* line = new QFrame(parent);
    line->setFixedSize(1, 22);
    line->setStyleSheet(QStringLiteral("background: rgba(255, 255, 255, 28); border: none;"));
    return line;
}
} // namespace

ImageToolBar::ImageToolBar(QWidget* parent)
    : QFrame(parent)
{
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFixedHeight(kToolBarHeight);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(10, 5, 10, 5);
    layout->setSpacing(2);

    const auto makeButton = [this](IconButton::Icon icon, const QString& tooltip,
                                   int iconSize) {
        auto* button = new IconButton(icon, this);
        button->setIconSize(iconSize);
        button->setFixedSize(34, 34);
        button->setToolTip(tooltip);
        return button;
    };

    m_previousButton = makeButton(IconButton::Icon::Previous, QStringLiteral("上一张 (←)"), 16);
    m_nextButton = makeButton(IconButton::Icon::Next, QStringLiteral("下一张 (→)"), 16);
    m_zoomOutButton = makeButton(IconButton::Icon::ZoomOut,
                                 QStringLiteral("缩小 (滚轮向下 / -)"), 17);
    m_zoomInButton = makeButton(IconButton::Icon::ZoomIn,
                                QStringLiteral("放大 (滚轮向上 / +)"), 17);
    m_fitButton = makeButton(IconButton::Icon::Fit, QStringLiteral("适应窗口 (0)"), 17);
    m_actualButton = makeButton(IconButton::Icon::ActualSize, QStringLiteral("实际大小 1:1 (1)"), 17);
    m_rotateButton = makeButton(IconButton::Icon::Rotate, QStringLiteral("顺时针旋转 90° (R)"), 17);
    m_slideshowButton = makeButton(IconButton::Icon::Slideshow, QStringLiteral("幻灯片播放 (空格)"), 17);
    m_exitButton = makeButton(IconButton::Icon::Close, QStringLiteral("退出图片浏览 (Esc)"), 16);

    m_fitButton->setCheckable(true);
    m_actualButton->setCheckable(true);
    m_slideshowButton->setCheckable(true);

    m_zoomLabel = new QLabel(QStringLiteral("100%"), this);
    m_zoomLabel->setAlignment(Qt::AlignCenter);
    m_zoomLabel->setMinimumWidth(54);
    m_zoomLabel->setStyleSheet(QStringLiteral(
        "color: rgba(232, 236, 245, 238); background: transparent;"
        " font-size: 13px; font-weight: 600;"));

    layout->addWidget(m_previousButton);
    layout->addWidget(m_nextButton);
    layout->addSpacing(2);
    layout->addWidget(makeSeparator(this));
    layout->addSpacing(2);
    layout->addWidget(m_zoomOutButton);
    layout->addWidget(m_zoomLabel);
    layout->addWidget(m_zoomInButton);
    layout->addSpacing(2);
    layout->addWidget(makeSeparator(this));
    layout->addSpacing(2);
    layout->addWidget(m_fitButton);
    layout->addWidget(m_actualButton);
    layout->addWidget(m_rotateButton);
    layout->addSpacing(2);
    layout->addWidget(makeSeparator(this));
    layout->addSpacing(2);
    layout->addWidget(m_slideshowButton);
    layout->addSpacing(2);
    layout->addWidget(makeSeparator(this));
    layout->addSpacing(2);
    layout->addWidget(m_exitButton);

    connect(m_previousButton, &QAbstractButton::clicked, this, &ImageToolBar::previousRequested);
    connect(m_nextButton, &QAbstractButton::clicked, this, &ImageToolBar::nextRequested);
    connect(m_zoomOutButton, &QAbstractButton::clicked, this, &ImageToolBar::zoomOutRequested);
    connect(m_zoomInButton, &QAbstractButton::clicked, this, &ImageToolBar::zoomInRequested);
    connect(m_fitButton, &QAbstractButton::clicked, this, &ImageToolBar::fitRequested);
    connect(m_actualButton, &QAbstractButton::clicked, this, &ImageToolBar::actualRequested);
    connect(m_rotateButton, &QAbstractButton::clicked, this, &ImageToolBar::rotateRequested);
    connect(m_slideshowButton, &QAbstractButton::clicked, this, &ImageToolBar::slideshowRequested);
    connect(m_exitButton, &QAbstractButton::clicked, this, &ImageToolBar::exitRequested);
}

void ImageToolBar::setHasMultiple(bool multiple)
{
    m_previousButton->setEnabled(multiple);
    m_nextButton->setEnabled(multiple);
    m_slideshowButton->setEnabled(multiple);
}

void ImageToolBar::setSlideshowActive(bool active)
{
    m_slideshowButton->setIconType(active ? IconButton::Icon::Pause
                                          : IconButton::Icon::Slideshow);
    m_slideshowButton->setChecked(active);
    m_slideshowButton->setToolTip(active ? QStringLiteral("暂停幻灯片 (空格)")
                                         : QStringLiteral("幻灯片播放 (空格)"));
}

void ImageToolBar::setZoom(double scale, bool fit)
{
    m_zoomLabel->setText(QStringLiteral("%1%").arg(qRound(scale * 100.0)));
    m_fitButton->setChecked(fit);
    m_actualButton->setChecked(!fit && qAbs(scale - 1.0) < 0.005);
}

void ImageToolBar::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF bounds = rect().adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath path;
    path.addRoundedRect(bounds, bounds.height() / 2.0, bounds.height() / 2.0);
    painter.fillPath(path, QColor(14, 17, 25, 208));
    painter.setPen(QPen(QColor(255, 255, 255, 32), 1.0));
    painter.drawPath(path);
}
