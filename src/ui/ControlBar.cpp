#include "ui/ControlBar.h"

#include "core/FFmpegUtils.h"
#include "ui/IconButton.h"
#include "ui/SeekSlider.h"
#include "ui/Theme.h"
#include "ui/VolumeSlider.h"

#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QGraphicsOpacityEffect>
#include <QLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QList>
#include <QPainter>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>
#include <QGraphicsDropShadowEffect>

#include <algorithm>
#include <cmath>

namespace {

QLabel* makeTimeLabel(QWidget* parent)
{
    auto* label = new QLabel(QStringLiteral("--:--"), parent);
    label->setMinimumWidth(62);
    label->setAlignment(Qt::AlignCenter);
    QFont font = label->font();
    font.setPixelSize(15);
    font.setWeight(QFont::Bold);
    label->setFont(font);
    label->setStyleSheet(QStringLiteral("color: rgba(228,233,244,230);"));
    return label;
}

} // namespace

ControlBar::ControlBar(QWidget* parent)
    : QFrame(parent)
{
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMinimumHeight(92);
    setMaximumHeight(92);

    // 透明底栏：给图标与文字加轻微投影，保证亮画面下的可读性。
    auto* shadow = new QGraphicsDropShadowEffect(this);
    shadow->setBlurRadius(7);
    shadow->setOffset(0, 1);
    shadow->setColor(QColor(0, 0, 0, 200));
    setGraphicsEffect(shadow);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 8, 20, 8);
    root->setSpacing(2);

    auto* seekRow = new QHBoxLayout;
    seekRow->setContentsMargins(0, 0, 0, 0);
    seekRow->setSpacing(10);
    m_currentTime = makeTimeLabel(this);
    // SeekSlider 的轨道贴着控件底部，时间文字也改为底对齐，视觉上落在同一条水平线上。
    m_currentTime->setAlignment(Qt::AlignRight | Qt::AlignBottom);
    m_seekSlider = new SeekSlider(this);
    m_totalTime = makeTimeLabel(this);
    m_totalTime->setAlignment(Qt::AlignLeft | Qt::AlignBottom);
    seekRow->addWidget(m_currentTime);
    seekRow->addWidget(m_seekSlider, 1);
    seekRow->addWidget(m_totalTime);
    root->addLayout(seekRow);

    // 按钮行不使用布局管理器：三组按钮由 reflow() 手工摆放，
    // 中间播放组永远落在控制栏的水平中心，左右两组贴边，
    // 窗口变窄时也不会因为某一侧过宽把另一侧挤出边界。
    m_buttonRow = new QWidget(this);
    m_buttonRow->setFixedHeight(44);
    auto* buttonRow = m_buttonRow;

    m_leftGroup = new QWidget(buttonRow);
    auto* leftGroup = m_leftGroup;
    auto* leftLayout = new QHBoxLayout(leftGroup);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(4);

    m_centerGroup = new QWidget(buttonRow);
    auto* centerGroup = m_centerGroup;
    auto* centerLayout = new QHBoxLayout(centerGroup);
    centerLayout->setContentsMargins(0, 0, 0, 0);
    centerLayout->setSpacing(6);

    m_previousButton = new IconButton(IconButton::Icon::Previous, this);
    m_previousButton->setIconSize(18);
    m_previousButton->setToolTip(QStringLiteral("上一曲 (Ctrl+←)"));

    m_playButton = new IconButton(IconButton::Icon::Play, this);
    m_playButton->setAccent(true);
    m_playButton->setIconSize(24);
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

    m_rightGroup = new QWidget(buttonRow);
    auto* rightGroup = m_rightGroup;
    auto* rightLayout = new QHBoxLayout(rightGroup);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(4);

    m_volumeButton = new IconButton(IconButton::Icon::VolumeHigh, this);
    m_volumeButton->setIconSize(18);
    m_volumeButton->setToolTip(QStringLiteral("静音 (M) · 音量 100%"));
    // 音量放在最左侧，左右两组宽度接近，播放控制组居中后视觉更平衡。
    leftLayout->addWidget(m_volumeButton);

    // 悬停浮出的音量面板：默认只显示喇叭按钮，滑条在弹出层中显示。
    auto* volumePopup = new QFrame(this, Qt::Tool | Qt::FramelessWindowHint
                                             | Qt::NoDropShadowWindowHint);
    volumePopup->setObjectName(QStringLiteral("volumePopup"));
    volumePopup->setAttribute(Qt::WA_TranslucentBackground, true);
    volumePopup->setAutoFillBackground(false);
    volumePopup->setAttribute(Qt::WA_ShowWithoutActivating, true);
    volumePopup->setFocusPolicy(Qt::NoFocus);
    volumePopup->setFixedSize(96, 184);
    volumePopup->setStyleSheet(QStringLiteral(
        "QFrame#volumePopup{background:%1;"
        "border:1px solid rgba(255,255,255,28);border-radius:12px;}")
        .arg(Theme::colorRgba(Theme::elevated().darker(105), 248)));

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
        "QPushButton { background: transparent; border: none; color: rgba(221,225,236,190);"
        " font-size: 12px; font-weight: 600; padding: 0; border-radius: 8px; }"
        "QPushButton:hover { background: rgba(255,255,255,16); color: rgba(255,255,255,245); }"
        "QPushButton:pressed { color: white; }"));
    m_speedButton->setToolTip(QStringLiteral("播放速度 ([ / ])"));

    m_qualityButton = new QPushButton(QStringLiteral("自动"), this);
    m_qualityButton->setCursor(Qt::PointingHandCursor);
    m_qualityButton->setFocusPolicy(Qt::NoFocus);
    m_qualityButton->setFixedHeight(30);
    // 宽度跟着文字走（见 setQuality），既不会截断“1080p / 最高画质”，
    // 也不会因为布局拉伸而出现一大块空白。
    m_qualityButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_qualityButton->setFixedWidth(46);
    m_qualityButton->setStyleSheet(QStringLiteral(
        "QPushButton { background: transparent; border: none; color: rgba(221,225,236,190);"
        " font-size: 12px; font-weight: 600; padding: 0; border-radius: 8px; }"
        "QPushButton:hover { background: rgba(255,255,255,16); color: rgba(255,255,255,245); }"
        "QPushButton:pressed { color: white; }"
        "QPushButton:disabled { background: transparent; color: rgba(221,225,236,60); }"));
    m_qualityButton->setToolTip(QStringLiteral("清晰度（站点视频）"));
    m_qualityButton->setEnabled(false);

    rightLayout->addWidget(m_qualityButton);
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
    m_downloadButton = new IconButton(IconButton::Icon::Download, this);
    m_downloadButton->setIconSize(18);
    m_downloadButton->setToolTip(QStringLiteral("下载视频 (Ctrl+D)"));
    m_settingsButton = new IconButton(IconButton::Icon::Settings, this);
    m_settingsButton->setIconSize(18);
    m_settingsButton->setToolTip(QStringLiteral("设置"));
    m_wallpaperButton = new IconButton(IconButton::Icon::Wallpaper, this);
    m_wallpaperButton->setIconSize(18);
    m_wallpaperButton->setCheckable(true);
    m_wallpaperButton->setToolTip(QStringLiteral("动态壁纸（Windows）"));
    m_loopButton = new IconButton(IconButton::Icon::LoopAll, this);
    m_loopButton->setIconSize(17);
    m_loopButton->setCheckable(true);
    m_loopButton->setToolTip(QStringLiteral("循环：列表循环"));
    // 播放类型按钮已隐藏：底部工具栏不再展示循环模式切换入口。
    m_loopButton->hide();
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
    rightLayout->addWidget(m_downloadButton);
    rightLayout->addWidget(m_settingsButton);
    rightLayout->addWidget(m_wallpaperButton);
    rightLayout->addWidget(m_playlistButton);
    rightLayout->addWidget(m_fullscreenButton);

    root->addWidget(buttonRow, 0);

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
    connect(m_seekSlider, &SeekSlider::scrubStarted, this, &ControlBar::scrubStarted);
    connect(m_seekSlider, &SeekSlider::scrubEnded, this, &ControlBar::scrubEnded);
    connect(m_speedButton, &QPushButton::clicked, this, &ControlBar::speedMenuRequested);
    connect(m_qualityButton, &QPushButton::clicked, this,
            &ControlBar::qualityMenuRequested);
    connect(m_subtitleButton, &QAbstractButton::clicked, this,
            &ControlBar::subtitleMenuRequested);
    connect(m_audioButton, &QAbstractButton::clicked, this, &ControlBar::audioMenuRequested);
    connect(m_screenshotButton, &QAbstractButton::clicked, this,
            &ControlBar::screenshotClicked);
    connect(m_downloadButton, &QAbstractButton::clicked, this,
            &ControlBar::downloadClicked);
    connect(m_settingsButton, &QAbstractButton::clicked, this,
            &ControlBar::settingsRequested);
    connect(m_wallpaperButton, &QAbstractButton::clicked, this,
            &ControlBar::wallpaperToggled);
    connect(m_playlistButton, &QAbstractButton::clicked, this, &ControlBar::playlistToggled);
    connect(m_loopButton, &QAbstractButton::clicked, this, &ControlBar::loopToggled);
    connect(m_fullscreenButton, &QAbstractButton::clicked, this,
            &ControlBar::fullscreenToggled);

    setLoopMode(1);

    // 按钮在 44px 高的按钮行里垂直居中，不会被拉成竖长条。
    for (QWidget* group : {m_leftGroup, m_centerGroup, m_rightGroup}) {
        QLayout* layout = group ? group->layout() : nullptr;
        if (!layout)
            continue;
        for (int i = 0; i < layout->count(); ++i)
            layout->itemAt(i)->setAlignment(Qt::AlignVCenter);
    }

    reflow();
}

void ControlBar::refreshTheme()
{
    if (m_volumePopup) {
        m_volumePopup->setStyleSheet(QStringLiteral(
            "QFrame#volumePopup{background:%1;"
            "border:1px solid rgba(255,255,255,28);border-radius:12px;}")
            .arg(Theme::colorRgba(Theme::elevated().darker(105), 248)));
    }
    update();
}

void ControlBar::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    // 完全透明：不绘制底色、描边或分隔线，只保留图标与文字。
    // 可读性由 ControlBar 上的阴影效果（QGraphicsDropShadowEffect）保证。
}

void ControlBar::resizeEvent(QResizeEvent* event)
{
    QFrame::resizeEvent(event);
    reflow();
}

void ControlBar::reflow()
{
    if (!m_buttonRow)
        return;

    // 窗口变窄（尤其是展开播放列表后控制栏只剩半个窗口）时，
    // 按“越不常用越先隐藏”的顺序收起右侧按钮，保证剩下的按钮完整可见，
    // 而不是被三组总宽度挤出边界。
    // 顺序即优先级：先收起“设置”，最后才动清晰度 / 倍速。
    const QList<QWidget*> hideOrder = {
        m_settingsButton, m_screenshotButton, m_downloadButton, m_wallpaperButton,
        m_stopButton,     m_audioButton,     m_subtitleButton,
        m_qualityButton,  m_speedButton,
    };

    m_wallpaperButton->setVisible(m_wallpaperSupported && !m_musicMode);
    // 迷你模式没有播放列表面板，入口一并隐藏；无边框模式同理，只留画面。
    m_playlistButton->setVisible(!m_miniMode && !m_playlistButtonHidden);
    for (QWidget* widget : hideOrder) {
        if (widget == m_wallpaperButton)
            continue;
        // 音乐模式下电影相关按钮不出现，也不参与后面的宽度收敛。
        if (m_musicMode &&
            (widget == m_screenshotButton || widget == m_subtitleButton
             || widget == m_qualityButton))
            widget->hide();
        else
            widget->show();
    }

    auto activate = [this] {
        if (m_leftGroup && m_leftGroup->layout())
            m_leftGroup->layout()->activate();
        if (m_centerGroup && m_centerGroup->layout())
            m_centerGroup->layout()->activate();
        if (m_rightGroup && m_rightGroup->layout())
            m_rightGroup->layout()->activate();
    };

    // 控制栏宽度直接用 width() 换算：buttonRow 的布局可能在 resizeEvent
    // 之后才更新宽度，读它拿到的是旧值。
    const int rowWidth = std::max(0, width() - 40);
    int leftWidth = 0;
    int centerWidth = 0;
    int rightWidth = 0;
    int centerX = 0;
    // 只差几十像素时允许播放组轻微偏移（肉眼几乎看不出），
    // 优先保住全部按钮；差得太多才按优先级收起次要按钮。
    constexpr int kMaxCenterShift = 36;
    constexpr int kGroupGap = 8;

    auto layoutFits = [&] {
        activate();
        leftWidth = m_leftGroup->layout()->sizeHint().width();
        centerWidth = m_centerGroup->layout()->sizeHint().width();
        rightWidth = m_rightGroup->layout()->sizeHint().width();
        const int ideal = (rowWidth - centerWidth) / 2;
        const int lower = 2 + leftWidth + kGroupGap;
        const int upper = rowWidth - 2 - rightWidth - centerWidth - kGroupGap;
        if (lower > upper)
            return false;
        centerX = std::min(std::max(ideal, lower), upper);
        return qAbs(centerX - ideal) <= kMaxCenterShift;
    };

    for (int guard = 0; guard <= hideOrder.size(); ++guard) {
        if (layoutFits())
            break;
        bool hidden = false;
        for (QWidget* widget : hideOrder) {
            // 用 isHidden() 而不是 isVisible()：父窗口尚未显示时
            // isVisible() 会一律为 false，导致永远不收起按钮。
            if (!widget->isHidden()) {
                widget->hide();
                hidden = true;
                break;
            }
        }
        if (!hidden)
            break;
    }

    // 手工摆放三组：中间播放组尽量居中，左右两组贴边。
    const int rowHeight = m_buttonRow->height();
    m_leftGroup->setGeometry(2, 0, leftWidth, rowHeight);
    m_centerGroup->setGeometry(centerX, 0, centerWidth, rowHeight);
    m_rightGroup->setGeometry(rowWidth - 2 - rightWidth, 0, rightWidth, rowHeight);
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
    // 拖动预览期间滑块与左侧时间都归鼠标位置所有，不能被实际播放位置覆盖，
    // 否则滑块停在预览点、文字却在跟着播放跳，看起来就是「进度条不准」。
    if (!m_seekSlider->isDragging()) {
        m_seekSlider->setValue(positionMs);
        m_currentTime->setText(FFmpegUtils::formatTime(positionMs));
    }
    m_totalTime->setText(durationMs > 0 ? FFmpegUtils::formatTime(durationMs)
                                         : QStringLiteral("--:--"));
}

void ControlBar::setScrubTime(qint64 positionMs)
{
    m_currentTime->setText(FFmpegUtils::formatTime(positionMs));
}

void ControlBar::setSeekable(bool seekable)
{
    m_seekSlider->setSeekable(seekable);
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

void ControlBar::setQuality(const QString& label, bool enabled)
{
    if (!m_qualityButton)
        return;
    m_qualityButton->setText(label);
    // 用和样式表一致的 12px 半粗字体量文字宽度，再加上左右内边距。
    // 直接取控件默认字体（9pt）会因 DPI 缩放算出偏差，导致文字被裁。
    QFont font = m_qualityButton->font();
    font.setPixelSize(12);
    font.setWeight(QFont::DemiBold);
    const QFontMetrics metrics(font);
    const int width = qBound(44, metrics.horizontalAdvance(label) + 20, 84);
    m_qualityButton->setFixedWidth(width);
    m_qualityButton->setEnabled(enabled);
    reflow();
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
    reflow();
}

void ControlBar::setWallpaperMode(bool active)
{
    m_wallpaperButton->setChecked(active);
}

void ControlBar::setMusicMode(bool music)
{
    if (m_musicMode == music)
        return;
    m_musicMode = music;
    reflow();
}

void ControlBar::setMiniMode(bool mini)
{
    if (m_miniMode == mini)
        return;
    m_miniMode = mini;
    reflow();
}

void ControlBar::setPlaylistButtonHidden(bool hidden)
{
    if (m_playlistButtonHidden == hidden)
        return;
    m_playlistButtonHidden = hidden;
    reflow();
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
