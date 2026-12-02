#include "ui/SettingsPanel.h"

#include "ui/IconButton.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

SettingsPanel::SettingsPanel(QWidget* parent)
    : QFrame(parent)
{
    setWindowFlags(Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setObjectName(QStringLiteral("settingsPanel"));
    setStyleSheet(QStringLiteral(
        "QFrame#settingsPanel { background-color: #1A1A1F;"
        " border: 1px solid rgba(255,255,255,32); border-radius: 16px; }"
        "QLabel#panelTitle { color: #F2F4FA; font-size: 14px; font-weight: 700; }"
        "QLabel#panelHint { color: rgba(255,255,255,95); font-size: 11px; }"
        "QLabel#sliderLabel { color: rgba(230,235,246,205); font-size: 12px; }"
        "QLabel#sliderValue { color: rgba(255,255,255,110); font-size: 11px; }"
        "QPushButton#miniAction { background: rgba(255,255,255,12);"
        " border: 1px solid rgba(255,255,255,20); border-radius: 8px;"
        " color: #DCE1EC; padding: 6px 12px; font-size: 12px; }"
        "QPushButton#miniAction:hover { background: rgba(255,255,255,24); }"));

    m_content = new QVBoxLayout(this);
    m_content->setContentsMargins(18, 16, 18, 18);
    m_content->setSpacing(10);
    setFixedWidth(300);
}

void SettingsPanel::clearContent(){
    while (QLayoutItem* item = m_content->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    m_colorButtons.clear();
}

QWidget* SettingsPanel::makeSectionTitle(const QString& text){
    auto* header = new QWidget(this);
    auto* layout = new QHBoxLayout(header);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* title = new QLabel(text, header);
    title->setObjectName(QStringLiteral("panelTitle"));
    auto* close = new IconButton(IconButton::Icon::Close, header);
    close->setIconSize(12);
    close->setFixedSize(24, 24);
    connect(close, &QAbstractButton::clicked, this, &QWidget::hide);
    layout->addWidget(title);
    layout->addStretch(1);
    layout->addWidget(close);
    return header;
}

void SettingsPanel::appendAbout()
{
    m_content->addSpacing(6);
    auto* about = new QLabel(
        QStringLiteral("MatrixPlayer %1 · Qt %2")
            .arg(QApplication::applicationVersion(), QString::fromLatin1(qVersion())),
        this);
    about->setObjectName(QStringLiteral("panelHint"));
    about->setAlignment(Qt::AlignCenter);
    m_content->addWidget(about);
}

QWidget* SettingsPanel::makeSliderRow(const QString& label, int minimum, int maximum,
                                      int value, const QString& suffix, int* currentValue,
                                      const std::function<void(int)>& onChange)
{
    auto* row = new QWidget(this);
    auto* layout = new QVBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);

    auto* top = new QHBoxLayout;
    top->setContentsMargins(0, 0, 0, 0);
    auto* name = new QLabel(label, row);
    name->setObjectName(QStringLiteral("sliderLabel"));
    auto* valueLabel = new QLabel(row);
    valueLabel->setObjectName(QStringLiteral("sliderValue"));
    valueLabel->setText(QStringLiteral("%1%2").arg(value).arg(suffix));
    top->addWidget(name);
    top->addStretch(1);
    top->addWidget(valueLabel);

    auto* slider = new QSlider(Qt::Horizontal, row);
    slider->setRange(minimum, maximum);
    slider->setValue(value);
    slider->setCursor(Qt::PointingHandCursor);

    connect(slider, &QSlider::valueChanged, row, [=](int v) {
        if (currentValue)
            *currentValue = v;
        valueLabel->setText(QStringLiteral("%1%2").arg(v).arg(suffix));
        if (onChange)
            onChange(v);
    });

    layout->addLayout(top);
    layout->addWidget(slider);
    return row;
}

void SettingsPanel::showPicture(const QPoint& anchor, int brightness, int contrast,
                                int saturation)
{
    clearContent();
    m_content->addWidget(makeSectionTitle(QStringLiteral("画面调节")));

    int b = brightness;
    int c = contrast;
    int s = saturation;
    m_brightness = b;
    m_contrast = c;
    m_saturation = s;
    auto emitPicture = [this] {
        emit pictureChanged(m_brightness, m_contrast, m_saturation);
    };

    m_content->addWidget(makeSliderRow(QStringLiteral("亮度"), -100, 100, b, QString(),
                                       &m_brightness, [emitPicture](int) { emitPicture(); }));
    m_content->addWidget(makeSliderRow(QStringLiteral("对比度"), -100, 100, c, QString(),
                                       &m_contrast, [emitPicture](int) { emitPicture(); }));
    m_content->addWidget(makeSliderRow(QStringLiteral("饱和度"), -100, 100, s, QString(),
                                       &m_saturation, [emitPicture](int) { emitPicture(); }));

    auto* reset = new QPushButton(QStringLiteral("恢复默认"), this);
    reset->setObjectName(QStringLiteral("miniAction"));
    reset->setCursor(Qt::PointingHandCursor);
    connect(reset, &QPushButton::clicked, this, [this] {
        // Rebuild with defaults and push the change.
        emit pictureChanged(0, 0, 0);
        QPoint anchor = pos() + QPoint(width() / 2, height());
        showPicture(anchor, 0, 0, 0);
    });
    m_content->addWidget(reset, 0, Qt::AlignRight);

    appendAbout();
    positionPanel(anchor);
}

void SettingsPanel::showSubtitle(const QPoint& anchor, double fontScale, const QColor& color,
                                 bool colorOverride, int position, double offsetPercent)
{
    clearContent();

    m_fontScale = fontScale;
    m_color = color.isValid() ? color : QColor(255, 255, 255);
    m_colorOverride = colorOverride;
    m_position = position;
    m_offset = offsetPercent;

    m_content->addWidget(makeSectionTitle(QStringLiteral("字幕设置")));

    auto emitAppearance = [this] {
        emit subtitleAppearanceChanged(m_fontScale, m_color, m_colorOverride, m_position,
                                       m_offset);
    };

    int scalePercent = static_cast<int>(std::lround(m_fontScale * 100.0));
    m_content->addWidget(makeSliderRow(
        QStringLiteral("字号"), 50, 200, scalePercent, QStringLiteral("%"), &scalePercent,
        [this, emitAppearance](int v) {
            m_fontScale = v / 100.0;
            emitAppearance();
        }));

    auto* positionRow = new QWidget(this);
    auto* positionLayout = new QHBoxLayout(positionRow);
    positionLayout->setContentsMargins(0, 0, 0, 0);
    auto* positionLabel = new QLabel(QStringLiteral("位置"), positionRow);
    positionLabel->setObjectName(QStringLiteral("sliderLabel"));
    auto* combo = new QComboBox(positionRow);
    combo->addItems({QStringLiteral("顶部"), QStringLiteral("居中"), QStringLiteral("底部")});
    combo->setCurrentIndex(std::max(0, std::min(2, m_position)));
    connect(combo, &QComboBox::currentIndexChanged, this, [this, emitAppearance](int index) {
        m_position = index;
        emitAppearance();
    });
    positionLayout->addWidget(positionLabel);
    positionLayout->addStretch(1);
    positionLayout->addWidget(combo);
    m_content->addWidget(positionRow);

    int offset = static_cast<int>(std::lround(m_offset));
    m_content->addWidget(makeSliderRow(
        QStringLiteral("垂直偏移"), -50, 50, offset, QStringLiteral("%"), &offset,
        [this, emitAppearance](int v) {
            m_offset = v;
            emitAppearance();
        }));

    auto* colorRow = new QWidget(this);
    auto* colorLayout = new QVBoxLayout(colorRow);
    colorLayout->setContentsMargins(0, 0, 0, 0);
    colorLayout->setSpacing(6);
    auto* colorLabel = new QLabel(QStringLiteral("颜色"), colorRow);
    colorLabel->setObjectName(QStringLiteral("sliderLabel"));

    auto* swatchRow = new QHBoxLayout;
    swatchRow->setSpacing(8);
    const QVector<QColor> presets = {QColor(255, 255, 255), QColor(255, 226, 120),
                                     QColor(120, 220, 255), QColor(150, 255, 170),
                                     QColor(255, 160, 200)};
    for (const QColor& preset : presets) {
        auto* button = new QPushButton(colorRow);
        button->setFixedSize(22, 22);
        button->setCursor(Qt::PointingHandCursor);
        button->setCheckable(true);
        button->setStyleSheet(
            QStringLiteral("QPushButton { background: %1; border-radius: 11px;"
                           " border: 2px solid rgba(255,255,255,35); }"
                           "QPushButton:checked { border: 2px solid #7C5CFF; }")
                .arg(preset.name()));
        connect(button, &QPushButton::clicked, this, [this, preset, emitAppearance] {
            m_color = preset;
            m_colorOverride = true;
            updateColorButtons();
            emitAppearance();
        });
        m_colorButtons.push_back(button);
        swatchRow->addWidget(button);
    }
    auto* custom = new QPushButton(QStringLiteral("···"), colorRow);
    custom->setFixedSize(30, 22);
    custom->setObjectName(QStringLiteral("miniAction"));
    custom->setCursor(Qt::PointingHandCursor);
    connect(custom, &QPushButton::clicked, this, [this, emitAppearance] {
        const QColor chosen = QColorDialog::getColor(m_color, this, QStringLiteral("选择字幕颜色"));
        if (chosen.isValid()) {
            m_color = chosen;
            m_colorOverride = true;
            updateColorButtons();
            emitAppearance();
        }
    });
    swatchRow->addWidget(custom);
    swatchRow->addStretch(1);
    colorLayout->addWidget(colorLabel);
    colorLayout->addLayout(swatchRow);
    m_content->addWidget(colorRow);

    auto* overrideBox = new QCheckBox(QStringLiteral("覆盖字幕自带颜色"), this);
    overrideBox->setChecked(m_colorOverride);
    connect(overrideBox, &QCheckBox::toggled, this, [this, emitAppearance](bool checked) {
        m_colorOverride = checked;
        emitAppearance();
    });
    m_content->addWidget(overrideBox);

    updateColorButtons();
    appendAbout();
    positionPanel(anchor);
}

void SettingsPanel::showGeneral(const QPoint& anchor, bool hardware, bool showIntro)
{
    clearContent();
    m_content->addWidget(makeSectionTitle(QStringLiteral("播放设置")));

    auto* hardwareBox = new QCheckBox(QStringLiteral("启用硬件解码"), this);
    hardwareBox->setChecked(hardware);
    connect(hardwareBox, &QCheckBox::toggled, this, &SettingsPanel::hardwareChanged);
    m_content->addWidget(hardwareBox);

    auto* introBox = new QCheckBox(QStringLiteral("启动时显示品牌开场动画"), this);
    introBox->setChecked(showIntro);
    connect(introBox, &QCheckBox::toggled, this, &SettingsPanel::introChanged);
    m_content->addWidget(introBox);

    auto* hint = new QLabel(
        QStringLiteral("优先使用 D3D11VA / VideoToolbox / VAAPI，失败时自动回退软件解码。"
                       "切换后会重新载入当前视频。"),
        this);
    hint->setObjectName(QStringLiteral("panelHint"));
    hint->setWordWrap(true);
    m_content->addWidget(hint);

    appendAbout();
    positionPanel(anchor);
}

void SettingsPanel::updateColorButtons()
{
    for (QPushButton* button : m_colorButtons) {
        const QString style = button->styleSheet();
        const bool matches = style.contains(m_color.name(), Qt::CaseInsensitive);
        button->setChecked(matches);
    }
}

void SettingsPanel::positionPanel(const QPoint& anchor)
{
    adjustSize();
    const QRect screenRect =
        (QGuiApplication::screenAt(anchor) ? QGuiApplication::screenAt(anchor)
                                           : QGuiApplication::primaryScreen())
            ->availableGeometry();

    int x = anchor.x() - width() / 2;
    int y = anchor.y() - height() - 12;
    x = std::max(screenRect.left() + 8, std::min(x, screenRect.right() - width() - 8));
    if (y < screenRect.top() + 8)
        y = anchor.y() + 12;
    move(x, y);
    show();
    raise();
}
