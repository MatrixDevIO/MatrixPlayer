#pragma once

#include <QColor>
#include <QList>
#include <QString>

class QApplication;
class QMenu;

namespace Theme {

// 颜色主题只换「强调色」体系：按钮 / 滑杆 / 选中态 / 光晕跟随主题，
// 深色背景与文字层级保持不变，避免整套明暗主题带来的对比度问题。
enum class Palette {
    Violet,
    Ocean,
    Emerald,
    Sunset,
    Rose,
    Graphite,
};

QList<Palette> palettes();
QString paletteId(Palette palette);
Palette paletteFromId(const QString& id);
QString paletteName(Palette palette);
Palette currentPalette();
void setPalette(Palette palette);

// 自定义主题色：设置后强调色体系由该颜色派生；传入无效颜色则取消自定义。
void setCustomAccent(const QColor& color);
QColor customAccent();
bool isCustomAccent();
// 当前主题标识：自定义时为 "custom"，否则为 paletteId。
QString currentThemeId();

QColor accent();
QColor accentSecondary();
// 任取某个主题的代表色（设置面板画主题小球用），不影响当前主题。
QColor paletteAccent(Palette palette);
QColor paletteSecondary(Palette palette);
// 强调色渐变的收尾色（比 accent 更深 / 更饱和），用于按钮与滑杆渐变。
QColor accentDeep();

// 供对话框内联样式表拼接使用（十六进制 / 悬停色）。
QString accentHex();
QString secondaryHex();
QString deepHex();
QString hoverHex();

QColor background();
QColor surface();
QColor textPrimary();
QColor textSecondary();
QColor border();

// 窗口底色体系：在深色基底上按比例混入主题色，界面随主题整体轻微变色。
// background 主窗口 / surface 面板与对话框 / elevated 菜单与弹层 /
// field 列表与输入底色 / control 中性按钮。
QColor elevated();
QColor field();
QColor control();
// rgba(…) 字符串，供内联样式表拼接。
QString colorRgba(const QColor& color, int alpha);

// QColor 没有 withAlpha，返回改过透明度的副本。
inline QColor withAlpha(const QColor& color, int alpha)
{
    QColor result = color;
    result.setAlpha(alpha);
    return result;
}

QString styleSheet();
void prepareMenu(QMenu& menu);
void apply(QApplication& app);

} // namespace Theme
