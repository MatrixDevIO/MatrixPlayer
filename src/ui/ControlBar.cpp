#include "ui/ControlBar.h"

#include "core/FFmpegUtils.h"
#include "ui/IconButton.h"
#include "ui/SeekSlider.h"
#include "ui/Theme.h"
#include "ui/VolumeSlider.h"

#include <QEvent>
#include <QFont>
#include <QGraphicsOpacityEffect>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

QLabel* makeTimeLabel(QWidget* parent)
{
    auto* label = new QLabel(QStringLiteral("--:--"), parent);
    label->setMinimumWidth(48);
    label->setAlignment(Qt::AlignCenter);
    QFont font = label->font();
    font.setPixelSize(12);
    label->setFont(font);
    label->setStyleSheet(QStringLiteral("color: rgba(210,216,230,190);"));
    return label;
}

} // namespace

ControlBar::ControlBar(QWidget* parent)
    : QFrame(parent)
{
    setAttribute(Qt::WA_NoSystemBackground, true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMinimumHeight(92);
    setMaximumHeight(92);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 10, 20, 10);
    root->setSpacing(2);

    auto* seekRow = new QHBoxLayout;
    seekRow->setContentsMargins(0, 0, 0, 0);
    seekRow->setSpacing(10);
    m_currentTime = makeTimeLabel(this);
    m_currentTime->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_seekSlider = new SeekSlider(this);
    m_totalTime = makeTimeLabel(this);
    m_totalTime->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    seekRow->addWidget(m_currentTime);
    seekRow->addWidget(m_seekSlider, 1);
    seekRow->addWidget(m_totalTime);
    root->addLayout(seekRow);

    // 三栏网格：左右两栏等宽拉伸，中间播放控制始终位于窗口水平中心。
    auto* buttonRow = new QGridLayout;
    buttonRow->setContentsMargins(2, 0, 2, 0);
    buttonRow->setHorizontalSpacing(0);
    buttonRow->setVerticalSpacing(0);

    m_leftGroup = new QWidget(this);
    auto* leftGroup = m_leftGroup;
    auto* leftLayout = new QHBoxLayout(leftGroup);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(4);

    m_centerGroup = new QWidget(this);
    auto* centerGroup = m_centerGroup;
    auto* centerLayout = new QHBoxLayout(centerGroup);
    centerLayout->setContentsMargins(0, 0, 0, 0);
    centerLayout->setSpacing(6);

    m_previousButton = new IconButton(IconButton::Icon::Previous, this);
    m_previousButton->setIconSize(18);
    m_previousButton->setToolTip(QStringLiteral("上一曲 (Ctrl+←)"));

    m_playButton = new IconButton(IconButton::Icon::Play, this);
    m_playButton->setAccent(true);
    m_playButton->setIconSize(22);
    m_playButton->setToolTip(QStringLiteral("播放 (空格)"));

    m_nextButton = new IconButton(IconButton::Icon::Next, this);
    m_nextButton->setIconSize(18);
    m_nextButton->setToolTip(QStringLiteral("下一曲 (Ctrl+→)"));

    m_stopButton = new IconButton(IconButton::Icon::Stop, this);
    m_stopButton->setIconSize(15);
    m_stopButton->setToolTip(QStringLiteral("停止"));

    centerLayout->addWidget(m_previousButton);
    centerLayout->addWidget(m_playButton);
    centerLayout->addWidget(m_nextButton);
    centerLayout->addWidget(m_stopButton);

    m_rightGroup = new QWidget(this);
    auto* rightGroup = m_rightGroup;
    auto* rightLayout = new QHBoxLayout(rightGroup);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(4);

    m_volumeButton = new IconButton(IconButton::Icon::VolumeHigh, this);
    m_volumeButton->setIconSize(18);
    m_volumeButton->setToolTip(QStringLiteral("静音 (M) · 音量 100%"));
    rightLayout->addWidget(m_volumeButton);

    // 悬停浮出的音量面板：默认只显示喇叭按钮，滑条在弹出层中显示。
    auto* volumePopup = new QFrame(this, Qt::Tool | Qt::FramelessWindowHint
                                             | Qt::NoDropShadowWindowHint);
    volumePopup->setObjectName(QStringLiteral("volumePopup"));
    volumePopup->setAttribute(Qt::WA_TranslucentBackground, true);
    volumePopup->setAttribute(Qt::WA_ShowWithoutActivating, true);
    volumePopup->setFocusPolicy(Qt::NoFocus);
    volumePopup->setFixedSize(96, 184);
    volumePopup->setStyleSheet(QStringLiteral(
        "QFrame#volumePopup{background:rgba(20,23,33,248);"
        "border:1px solid rgba(255,255,255,28);border-radius:12px;}"));

    auto* popupLayout = new QVBoxLayout(volumePopup);
    popupLayout->setContentsMargins(0, 14, 0, 12);
    popupLayout->setSpacing(10);
    m_volumeSlider = new VolumeSlider(volumePopup);
    m_volumeSlider->setVertical(true);
    m_volumeLabel = new QLabel(volumePopup);
    m_volumeLabel->setFixedSize(64, 18);
    m_volumeLabel->setAlignment(Qt::AlignCenter);
    m_volumeLabel->setStyleSheet(
        QStringLiteral("color:#AEB7CB;font-size:11px;font-weight:600;background:transparent;"));
    popupLayout->addWidget(m_volumeSlider, 0, Qt::AlignHCenter);
    popupLayout->addWidget(m_volumeLabel, 0, Qt::AlignHCenter);

    m_volumePopup = volumePopup;
    m_volumeOpacity = new QGraphicsOpacityEffect(volumePopup);
    m_volumeOpacity->setOpacity(0.0);
    volumePopup->setGraphicsEffect(m_volumeOpacity);
    m_volumeFade = new QPropertyAnimation(m_volumeOpacity, "opacity", this);
    m_volumeFade->setDuration(150);
    m_volumeFade->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_volumeFade, &QPropertyAnimation::finished, this, [this] {
        if (m_volumePopup && m_volumeOpacity->opacity() <= 0.01)
            m_volumePopup->hide();
    });

    m_volumeHideTimer = new QTimer(this);
    m_volumeHideTimer->setSingleShot(true);
    m_volumeHideTimer->setInterval(450);
    connect(m_volumeHideTimer, &QTimer::timeout, this, &ControlBar::hideVolumePopup);

    m_volumeButton->installEventFilter(this);
    volumePopup->installEventFilter(this);

    m_speedButton = new QPushButton(QStringLiteral("1.0x"), this);
    m_speedButton->setCursor(Qt::PointingHandCursor);
    m_speedButton->setFocusPolicy(Qt::NoFocus);
    m_speedButton->setFixedSize(54, 30);
    m_speedButton->setStyleSheet(QStringLiteral(
        "QPushButton { background: rgba(255,255,255,12); border: 1px solid rgba(255,255,255,18);"
        " border-radius: 8px; color: #DDE1EC; font-size: 12px; font-weight: 600; }"
        "QPushButton:hover { background: rgba(255,255,255,24); color: white; }"));
    m_speedButton->setToolTip(QStringLiteral("播放速度 ([ / ])"));
    rightLayout->addWidget(m_speedButton);

    m_subtitleButton = new IconButton(IconButton::Icon::Subtitle, this);
    m_subtitleButton->setIconSize(18);
    m_subtitleButton->setToolTip(QStringLiteral("字幕"));
    m_audioButton = new IconButton(IconButton::Icon::Audio, this);
    m_audioButton->setIconSize(18);
    m_audioButton->setToolTip(QStringLiteral("音轨"));
    m_screenshotButton = new IconButton(IconButton::Icon::Screenshot, this);
    m_screenshotButton->setIconSize(18);
    m_screenshotButton->setToolTip(QStringLiteral("截图 (S)"));
    m_settingsButton = new IconButton(IconButton::Icon::Settings, this);
    m_settingsButton->setIconSize(18);
    m_settingsButton->setToolTip(QStringLiteral("画面调节"));
    m_wallpaperButton = new IconButton(IconButton::Icon::Wallpaper, this);
    m_wallpaperButton->setIconSize(18);
    m_wallpaperButton->setCheckable(true);
    m_wallpaperButton->setToolTip(QStringLiteral("动态壁纸（Windows）"));
    m_loopButton = new IconButton(IconButton::Icon::LoopAll, this);
    m_loopButton->setIconSize(17);
    m_loopButton->setCheckable(true);
    m_loopButton->setToolTip(QStringLiteral("循环：列表循环"));
    m_playlistButton = new IconButton(IconButton::Icon::Playlist, this);
    m_playlistButton->setIconSize(18);
    m_playlistButton->setCheckable(true);
    m_playlistButton->setToolTip(QStringLiteral("播放列表 (Ctrl+L)"));
    m_fullscreenButton = new IconButton(IconButton::Icon::Fullscreen, this);
    m_fullscreenButton->setIconSize(18);
    m_fullscreenButton->setToolTip(QStringLiteral("全屏 (F)"));

    rightLayout->addWidget(m_subtitleButton);
    rightLayout->addWidget(m_audioButton);
    rightLayout->addWidget(m_screenshotButton);
    rightLayout->addWidget(m_settingsButton);
    rightLayout->addWidget(m_wallpaperButton);
    rightLayout->addWidget(m_loopButton);
    rightLayout->addWidget(m_playlistButton);
    rightLayout->addWidget(m_fullscreenButton);

    buttonRow->addWidget(leftGroup, 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
    buttonRow->addWidget(centerGroup, 0, 1, Qt::AlignCenter);
    buttonRow->addWidget(rightGroup, 0, 2, Qt::AlignRight | Qt::AlignVCenter);
    buttonRow->setColumnStretch(0, 1);
    buttonRow->setColumnStretch(1, 0);
    buttonRow->setColumnStretch(2, 1);
    root->addLayout(buttonRow);

    connect(m_playButton, &QAbstractButton::clicked, this, &ControlBar::playPauseClicked);
    connect(m_previousButton, &QAbstractButton::clicked, this, &ControlBar::previousClicked);
    connect(m_nextButton, &QAbstractButton::clicked, this, &ControlBar::nextClicked);
    connect(m_stopButton, &QAbstractButton::clicked, this, &ControlBar::stopClicked);
    connect(m_volumeButton, &QAbstractButton::clicked, this, &ControlBar::muteToggled);
    connect(m_volumeSlider, &VolumeSlider::valueChanged, this, [this](int volume) {
        if (m_volumeLabel)
            m_volumeLabel->setText(QStringLiteral("%1%").arg(volume));
        emit volumeChanged(volume);
    });
    connect(m_seekSlider, &SeekSlider::seekRequested, this, &ControlBar::seekRequested);
    connect(m_seekSlider, &SeekSlider::scrubbing, this, &ControlBar::scrubbing);
    connect(m_speedButton, &QPushButton::clicked, this, &ControlBar::speedMenuRequested);
    connect(m_subtitleButton, &QAbstractButton::clicked, this,
            &ControlBar::subtitleMenuRequested);
    connect(m_audioButton, &QAbstractButton::clicked, this, &ControlBar::audioMenuRequested);
    connect(m_screenshotButton, &QAbstractButton::clicked, this,
            &ControlBar::screenshotClicked);
    connect(m_settingsButton, &QAbstractButton::clicked, this,
            &ControlBar::settingsRequested);
    connect(m_wallpaperButton, &QAbstractButton::clicked, this,
            &ControlBar::wallpaperToggled);
    connect(m_playlistButton, &QAbstractButton::clicked, this, &ControlBar::playlistToggled);
    connect(m_loopButton, &QAbstractButton::clicked, this, &ControlBar::loopToggled);
    connect(m_fullscreenButton, &QAbstractButton::clicked, this,
            &ControlBar::fullscreenToggled);

    setLoopMode(1);
}

void ControlBar::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF bounds = rect();
    QLinearGradient gradient(bounds.topLeft(), bounds.bottomLeft());
    // 由接近透明过渡到深色实底（alpha 0 → 0.85），避免压住画面观感。
    gradient.setColorAt(0.0, QColor(0x0B, 0x0D, 0x13, 0));
    gradient.setColorAt(0.55, QColor(0x0C, 0x0E, 0x15, 120));
    gradient.setColorAt(1.0, QColor(0x0B, 0x0D, 0x13, 217));

    painter.setPen(Qt::NoPen);
    painter.setBrush(gradient);
    painter.drawRect(bounds);

    painter.setPen(QPen(QColor(255, 255, 255, 16), 1.0));
    painter.drawLine(QPointF(bounds.left(), bounds.top() + 0.5),
                     QPointF(bounds.right(), bounds.top() + 0.5));

    QLinearGradient highlight(bounds.topLeft(), bounds.topRight());
    highlight.setColorAt(0.0, QColor(255, 255, 255, 0));
    highlight.setColorAt(0.45, QColor(124, 92, 255, 90));
    highlight.setColorAt(0.65, QColor(53, 207, 255, 60));
    highlight.setColorAt(1.0, QColor(255, 255, 255, 0));
    painter.setPen(QPen(QBrush(highlight), 1.2));
    painter.drawLine(QPointF(bounds.left(), bounds.top() + 1.0),
                     QPointF(bounds.right(), bounds.top() + 1.0));
}

void ControlBar::resizeEvent(QResizeEvent* event)
{
    QFrame::resizeEvent(event);
    reflow();
}

void ControlBar::reflow()
{
    const int w = width();
    m_screenshotButton->setVisible(w >= 860);
    m_wallpaperButton->setVisible(m_wallpaperSupported && w >= 810);
    m_settingsButton->setVisible(w >= 780);
    m_stopButton->setVisible(w >= 730);
    m_loopButton->setVisible(w >= 680);
    m_audioButton->setVisible(w >= 590);

    // 两侧工具栏保持等宽，中间播放控制组才会严格落在窗口水平中心。
    if (m_leftGroup && m_rightGroup) {
        if (m_leftGroup->layout())
            m_leftGroup->layout()->activate();
        if (m_rightGroup->layout())
            m_rightGroup->layout()->activate();
        const int sideWidth =
            std::max(m_leftGroup->sizeHint().width(), m_rightGroup->sizeHint().width());
        if (sideWidth != m_sideWidth) {
            m_sideWidth = sideWidth;
            m_leftGroup->setFixedWidth(sideWidth);
            m_rightGroup->setFixedWidth(sideWidth);
        }
    }
}

void ControlBar::setPlaying(bool playing)
{
    m_playButton->setIconType(playing ? IconButton::Icon::Pause : IconButton::Icon::Play);
    m_playButton->setToolTip(playing ? QStringLiteral("暂停 (空格)")
                                     : QStringLiteral("播放 (空格)"));
}

void ControlBar::setTime(qint64 positionMs, qint64 durationMs)
{
    m_duration = durationMs;
    m_seekSlider->setRange(0, std::max<qint64>(0, durationMs));
    m_seekSlider->setValue(positionMs);
    m_currentTime->setText(FFmpegUtils::formatTime(positionMs));
    m_totalTime->setText(durationMs > 0 ? FFmpegUtils::formatTime(durationMs)
                                         : QStringLiteral("--:--"));
}

void ControlBar::setScrubTime(qint64 positionMs)
{
    m_currentTime->setText(FFmpegUtils::formatTime(positionMs));
}

void ControlBar::setVolume(int volume, bool muted)
{
    m_volumeValue = std::max(0, std::min(100, volume));
    m_muted = muted;
    m_volumeSlider->setValue(m_muted ? 0 : m_volumeValue);
    if (m_volumeLabel)
        m_volumeLabel->setText(m_muted ? QStringLiteral("静音")
                                       : QStringLiteral("%1%").arg(m_volumeValue));

    if (m_muted || m_volumeValue == 0)
        m_volumeButton->setIconType(IconButton::Icon::Muted);
    else if (m_volumeValue < 35)
        m_volumeButton->setIconType(IconButton::Icon::VolumeLow);
    else if (m_volumeValue < 70)
        m_volumeButton->setIconType(IconButton::Icon::VolumeMedium);
    else
        m_volumeButton->setIconType(IconButton::Icon::VolumeHigh);

    m_volumeButton->setToolTip(m_muted
                                   ? QStringLiteral("取消静音 (M)")
                                   : QStringLiteral("静音 (M) · 音量 %1%").arg(m_volumeValue));
}

void ControlBar::setSpeed(double speed)
{
    QString text;
    if (std::fabs(speed - 1.0) < 0.001)
        text = QStringLiteral("1.0x");
    else
        text = QStringLiteral("%1x").arg(QString::number(speed, 'g', 3));
    m_speedButton->setText(text);
}

void ControlBar::setPlaylistVisible(bool visible)
{
    m_playlistButton->setChecked(visible);
}

void ControlBar::setFullscreen(bool fullscreen)
{
    m_fullscreenButton->setIconType(fullscreen ? IconButton::Icon::ExitFullscreen
                                               : IconButton::Icon::Fullscreen);
}

void ControlBar::setLoopMode(int mode)
{
    m_loopMode = mode;
    const bool single = mode == 2 || mode == 3;
    m_loopButton->setChecked(mode != 0);
    m_loopButton->setIconType(single ? IconButton::Icon::LoopOne
                                     : IconButton::Icon::LoopAll);
    const QString text = mode == 0   ? QStringLiteral("顺序播放")
                         : mode == 1 ? QStringLiteral("列表播放")
                         : mode == 2 ? QStringLiteral("单个循环")
                         : mode == 3 ? QStringLiteral("单个播放")
                                     : QStringLiteral("随机播放");
    m_loopButton->setToolTip(QStringLiteral("播放类型：%1").arg(text));
}

void ControlBar::setHasAudio(bool hasAudio)
{
    m_audioButton->setEnabled(hasAudio);
}

void ControlBar::setSubtitleState(bool hasTracks, bool active)
{
    m_subtitleButton->setEnabled(hasTracks);
    m_subtitleButton->setChecked(active);
}

void ControlBar::setWallpaperSupported(bool supported)
{
    m_wallpaperSupported = supported;
    m_wallpaperButton->setVisible(supported && width() >= 810);
}

void ControlBar::setWallpaperMode(bool active)
{
    m_wallpaperButton->setChecked(active);
}

bool ControlBar::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_volumeButton) {
        if (event->type() == QEvent::Enter)
            showVolumePopup();
        else if (event->type() == QEvent::Leave)
            scheduleHideVolumePopup();
    } else if (watched == m_volumePopup) {
        if (event->type() == QEvent::Enter) {
            m_volumeHideTimer->stop();
        } else if (event->type() == QEvent::Leave) {
            scheduleHideVolumePopup();
        }
    }
    return QFrame::eventFilter(watched, event);
}

void ControlBar::showVolumePopup()
{
    if (!m_volumePopup)
        return;

    m_volumeHideTimer->stop();

    const QPoint anchor =
        m_volumeButton->mapToGlobal(QPoint(m_volumeButton->width() / 2, 0));
    int x = anchor.x() - m_volumePopup->width() / 2;
    int y = anchor.y() - m_volumePopup->height() - 10;

    QScreen* screen = QGuiApplication::screenAt(anchor);
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (screen) {
        const QRect available = screen->availableGeometry();
        x = std::max(available.left() + 8,
                     std::min(x, available.right() - m_volumePopup->width() - 8));
        if (y < available.top() + 8)
            y = anchor.y() + m_volumeButton->height() + 10;
    }

    m_volumePopup->move(x, y);
    m_volumePopup->show();
    m_volumePopup->raise();

    m_volumeFade->stop();
    m_volumeFade->setStartValue(m_volumeOpacity->opacity());
    m_volumeFade->setEndValue(1.0);
    m_volumeFade->start();
}

void ControlBar::scheduleHideVolumePopup()
{
    if (m_volumeHideTimer)
        m_volumeHideTimer->start();
}

void ControlBar::hideVolumePopup()
{
    if (!m_volumePopup || !m_volumePopup->isVisible())
        return;

    // 正在拖动滑条时保持显示。
    if (QGuiApplication::mouseButtons() & Qt::LeftButton) {
        scheduleHideVolumePopup();
        return;
    }
    if (m_volumeButton->underMouse() || m_volumePopup->underMouse())
        return;

    m_volumeFade->stop();
    m_volumeFade->setStartValue(m_volumeOpacity->opacity());
    m_volumeFade->setEndValue(0.0);
    m_volumeFade->start();
}
