#include "ui/SettingsPanel.h"

#include "platform/FileAssociations.h"
#include "ui/IconButton.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QDesktopServices>
#include <QDialog>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QScreen>
#include <QSignalBlocker>
#include <QSlider>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

// 自绘饱和度/明度色板：横轴为饱和度，纵轴为明度。
class ColorPlane : public QWidget {
public:
    explicit ColorPlane(QWidget* parent = nullptr)
        : QWidget(parent)
    {
        setMinimumHeight(150);
        setCursor(Qt::CrossCursor);
    }

    std::function<void(const QColor&)> colorChanged;

    int hue() const { return m_hue; }

    QColor color() const { return QColor::fromHsvF(m_hue / 360.0, m_sat, m_val); }

    void setColor(const QColor& color)
    {
        if (!color.isValid())
            return;
        const int hue = color.hsvHue();
        if (hue >= 0)
            m_hue = hue;
        m_sat = color.hsvSaturationF();
        m_val = color.valueF();
        update();
    }

    void setHue(int hue)
    {
        hue = std::clamp(hue, 0, 359);
        if (m_hue == hue)
            return;
        m_hue = hue;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath clip;
        clip.addRoundedRect(bounds, 8, 8);
        painter.setClipPath(clip);

        QLinearGradient saturation(0, 0, width(), 0);
        saturation.setColorAt(0.0, Qt::white);
        saturation.setColorAt(1.0, QColor::fromHsv(m_hue, 255, 255));
        painter.fillRect(rect(), saturation);

        QLinearGradient brightness(0, 0, 0, height());
        brightness.setColorAt(0.0, QColor(0, 0, 0, 0));
        brightness.setColorAt(1.0, QColor(0, 0, 0, 255));
        painter.fillRect(rect(), brightness);

        painter.setClipping(false);
        painter.setPen(QPen(QColor(255, 255, 255, 38), 1));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(bounds, 8, 8);

        const QPointF marker(m_sat * (width() - 1), (1.0 - m_val) * (height() - 1));
        painter.setPen(QPen(QColor(0, 0, 0, 170), 3));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(marker, 6, 6);
        painter.setPen(QPen(Qt::white, 1.6));
        painter.drawEllipse(marker, 6, 6);
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton) {
            updateFromPosition(event->position());
            event->accept();
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (event->buttons() & Qt::LeftButton) {
            updateFromPosition(event->position());
            event->accept();
        }
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton)
            updateFromPosition(event->position());
    }

private:
    void updateFromPosition(const QPointF& point)
    {
        m_sat = std::clamp(point.x() / std::max<qreal>(1.0, width() - 1.0), 0.0, 1.0);
        m_val = 1.0 - std::clamp(point.y() / std::max<qreal>(1.0, height() - 1.0), 0.0, 1.0);
        update();
        if (colorChanged)
            colorChanged(color());
    }

    int m_hue = 0;
    qreal m_sat = 0.0;
    qreal m_val = 1.0;
};

// 自绘色相条。
class HueBar : public QWidget {
public:
    explicit HueBar(QWidget* parent = nullptr)
        : QWidget(parent)
    {
        setFixedHeight(18);
        setCursor(Qt::PointingHandCursor);
    }

    std::function<void(int)> hueChanged;

    int hue() const { return m_hue; }

    void setHue(int hue)
    {
        hue = std::clamp(hue, 0, 359);
        if (m_hue == hue)
            return;
        m_hue = hue;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF track = trackRect();
        QLinearGradient gradient(track.topLeft(), track.topRight());
        for (int i = 0; i <= 6; ++i)
            gradient.setColorAt(i / 6.0, QColor::fromHsv((i * 60) % 360, 255, 255));

        painter.setPen(Qt::NoPen);
        painter.setBrush(gradient);
        painter.drawRoundedRect(track, track.height() / 2, track.height() / 2);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(255, 255, 255, 38), 1));
        painter.drawRoundedRect(track, track.height() / 2, track.height() / 2);

        const qreal x = track.left() + (m_hue / 359.0) * track.width();
        const QPointF marker(x, track.center().y());
        painter.setPen(QPen(QColor(0, 0, 0, 150), 2));
        painter.setBrush(QColor::fromHsv(m_hue, 255, 255));
        painter.drawEllipse(marker, 6, 6);
        painter.setPen(QPen(Qt::white, 2));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(marker, 6, 6);
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton) {
            updateFromPosition(event->position().x());
            event->accept();
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (event->buttons() & Qt::LeftButton) {
            updateFromPosition(event->position().x());
            event->accept();
        }
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton)
            updateFromPosition(event->position().x());
    }

private:
    QRectF trackRect() const { return QRectF(rect()).adjusted(8, 3, -8, -3); }

    void updateFromPosition(qreal x)
    {
        const QRectF track = trackRect();
        const qreal ratio =
            std::clamp((x - track.left()) / std::max<qreal>(1.0, track.width()), 0.0, 1.0);
        const int hue = static_cast<int>(std::lround(ratio * 359.0));
        if (hue == m_hue)
            return;
        m_hue = hue;
        update();
        if (hueChanged)
            hueChanged(m_hue);
    }

    int m_hue = 0;
};

// 自绘常用色速选。
class SwatchRow : public QWidget {
public:
    explicit SwatchRow(QWidget* parent = nullptr)
        : QWidget(parent)
    {
        m_colors = {QColor(255, 255, 255), QColor(206, 212, 224), QColor(0, 0, 0),
                    QColor(255, 92, 92),   QColor(255, 159, 67),  QColor(255, 226, 120),
                    QColor(123, 227, 139), QColor(111, 227, 255), QColor(110, 139, 255),
                    QColor(176, 140, 255), QColor(255, 143, 199), QColor(255, 63, 108)};
        setFixedHeight(52);
        setCursor(Qt::PointingHandCursor);
        setMouseTracking(true);
    }

    std::function<void(const QColor&)> selected;

    void setCurrent(const QColor& color)
    {
        m_current = color;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        for (int i = 0; i < m_colors.size(); ++i) {
            const QRectF cell = QRectF(cellRect(i)).adjusted(1, 1, -1, -1);
            painter.setBrush(m_colors.at(i));
            if (m_current.isValid() && m_colors.at(i).rgb() == m_current.rgb()) {
                painter.setPen(QPen(QColor(0x7C, 0x5C, 0xFF), 2));
            } else if (i == m_hover) {
                painter.setPen(QPen(QColor(255, 255, 255, 150), 1.5));
            } else {
                painter.setPen(QPen(QColor(255, 255, 255, 34), 1));
            }
            painter.drawRoundedRect(cell, 6, 6);
        }
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        const int index = indexAt(event->position().toPoint());
        if (index >= 0 && selected)
            selected(m_colors.at(index));
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        const int index = indexAt(event->position().toPoint());
        if (index != m_hover) {
            m_hover = index;
            update();
        }
    }

    void leaveEvent(QEvent* event) override
    {
        if (m_hover != -1) {
            m_hover = -1;
            update();
        }
        QWidget::leaveEvent(event);
    }

private:
    static constexpr int kColumns = 6;
    static constexpr int kCellSize = 22;
    static constexpr int kGap = 8;

    QRect cellRect(int index) const
    {
        const int rows = (m_colors.size() + kColumns - 1) / kColumns;
        const int totalWidth = kColumns * kCellSize + (kColumns - 1) * kGap;
        const int totalHeight = rows * kCellSize + (rows - 1) * kGap;
        const int left = (width() - totalWidth) / 2;
        const int top = (height() - totalHeight) / 2;
        return QRect(left + (index % kColumns) * (kCellSize + kGap),
                     top + (index / kColumns) * (kCellSize + kGap), kCellSize, kCellSize);
    }

    int indexAt(const QPoint& point) const
    {
        for (int i = 0; i < m_colors.size(); ++i) {
            if (cellRect(i).contains(point))
                return i;
        }
        return -1;
    }

    QVector<QColor> m_colors;
    QColor m_current;
    int m_hover = -1;
};

class ColorPickerPopup : public QDialog {
public:
    explicit ColorPickerPopup(const QColor& initial, QWidget* parent = nullptr)
        : QDialog(parent)
        , m_selected(initial.isValid() ? initial : QColor(255, 255, 255))
    {
        setObjectName(QStringLiteral("colorPickerPopup"));
        setWindowTitle(QStringLiteral("选择字幕颜色"));
        setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
        // 不透明实心背景：整块弹窗自带底色，避免圆角外或边缘露出透明镂空。
        setAttribute(Qt::WA_TranslucentBackground, false);
        setAutoFillBackground(true);
        const QColor popupColor = Theme::background().darker(112);
        QPalette popupPalette = palette();
        popupPalette.setColor(QPalette::Window, popupColor);
        setPalette(popupPalette);
        setStyleSheet(QStringLiteral(
            "QDialog#colorPickerPopup { background: %3; border: 1px solid rgba(255,255,255,38); }"
            "QLabel#colorPickerTitle { color: #F2F4FA; font-size: 14px; font-weight: 700; }"
            "QLabel#colorPickerLabel { color: rgba(230,235,246,220); font-size: 12px; }"
            "QLineEdit#hexInput { background: rgba(255,255,255,10); color: #FFFFFF;"
            " border: 1px solid rgba(255,255,255,28); border-radius: 7px; padding: 5px 8px;"
            " selection-background-color: %1; }"
            "QPushButton#colorPickerAction { background: rgba(255,255,255,14); color: #EDEFF5;"
            " border: 1px solid rgba(255,255,255,24); border-radius: 8px; padding: 6px 16px; }"
            "QPushButton#colorPickerAction:hover { background: rgba(255,255,255,26); }"
            "QPushButton#colorPickerPrimary { background: %1; color: white;"
            " border: 1px solid %1; border-radius: 8px; padding: 6px 16px; }"
            "QPushButton#colorPickerPrimary:hover { background: %2; }")
                .arg(Theme::accentHex(), Theme::hoverHex(), popupColor.name()));

        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 16, 18, 18);
        layout->setSpacing(12);

        auto* titleRow = new QHBoxLayout;
        titleRow->setContentsMargins(0, 0, 0, 0);
        auto* title = new QLabel(QStringLiteral("选择字幕颜色"), this);
        title->setObjectName(QStringLiteral("colorPickerTitle"));
        titleRow->addWidget(title);
        titleRow->addStretch(1);
        auto* close = new IconButton(IconButton::Icon::Close, this);
        close->setIconSize(12);
        close->setFixedSize(24, 24);
        connect(close, &QAbstractButton::clicked, this, &QDialog::reject);
        titleRow->addWidget(close);
        layout->addLayout(titleRow);

        m_preview = new QLabel(this);
        m_preview->setFixedHeight(54);
        m_preview->setStyleSheet(QStringLiteral("border: 1px solid rgba(255,255,255,30);"
                                                "border-radius: 9px;"));
        layout->addWidget(m_preview);

        m_plane = new ColorPlane(this);
        m_plane->setFixedHeight(150);
        layout->addWidget(m_plane);

        m_hueBar = new HueBar(this);
        layout->addWidget(m_hueBar);

        m_swatches = new SwatchRow(this);
        layout->addWidget(m_swatches);

        auto* hexRow = new QHBoxLayout;
        hexRow->setContentsMargins(0, 0, 0, 0);
        auto* hexLabel = new QLabel(QStringLiteral("HEX"), this);
        hexLabel->setObjectName(QStringLiteral("colorPickerLabel"));
        m_hex = new QLineEdit(this);
        m_hex->setObjectName(QStringLiteral("hexInput"));
        m_hex->setMaxLength(7);
        m_hex->setAlignment(Qt::AlignCenter);
        m_hex->setValidator(new QRegularExpressionValidator(
            QRegularExpression(QStringLiteral("#?[0-9A-Fa-f]{6}")), m_hex));
        connect(m_hex, &QLineEdit::editingFinished, this, [this] { applyHex(); });
        connect(m_hex, &QLineEdit::returnPressed, this, [this] { applyHex(); });
        hexRow->addWidget(hexLabel);
        hexRow->addWidget(m_hex, 1);
        layout->addLayout(hexRow);

        auto* buttons = new QHBoxLayout;
        buttons->setContentsMargins(0, 0, 0, 0);
        buttons->addStretch(1);
        auto* cancel = new QPushButton(QStringLiteral("取消"), this);
        cancel->setObjectName(QStringLiteral("colorPickerAction"));
        auto* ok = new QPushButton(QStringLiteral("确定"), this);
        ok->setObjectName(QStringLiteral("colorPickerPrimary"));
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        connect(ok, &QPushButton::clicked, this, &QDialog::accept);
        buttons->addWidget(cancel);
        buttons->addWidget(ok);
        layout->addLayout(buttons);

        m_plane->colorChanged = [this](const QColor& color) {
            m_selected = color;
            syncOutput();
        };
        m_hueBar->hueChanged = [this](int hue) {
            m_plane->setHue(hue);
            m_selected = m_plane->color();
            syncOutput();
        };
        m_swatches->selected = [this](const QColor& color) {
            m_selected = color;
            syncAll();
        };

        setFixedWidth(300);
        syncAll();
    }

    QColor selectedColor() const { return m_selected; }

private:
    void syncAll()
    {
        m_plane->setColor(m_selected);
        m_hueBar->setHue(m_plane->hue());
        syncOutput();
    }

    void syncOutput()
    {
        const QSignalBlocker blocker(m_hex);
        m_hex->setText(m_selected.name(QColor::HexRgb).toUpper());
        m_preview->setStyleSheet(
            QStringLiteral("background: %1; border: 1px solid rgba(255,255,255,30);"
                           "border-radius: 9px;")
                .arg(m_selected.name(QColor::HexRgb)));
        m_swatches->setCurrent(m_selected);
    }

    void applyHex()
    {
        QString text = m_hex->text().trimmed();
        if (!text.startsWith(QLatin1Char('#')))
            text.prepend(QLatin1Char('#'));
        const QColor parsed(text);
        if (parsed.isValid()) {
            m_selected = parsed;
            syncAll();
        } else {
            const QSignalBlocker blocker(m_hex);
            m_hex->setText(m_selected.name(QColor::HexRgb).toUpper());
        }
    }

    QColor m_selected;
    ColorPlane* m_plane = nullptr;
    HueBar* m_hueBar = nullptr;
    SwatchRow* m_swatches = nullptr;
    QLabel* m_preview = nullptr;
    QLineEdit* m_hex = nullptr;
};

QColor pickSubtitleColor(const QColor& initial, QWidget* parent)
{
    ColorPickerPopup dialog(initial, parent);
    dialog.adjustSize();
    const QScreen* screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    const QRect screenRect = screen->availableGeometry();
    const QPoint desired = QCursor::pos() - QPoint(dialog.width() / 2, dialog.height());
    dialog.move(std::max(screenRect.left() + 8,
                         std::min(desired.x(), screenRect.right() - dialog.width() - 8)),
                std::max(screenRect.top() + 8,
                         std::min(desired.y(), screenRect.bottom() - dialog.height() - 8)));
    if (dialog.exec() == QDialog::Accepted)
        return dialog.selectedColor();
    return QColor();
}

} // namespace

SettingsPanel::SettingsPanel(QWidget* parent)
    : QFrame(parent)
{
    setWindowFlags(Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    // 仅圆角外保持透明；主体背景由 paintEvent 绘制为不透明色。
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAutoFillBackground(false);
    setObjectName(QStringLiteral("settingsPanel"));
    applyTheme();

    auto* root = new QVBoxLayout(this);
    // 标题栏上方保留 8px 留白。
    root->setContentsMargins(18, 8, 18, 18);
    root->setSpacing(10);

    // 顶部标题栏：统一关闭按钮，各分区不再重复标题；同时作为拖动把手。
    auto* header = new QWidget(this);
    header->setCursor(Qt::OpenHandCursor);
    m_dragHandle = header;
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(0, 0, 0, 0);
    auto* title = new QLabel(QStringLiteral("设置"), header);
    title->setObjectName(QStringLiteral("panelTitle"));
    auto* close = new IconButton(IconButton::Icon::Close, header);
    close->setIconSize(12);
    close->setFixedSize(24, 24);
    connect(close, &QAbstractButton::clicked, this, &QWidget::hide);
    headerLayout->addWidget(title);
    headerLayout->addStretch(1);
    headerLayout->addWidget(close);
    root->addWidget(header);

    // 分区页签：播放设置 / 画面调节 / 字幕设置。
    auto* tabRow = new QHBoxLayout;
    tabRow->setContentsMargins(0, 0, 0, 0);
    tabRow->setSpacing(6);
    const auto addTab = [this, tabRow](Section section, const QString& label) {
        auto* button = new QPushButton(label, this);
        button->setObjectName(QStringLiteral("sectionTab"));
        button->setCheckable(true);
        button->setCursor(Qt::PointingHandCursor);
        connect(button, &QPushButton::clicked, this, [this, section] { setSection(section); });
        m_tabButtons.push_back(button);
        tabRow->addWidget(button, 1);
    };
    addTab(Section::Playback, QStringLiteral("播放设置"));
    addTab(Section::Picture, QStringLiteral("画面调节"));
    addTab(Section::Subtitle, QStringLiteral("字幕设置"));
    root->addLayout(tabRow);

    m_content = new QVBoxLayout;
    m_content->setContentsMargins(0, 0, 0, 0);
    m_content->setSpacing(10);
    root->addLayout(m_content);

    setFixedWidth(300);
}

void SettingsPanel::paintEvent(QPaintEvent* event)
{
    QFrame::paintEvent(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath panel;
    panel.addRoundedRect(bounds, 16, 16);
    painter.fillPath(panel, Theme::background().darker(112));
    painter.setPen(QPen(QColor(255, 255, 255, 32), 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(panel);
}

void SettingsPanel::applyTheme()
{
    setStyleSheet(QStringLiteral(
        "QLabel#panelTitle { color: #F2F4FA; font-size: 14px; font-weight: 700; }"
        "QLabel#panelHint { color: rgba(255,255,255,95); font-size: 11px; }"
        "QLabel#sliderLabel { color: rgba(230,235,246,205); font-size: 12px; }"
        "QLabel#sliderValue { color: rgba(255,255,255,110); font-size: 11px; }"
        "QPushButton#miniAction { background: rgba(255,255,255,12);"
        " border: 1px solid rgba(255,255,255,20); border-radius: 8px;"
        " color: #DCE1EC; padding: 6px 12px; font-size: 12px; }"
        "QPushButton#miniAction:hover { background: rgba(255,255,255,24); }"
        "QPushButton#sectionTab { background: rgba(255,255,255,10);"
        " border: 1px solid rgba(255,255,255,20); border-radius: 8px;"
        " color: #DCE1EC; padding: 5px 0; font-size: 12px; font-weight: 600; }"
        "QPushButton#sectionTab:hover { background: rgba(255,255,255,24); }"
        "QPushButton#sectionTab:checked { background: %1; border-color: %1; color: white; }")
        .arg(Theme::accentHex()));
}

void SettingsPanel::refreshTheme()
{
    applyTheme();
    update();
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
    m_lowMemoryBox = nullptr;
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

void SettingsPanel::showSection(const QPoint& anchor, Section section, const State& state)
{
    m_state = state;
    m_section = section;
    renderSection();

    // 面板高度取三个页签内容高度的最大值并固定下来，切换页签时不再改变尺寸或位置。
    int maxHeight = 0;
    for (Section candidate : {Section::Playback, Section::Picture, Section::Subtitle}) {
        m_section = candidate;
        renderSection();
        if (QLayout* root = layout()) {
            root->invalidate();
            root->activate();
            maxHeight = std::max(maxHeight, root->sizeHint().height());
        }
    }
    m_section = section;
    renderSection();
    if (maxHeight > 0)
        setFixedHeight(maxHeight);

    positionPanel(anchor);
}

void SettingsPanel::setSection(Section section)
{
    if (m_section == section)
        return;
    m_section = section;
    renderSection();
    // 页签切换不重新对准打开位置，保持面板当前位置稳定。
    keepPanelOnScreen();
}

void SettingsPanel::renderSection()
{
    clearContent();
    switch (m_section) {
    case Section::Playback:
        buildPlaybackSection();
        break;
    case Section::Picture:
        buildPictureSection();
        break;
    case Section::Subtitle:
        buildSubtitleSection();
        break;
    }
    updateTabStates();
    appendAbout();
    // 固定高度下把多余空间放在底部，避免内容被拉伸变形。
    m_content->addStretch(1);
}

void SettingsPanel::updateTabStates()
{
    for (int i = 0; i < m_tabButtons.size(); ++i) {
        const QSignalBlocker blocker(m_tabButtons.at(i));
        m_tabButtons.at(i)->setChecked(static_cast<int>(m_section) == i);
    }
}

void SettingsPanel::buildPictureSection()
{
    auto emitPicture = [this] {
        emit pictureChanged(m_state.brightness, m_state.contrast, m_state.saturation);
    };

    m_content->addWidget(makeSliderRow(QStringLiteral("亮度"), -100, 100, m_state.brightness,
                                       QString(), &m_state.brightness,
                                       [emitPicture](int) { emitPicture(); }));
    m_content->addWidget(makeSliderRow(QStringLiteral("对比度"), -100, 100, m_state.contrast,
                                       QString(), &m_state.contrast,
                                       [emitPicture](int) { emitPicture(); }));
    m_content->addWidget(makeSliderRow(QStringLiteral("饱和度"), -100, 100, m_state.saturation,
                                       QString(), &m_state.saturation,
                                       [emitPicture](int) { emitPicture(); }));

    auto* reset = new QPushButton(QStringLiteral("恢复默认"), this);
    reset->setObjectName(QStringLiteral("miniAction"));
    reset->setCursor(Qt::PointingHandCursor);
    connect(reset, &QPushButton::clicked, this, [this] {
        m_state.brightness = 0;
        m_state.contrast = 0;
        m_state.saturation = 0;
        emit pictureChanged(0, 0, 0);
        // 重建当前页签，让滑杆回到默认位置。
        renderSection();
        keepPanelOnScreen();
    });
    m_content->addWidget(reset, 0, Qt::AlignRight);
}

void SettingsPanel::buildSubtitleSection()
{
    auto* visibilityBox = new QCheckBox(QStringLiteral("显示字幕"), this);
    visibilityBox->setChecked(m_state.subtitleEnabled);
    connect(visibilityBox, &QCheckBox::toggled, this, [this](bool checked) {
        m_state.subtitleEnabled = checked;
        emit subtitleVisibilityChanged(checked);
    });
    m_content->addWidget(visibilityBox);

    auto emitAppearance = [this] {
        emit subtitleAppearanceChanged(m_state.subtitleFontScale, m_state.subtitleColor,
                                       m_state.subtitleColorOverride, m_state.subtitlePosition,
                                       m_state.subtitleOffset);
    };

    int scalePercent = static_cast<int>(std::lround(m_state.subtitleFontScale * 100.0));
    m_content->addWidget(makeSliderRow(
        QStringLiteral("字号"), 50, 200, scalePercent, QStringLiteral("%"), &scalePercent,
        [this, emitAppearance](int v) {
            m_state.subtitleFontScale = v / 100.0;
            emitAppearance();
        }));

    auto* positionRow = new QWidget(this);
    auto* positionLayout = new QHBoxLayout(positionRow);
    positionLayout->setContentsMargins(0, 0, 0, 0);
    auto* positionLabel = new QLabel(QStringLiteral("位置"), positionRow);
    positionLabel->setObjectName(QStringLiteral("sliderLabel"));
    auto* combo = new QComboBox(positionRow);
    combo->addItems({QStringLiteral("顶部"), QStringLiteral("居中"), QStringLiteral("底部")});
    combo->setCurrentIndex(std::max(0, std::min(2, m_state.subtitlePosition)));
    connect(combo, &QComboBox::currentIndexChanged, this, [this, emitAppearance](int index) {
        m_state.subtitlePosition = index;
        emitAppearance();
    });
    positionLayout->addWidget(positionLabel);
    positionLayout->addStretch(1);
    positionLayout->addWidget(combo);
    m_content->addWidget(positionRow);

    int offset = static_cast<int>(std::lround(m_state.subtitleOffset));
    m_content->addWidget(makeSliderRow(
        QStringLiteral("垂直偏移"), -50, 50, offset, QStringLiteral("%"), &offset,
        [this, emitAppearance](int v) {
            m_state.subtitleOffset = v;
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
                           "QPushButton:checked { border: 2px solid %2; }")
                .arg(preset.name(), Theme::accentHex()));
        connect(button, &QPushButton::clicked, this, [this, preset, emitAppearance] {
            m_state.subtitleColor = preset;
            m_state.subtitleColorOverride = true;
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
        const QColor chosen = pickSubtitleColor(m_state.subtitleColor, this);
        if (chosen.isValid()) {
            m_state.subtitleColor = chosen;
            m_state.subtitleColorOverride = true;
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
    overrideBox->setChecked(m_state.subtitleColorOverride);
    connect(overrideBox, &QCheckBox::toggled, this, [this, emitAppearance](bool checked) {
        m_state.subtitleColorOverride = checked;
        emitAppearance();
    });
    m_content->addWidget(overrideBox);

    int outline = static_cast<int>(std::lround(m_state.subtitleOutlineScale * 100.0));
    m_content->addWidget(makeSliderRow(
        QStringLiteral("描边粗细"), 0, 30, outline, QStringLiteral("%"), &outline,
        [this](int v) {
            m_state.subtitleOutlineScale = v / 100.0;
            emit subtitleOutlineChanged(m_state.subtitleOutlineScale,
                                        m_state.subtitleOutlineOverride);
        }));

    auto* outlineOverrideBox = new QCheckBox(QStringLiteral("覆盖字幕自带描边"), this);
    outlineOverrideBox->setChecked(m_state.subtitleOutlineOverride);
    connect(outlineOverrideBox, &QCheckBox::toggled, this, [this](bool checked) {
        m_state.subtitleOutlineOverride = checked;
        emit subtitleOutlineChanged(m_state.subtitleOutlineScale,
                                    m_state.subtitleOutlineOverride);
    });
    m_content->addWidget(outlineOverrideBox);

    updateColorButtons();
}

void SettingsPanel::buildPlaybackSection()
{
    auto* hardwareBox = new QCheckBox(QStringLiteral("启用硬件解码"), this);
    hardwareBox->setChecked(m_state.hardwareDecoding);
    connect(hardwareBox, &QCheckBox::toggled, this, [this](bool checked) {
        m_state.hardwareDecoding = checked;
        emit hardwareChanged(checked);
    });
    m_content->addWidget(hardwareBox);

    // 低内存模式：降低解码输出分辨率，收窄帧队列与包队列，显著降低内存占用。
    m_lowMemoryBox = new QCheckBox(QStringLiteral("低内存模式（输出限 1080p）"), this);
    m_lowMemoryBox->setChecked(m_state.lowMemory);
    m_lowMemoryBox->setToolTip(QStringLiteral(
        "解码输出压到 1080p，并减少帧队列、视频包队列与解码线程，显著降低内存占用；"
        "高清源会被放大显示。"));
    connect(m_lowMemoryBox, &QCheckBox::toggled, this, [this](bool checked) {
        m_state.lowMemory = checked;
        emit lowMemoryChanged(checked);
    });
    m_content->addWidget(m_lowMemoryBox);

    auto* introBox = new QCheckBox(QStringLiteral("启动时显示品牌开场动画"), this);
    introBox->setChecked(m_state.showIntro);
    connect(introBox, &QCheckBox::toggled, this, [this](bool checked) {
        m_state.showIntro = checked;
        emit introChanged(checked);
    });
    m_content->addWidget(introBox);

    // 窗口外观：无边框模式与主窗口透明度。
    m_content->addSpacing(4);
    auto* windowLabel = new QLabel(QStringLiteral("窗口外观"), this);
    windowLabel->setObjectName(QStringLiteral("sliderLabel"));
    m_content->addWidget(windowLabel);

    auto* borderlessBox = new QCheckBox(QStringLiteral("无边框模式（沉浸看片）"), this);
    borderlessBox->setChecked(m_state.borderlessMode);
    borderlessBox->setToolTip(QStringLiteral(
        "隐藏标题栏与播放列表，只留画面；窗口尺寸保持不变，"
        "按 Ctrl+Shift+M 或 Esc 回到普通窗口。"));
    connect(borderlessBox, &QCheckBox::toggled, this, [this](bool checked) {
        m_state.borderlessMode = checked;
        emit borderlessModeChanged(checked);
    });
    m_content->addWidget(borderlessBox);

    m_content->addWidget(makeSliderRow(
        QStringLiteral("窗口透明度"), 30, 100, m_state.windowOpacity, QStringLiteral("%"),
        &m_state.windowOpacity,
        [this](int v) { emit windowOpacityChanged(v); }));

    auto* hint = new QLabel(
        QStringLiteral("优先使用 D3D11VA / VideoToolbox / VAAPI，失败时自动回退软件解码。"
                       "切换后会重新载入当前视频。"),
        this);
    hint->setObjectName(QStringLiteral("panelHint"));
    hint->setWordWrap(true);
    m_content->addWidget(hint);

    // 颜色主题：只换强调色体系，深色底保持不变。
    m_content->addSpacing(4);
    auto* themeLabel = new QLabel(QStringLiteral("颜色主题"), this);
    themeLabel->setObjectName(QStringLiteral("sliderLabel"));
    m_content->addWidget(themeLabel);

    auto* themeRow = new QWidget(this);
    auto* themeLayout = new QHBoxLayout(themeRow);
    themeLayout->setContentsMargins(0, 2, 0, 0);
    themeLayout->setSpacing(9);
    auto* themeGroup = new QButtonGroup(themeRow);
    themeGroup->setExclusive(true);
    for (Theme::Palette palette : Theme::palettes()) {
        auto* swatch = new QPushButton(themeRow);
        swatch->setFixedSize(24, 24);
        swatch->setCursor(Qt::PointingHandCursor);
        swatch->setCheckable(true);
        swatch->setToolTip(Theme::paletteName(palette));
        swatch->setStyleSheet(
            QStringLiteral("QPushButton { background: qlineargradient(x1:0, y1:0, x2:1, y2:1,"
                           " stop:0 %1, stop:1 %2); border-radius: 12px;"
                           " border: 2px solid rgba(255,255,255,28); }"
                           "QPushButton:hover { border-color: rgba(255,255,255,90); }"
                           "QPushButton:checked { border: 2px solid #FFFFFF; }")
                .arg(Theme::paletteAccent(palette).name(),
                     Theme::paletteSecondary(palette).name()));
        const QString id = Theme::paletteId(palette);
        swatch->setChecked(id == m_state.themeId);
        connect(swatch, &QPushButton::clicked, this, [this, id] {
            m_state.themeId = id;
            emit themeSelected(id);
        });
        themeGroup->addButton(swatch);
        themeLayout->addWidget(swatch);
    }

    // 自定义主题色：点击取色后立即应用，选择结果由外层保存。
    const auto swatchStyle = [](const QString& stops) {
        return QStringLiteral("QPushButton { background: qlineargradient(x1:0, y1:0, x2:1, y2:1,"
                              " %1); border-radius: 12px;"
                              " border: 2px solid rgba(255,255,255,28); }"
                              "QPushButton:hover { border-color: rgba(255,255,255,90); }"
                              "QPushButton:checked { border: 2px solid #FFFFFF; }")
            .arg(stops);
    };
    const auto customStops = [](const QColor& color) {
        return QStringLiteral("stop:0 %1, stop:1 %2")
            .arg(color.lighter(140).name(), color.darker(115).name());
    };
    const bool customActive = m_state.themeId == QLatin1String("custom");
    auto* customSwatch = new QPushButton(themeRow);
    customSwatch->setFixedSize(24, 24);
    customSwatch->setCursor(Qt::PointingHandCursor);
    customSwatch->setCheckable(true);
    customSwatch->setToolTip(QStringLiteral("自定义主题色…"));
    customSwatch->setStyleSheet(
        customActive && m_state.customThemeColor.isValid()
            ? swatchStyle(customStops(m_state.customThemeColor))
            : swatchStyle(QStringLiteral("stop:0 #FF5F6D, stop:0.25 #FFC371, stop:0.5 #47E5BC,"
                                         " stop:0.75 #4A9BFF, stop:1 #B46BFF")));
    customSwatch->setChecked(customActive);
    connect(customSwatch, &QPushButton::clicked, this, [this, customSwatch, swatchStyle,
                                                         customStops] {
        const QColor initial = m_state.customThemeColor.isValid() ? m_state.customThemeColor
                                                                  : Theme::accent();
        const QColor chosen = pickSubtitleColor(initial, this);
        if (!chosen.isValid()) {
            customSwatch->setChecked(m_state.themeId == QLatin1String("custom"));
            return;
        }
        m_state.themeId = QStringLiteral("custom");
        m_state.customThemeColor = chosen;
        customSwatch->setStyleSheet(swatchStyle(customStops(chosen)));
        customSwatch->setChecked(true);
        emit customThemeSelected(chosen);
    });
    themeGroup->addButton(customSwatch);
    themeLayout->addWidget(customSwatch);
    themeLayout->addStretch(1);
    m_content->addWidget(themeRow);

    auto* themeHint = new QLabel(
        QStringLiteral("主题色会应用到按钮、滑杆与选中态；点右侧彩色圆点可自定义颜色。"), this);
    themeHint->setObjectName(QStringLiteral("panelHint"));
    themeHint->setWordWrap(true);
    m_content->addWidget(themeHint);

    if (FileAssociations::isSupported()) {
        auto* assocBox = new QCheckBox(QStringLiteral("关联常见视频格式"), this);
        assocBox->setChecked(FileAssociations::isAssociated());
        auto* assocHint = new QLabel(
            QStringLiteral("支持 mp4、mkv、avi、flv、mov、ts、m2ts、webm、rmvb 等格式。"
                           "若双击仍由其他程序打开，请在 Windows「默认应用」中切换。"),
            this);
        assocHint->setObjectName(QStringLiteral("panelHint"));
        assocHint->setWordWrap(true);
        connect(assocBox, &QCheckBox::toggled, this, [assocBox, assocHint](bool checked) {
            QString error;
            const bool ok = checked ? FileAssociations::associateAll(&error)
                                    : FileAssociations::disassociateAll(&error);
            if (!ok) {
                const QSignalBlocker blocker(assocBox);
                assocBox->setChecked(!checked);
                assocHint->setText(error.isEmpty()
                                       ? QStringLiteral("操作失败，请稍后重试。")
                                       : error);
                return;
            }
            assocHint->setText(checked
                                   ? QStringLiteral("已关联常见视频格式，双击文件即可播放。")
                                   : QStringLiteral("已取消文件关联。"));
        });
        m_content->addWidget(assocBox);
        m_content->addWidget(assocHint);

        auto* openDefaults = new QPushButton(QStringLiteral("系统默认应用设置…"), this);
        openDefaults->setObjectName(QStringLiteral("miniAction"));
        openDefaults->setCursor(Qt::PointingHandCursor);
        connect(openDefaults, &QPushButton::clicked, this, [] {
            QDesktopServices::openUrl(QUrl(QStringLiteral("ms-settings:defaultapps")));
        });
        m_content->addWidget(openDefaults, 0, Qt::AlignRight);
    }
}

void SettingsPanel::updateColorButtons()
{
    for (QPushButton* button : m_colorButtons) {
        const QString style = button->styleSheet();
        const bool matches =
            style.contains(m_state.subtitleColor.name(), Qt::CaseInsensitive);
        button->setChecked(matches);
    }
}

void SettingsPanel::positionPanel(const QPoint& anchor)
{
    adjustSize();
    // 默认居中到 anchor 所在屏幕，而不是贴住鼠标点击位置。
    const QScreen* screen = QGuiApplication::screenAt(anchor);
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    const QRect screenRect = screen->availableGeometry();
    const int x = screenRect.center().x() - width() / 2;
    // 竖直方向默认偏上：标题栏靠近屏幕上方，面板不再压在画面正中。
    constexpr int topGap = 72;   // 标题栏与屏幕上沿的距离
    constexpr int margin = 8;    // 贴边时的最小留白
    int y = screenRect.top() + topGap;
    if (y + height() > screenRect.bottom() - margin) {
        // 面板过高放不下时先贴住下沿，仍放不下才退回竖直居中。
        y = screenRect.bottom() - height() - margin;
        if (y < screenRect.top() + margin)
            y = screenRect.center().y() - height() / 2;
    }
    move(x, y);
    show();
    raise();
}

void SettingsPanel::keepPanelOnScreen()
{
    adjustSize();
    const QScreen* screen = QGuiApplication::screenAt(geometry().center());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    const QRect screenRect = screen->availableGeometry();
    const QPoint current = pos();
    const int x = std::max(screenRect.left() + 8,
                           std::min(current.x(), screenRect.right() - width() - 8));
    const int y = std::max(screenRect.top() + 8,
                           std::min(current.y(), screenRect.bottom() - height() - 8));
    move(x, y);
}

void SettingsPanel::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        if (m_dragHandle)
            m_dragHandle->setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QFrame::mousePressEvent(event);
}

void SettingsPanel::mouseMoveEvent(QMouseEvent* event)
{
    if (m_dragging && (event->buttons() & Qt::LeftButton)) {
        move(event->globalPosition().toPoint() - m_dragOffset);
        event->accept();
        return;
    }
    QFrame::mouseMoveEvent(event);
}

void SettingsPanel::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_dragging && event->button() == Qt::LeftButton) {
        m_dragging = false;
        if (m_dragHandle)
            m_dragHandle->setCursor(Qt::OpenHandCursor);
        keepPanelOnScreen();
        event->accept();
        return;
    }
    QFrame::mouseReleaseEvent(event);
}
