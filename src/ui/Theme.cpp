#include "ui/Theme.h"

#include <QApplication>
#include <QMenu>
#include <QFont>
#include <QPalette>

namespace Theme {

namespace {

struct PaletteColors {
    QColor accent;
    QColor secondary;
    QColor deep;
};

const PaletteColors& colorsFor(Palette palette)
{
    static const PaletteColors violet{QColor(0x7C, 0x5C, 0xFF), QColor(0x35, 0xCF, 0xFF),
                                      QColor(0x4B, 0x8B, 0xFF)};
    static const PaletteColors ocean{QColor(0x2F, 0x8B, 0xFF), QColor(0x3F, 0xE0, 0xFF),
                                     QColor(0x1F, 0x6B, 0xE8)};
    static const PaletteColors emerald{QColor(0x22, 0xC5, 0x5E), QColor(0x5E, 0xEA, 0xD4),
                                       QColor(0x0E, 0xA3, 0x7A)};
    static const PaletteColors sunset{QColor(0xFF, 0x8A, 0x3D), QColor(0xFF, 0xC2, 0x4D),
                                      QColor(0xF0, 0x5E, 0x3C)};
    static const PaletteColors rose{QColor(0xFF, 0x6F, 0xA5), QColor(0xC8, 0x6D, 0xD7),
                                    QColor(0xE8, 0x55, 0x8E)};
    static const PaletteColors graphite{QColor(0x8A, 0x93, 0xA6), QColor(0xC4, 0xCB, 0xD9),
                                        QColor(0x6B, 0x72, 0x80)};
    switch (palette) {
    case Palette::Ocean:
        return ocean;
    case Palette::Emerald:
        return emerald;
    case Palette::Sunset:
        return sunset;
    case Palette::Rose:
        return rose;
    case Palette::Graphite:
        return graphite;
    case Palette::Violet:
    default:
        return violet;
    }
}

Palette g_palette = Palette::Violet;
// 用户自定义主题色；无效颜色表示未启用。
QColor g_customAccent;

// 由自定义主题色派生出渐变的收尾色：偏移色相并调整明度。
// 灰色（无色相）时退化为单纯的明暗变化。
QColor deriveAccent(const QColor& base, int hueShift, int valueShift)
{
    const int hue = base.hsvHue();
    if (hue < 0)
        return valueShift >= 0 ? base.lighter(140) : base.darker(135);
    return QColor::fromHsv((hue + hueShift + 360) % 360, base.hsvSaturation(),
                           qBound(0, base.value() + valueShift, 255));
}

// 在深色基底上混入一定比例的主题强调色，得到随主题轻微变色的窗口底色。
QColor tinted(const QColor& base, qreal ratio)
{
    const QColor accentColor = accent();
    auto mix = [ratio](int baseValue, int accentValue) {
        return qRound(baseValue + (accentValue - baseValue) * ratio);
    };
    return QColor(mix(base.red(), accentColor.red()), mix(base.green(), accentColor.green()),
                  mix(base.blue(), accentColor.blue()));
}

} // namespace

QList<Palette> palettes()
{
    return {Palette::Violet,  Palette::Ocean, Palette::Emerald,
            Palette::Sunset,  Palette::Rose,  Palette::Graphite};
}

QString paletteId(Palette palette)
{
    switch (palette) {
    case Palette::Ocean:
        return QStringLiteral("ocean");
    case Palette::Emerald:
        return QStringLiteral("emerald");
    case Palette::Sunset:
        return QStringLiteral("sunset");
    case Palette::Rose:
        return QStringLiteral("rose");
    case Palette::Graphite:
        return QStringLiteral("graphite");
    case Palette::Violet:
    default:
        return QStringLiteral("violet");
    }
}

Palette paletteFromId(const QString& id)
{
    for (Palette palette : palettes()) {
        if (paletteId(palette) == id)
            return palette;
    }
    return Palette::Violet;
}

QString paletteName(Palette palette)
{
    switch (palette) {
    case Palette::Ocean:
        return QStringLiteral("极光蓝");
    case Palette::Emerald:
        return QStringLiteral("翡翠绿");
    case Palette::Sunset:
        return QStringLiteral("日落橙");
    case Palette::Rose:
        return QStringLiteral("樱粉");
    case Palette::Graphite:
        return QStringLiteral("石墨灰");
    case Palette::Violet:
    default:
        return QStringLiteral("幻紫");
    }
}

Palette currentPalette() { return g_palette; }

void setPalette(Palette palette) { g_palette = palette; }

void setCustomAccent(const QColor& color) { g_customAccent = color.isValid() ? color : QColor(); }

QColor customAccent() { return g_customAccent; }

bool isCustomAccent() { return g_customAccent.isValid(); }

QString currentThemeId()
{
    return isCustomAccent() ? QStringLiteral("custom") : paletteId(g_palette);
}

QColor accent()
{
    if (g_customAccent.isValid())
        return g_customAccent;
    return colorsFor(g_palette).accent;
}

QColor accentSecondary()
{
    if (g_customAccent.isValid())
        return deriveAccent(g_customAccent, 32, 35);
    return colorsFor(g_palette).secondary;
}

QColor accentDeep()
{
    if (g_customAccent.isValid())
        return deriveAccent(g_customAccent, -18, -50);
    return colorsFor(g_palette).deep;
}

QColor paletteAccent(Palette palette) { return colorsFor(palette).accent; }
QColor paletteSecondary(Palette palette) { return colorsFor(palette).secondary; }

QString accentHex() { return accent().name(); }
QString secondaryHex() { return accentSecondary().name(); }
QString deepHex() { return accentDeep().name(); }
QString hoverHex() { return accent().lighter(112).name(); }

QString colorRgba(const QColor& color, int alpha)
{
    return QStringLiteral("rgba(%1,%2,%3,%4)")
        .arg(color.red())
        .arg(color.green())
        .arg(color.blue())
        .arg(alpha);
}

QColor background() { return tinted(QColor(0x0B, 0x0D, 0x12), 0.10); }
QColor surface() { return tinted(QColor(0x14, 0x16, 0x1D), 0.10); }
QColor elevated() { return tinted(QColor(0x1B, 0x1E, 0x27), 0.10); }
QColor field() { return tinted(QColor(0x10, 0x12, 0x18), 0.08); }
QColor control() { return tinted(QColor(0x22, 0x26, 0x33), 0.07); }
QColor textPrimary() { return QColor(0xEC, 0xEF, 0xF7); }
QColor textSecondary() { return QColor(0x93, 0x99, 0xA8); }
QColor border() { return QColor(255, 255, 255, 26); }

QString styleSheet()
{
    const QColor accentColor = accent();
    return QStringLiteral(R"(
* {
    outline: none;
}
QWidget {
    color: #ECF0F7;
    selection-background-color: %1;
    selection-color: #FFFFFF;
}
QLabel {
    background: transparent;
}
QToolTip {
    background-color: %9;
    color: #ECF0F7;
    border: 1px solid rgba(255,255,255,22);
    border-radius: 8px;
    padding: 6px 10px;
    font-size: 12px;
}
QMenu {
    background-color: %9;
    border: 1px solid rgba(255,255,255,24);
    border-radius: 12px;
    padding: 8px;
}
QMenu::item {
    color: #DCE0EA;
    padding: 8px 30px 8px 12px;
    border-radius: 8px;
    margin: 1px 2px;
    font-size: 13px;
}
QMenu::item:selected {
    background-color: %6;
    color: #FFFFFF;
}
QMenu::item:disabled {
    color: #5F6473;
}
QMenu::separator {
    height: 1px;
    background: rgba(255,255,255,18);
    margin: 6px 10px;
}
QMenu::indicator {
    width: 14px;
    height: 14px;
}
QScrollBar:vertical {
    background: transparent;
    width: 8px;
    margin: 4px 2px 4px 2px;
}
QScrollBar::handle:vertical {
    background: rgba(255,255,255,35);
    min-height: 28px;
    border-radius: 4px;
}
QScrollBar::handle:vertical:hover {
    background: rgba(255,255,255,60);
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0px;
}
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
    background: transparent;
}
QScrollBar:horizontal {
    background: transparent;
    height: 8px;
}
QScrollBar::handle:horizontal {
    background: rgba(255,255,255,35);
    min-width: 28px;
    border-radius: 4px;
}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
    width: 0px;
}
QComboBox {
    background: %9;
    border: 1px solid rgba(255,255,255,22);
    border-radius: 8px;
    padding: 6px 28px 6px 10px;
    min-height: 20px;
    color: #E6E9F2;
}
QComboBox:hover {
    border-color: %7;
}
QComboBox::drop-down {
    border: none;
    width: 24px;
}
QComboBox::down-arrow {
    image: none;
    width: 0px;
    height: 0px;
    border-left: 4px solid transparent;
    border-right: 4px solid transparent;
    border-top: 5px solid #9AA1B2;
    margin-right: 8px;
}
QComboBox QAbstractItemView {
    background: %9;
    border: 1px solid rgba(255,255,255,22);
    border-radius: 8px;
    padding: 4px;
    color: #E6E9F2;
    selection-background-color: %8;
}
QCheckBox {
    color: #DCE0EA;
    spacing: 8px;
}
QCheckBox::indicator {
    width: 16px;
    height: 16px;
    border-radius: 5px;
    border: 1px solid rgba(255,255,255,45);
    background: %9;
}
QCheckBox::indicator:checked {
    background: %1;
    border-color: %1;
}
QPushButton {
    background: %10;
    color: #E6E9F2;
    border: 1px solid rgba(255,255,255,22);
    border-radius: 10px;
    padding: 8px 18px;
    font-size: 13px;
}
QPushButton:hover {
    background: %11;
}
QPushButton:pressed {
    background: %12;
}
QPushButton#accentButton {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 %1, stop:1 %3);
    border: none;
    color: white;
    font-weight: 600;
}
QPushButton#accentButton:hover {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 %4, stop:1 %5);
}
QSlider::groove:horizontal {
    height: 4px;
    background: rgba(255,255,255,28);
    border-radius: 2px;
}
QSlider::sub-page:horizontal {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 %1, stop:1 %2);
    border-radius: 2px;
}
QSlider::handle:horizontal {
    background: #FFFFFF;
    width: 14px;
    height: 14px;
    margin: -5px 0;
    border-radius: 7px;
}
QSlider::handle:horizontal:hover {
    background: #FFFFFF;
    width: 16px;
    height: 16px;
    margin: -6px 0;
    border-radius: 8px;
}
QLineEdit {
    background: %9;
    border: 1px solid rgba(255,255,255,22);
    border-radius: 8px;
    padding: 6px 10px;
    color: #E6E9F2;
}
QListView, QTreeView, QTableView {
    background: %13;
    color: #DCE0EA;
    border: none;
}
QHeaderView::section {
    background: %9;
    color: #9AA1B2;
    border: none;
    padding: 6px;
}
QWidget#windowRoot {
    background: %14;
}
QWidget#body {
    background: %15;
}
)")
        .arg(accentHex(), secondaryHex(), deepHex(), hoverHex(), accentDeep().lighter(112).name(),
             colorRgba(accentColor, 60), colorRgba(accentColor, 130), colorRgba(accentColor, 70),
             elevated().name())
        .arg(control().name(), control().lighter(112).name(), control().darker(112).name(),
             field().name(), background().name(), background().darker(125).name());
}

void prepareMenu(QMenu& menu)
{
    menu.setAttribute(Qt::WA_TranslucentBackground, true);
    menu.setAutoFillBackground(false);
}

void apply(QApplication& app)
{
    app.setStyle(QStringLiteral("Fusion"));

    QPalette palette;
    palette.setColor(QPalette::Window, background());
    palette.setColor(QPalette::WindowText, textPrimary());
    palette.setColor(QPalette::Base, surface());
    palette.setColor(QPalette::AlternateBase, elevated());
    palette.setColor(QPalette::Text, textPrimary());
    palette.setColor(QPalette::Button, surface());
    palette.setColor(QPalette::ButtonText, textPrimary());
    palette.setColor(QPalette::Highlight, accent());
    palette.setColor(QPalette::HighlightedText, Qt::white);
    palette.setColor(QPalette::ToolTipBase, elevated());
    palette.setColor(QPalette::ToolTipText, textPrimary());
    palette.setColor(QPalette::PlaceholderText, QColor(0x6E, 0x75, 0x86));
    app.setPalette(palette);

    QFont font = app.font();
    font.setFamilies(QStringList{QStringLiteral("Segoe UI"),
                                 QStringLiteral("Microsoft YaHei UI"),
                                 QStringLiteral("PingFang SC"),
                                 QStringLiteral("Noto Sans CJK SC"),
                                 QStringLiteral("Noto Sans")});
    font.setPointSizeF(9.5);
    app.setFont(font);

    app.setStyleSheet(styleSheet());
}

} // namespace Theme
