#include "ui/Theme.h"

#include <QApplication>
#include <QFont>
#include <QPalette>

namespace Theme {

QColor accent() { return QColor(0x7C, 0x5C, 0xFF); }
QColor accentSecondary() { return QColor(0x35, 0xCF, 0xFF); }
QColor background() { return QColor(0x0B, 0x0D, 0x12); }
QColor surface() { return QColor(0x14, 0x16, 0x1D); }
QColor textPrimary() { return QColor(0xEC, 0xEF, 0xF7); }
QColor textSecondary() { return QColor(0x93, 0x99, 0xA8); }
QColor border() { return QColor(255, 255, 255, 26); }

QString styleSheet()
{
    return QStringLiteral(R"(
* {
    outline: none;
}
QWidget {
    color: #ECF0F7;
    selection-background-color: #7C5CFF;
    selection-color: #FFFFFF;
}
QLabel {
    background: transparent;
}
QToolTip {
    background-color: #1B1E27;
    color: #ECF0F7;
    border: 1px solid rgba(255,255,255,22);
    border-radius: 8px;
    padding: 6px 10px;
    font-size: 12px;
}
QMenu {
    background-color: #171A22;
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
    background-color: rgba(124, 92, 255, 60);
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
    background: #1D202A;
    border: 1px solid rgba(255,255,255,22);
    border-radius: 8px;
    padding: 6px 28px 6px 10px;
    min-height: 20px;
    color: #E6E9F2;
}
QComboBox:hover {
    border-color: rgba(124,92,255,130);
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
    background: #1B1E27;
    border: 1px solid rgba(255,255,255,22);
    border-radius: 8px;
    padding: 4px;
    color: #E6E9F2;
    selection-background-color: rgba(124,92,255,70);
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
    background: #1B1E27;
}
QCheckBox::indicator:checked {
    background: #7C5CFF;
    border-color: #7C5CFF;
}
QPushButton {
    background: #222633;
    color: #E6E9F2;
    border: 1px solid rgba(255,255,255,22);
    border-radius: 10px;
    padding: 8px 18px;
    font-size: 13px;
}
QPushButton:hover {
    background: #2A2F3E;
}
QPushButton:pressed {
    background: #1B1F29;
}
QPushButton#accentButton {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #7C5CFF, stop:1 #4B8BFF);
    border: none;
    color: white;
    font-weight: 600;
}
QPushButton#accentButton:hover {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #8B6EFF, stop:1 #5B98FF);
}
QSlider::groove:horizontal {
    height: 4px;
    background: rgba(255,255,255,28);
    border-radius: 2px;
}
QSlider::sub-page:horizontal {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #7C5CFF, stop:1 #35CFFF);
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
    background: #1B1E27;
    border: 1px solid rgba(255,255,255,22);
    border-radius: 8px;
    padding: 6px 10px;
    color: #E6E9F2;
}
QListView, QTreeView, QTableView {
    background: #141720;
    color: #DCE0EA;
    border: none;
}
QHeaderView::section {
    background: #1B1E27;
    color: #9AA1B2;
    border: none;
    padding: 6px;
}
)");
}

void apply(QApplication& app)
{
    app.setStyle(QStringLiteral("Fusion"));

    QPalette palette;
    palette.setColor(QPalette::Window, background());
    palette.setColor(QPalette::WindowText, textPrimary());
    palette.setColor(QPalette::Base, surface());
    palette.setColor(QPalette::AlternateBase, QColor(0x1B, 0x1E, 0x27));
    palette.setColor(QPalette::Text, textPrimary());
    palette.setColor(QPalette::Button, surface());
    palette.setColor(QPalette::ButtonText, textPrimary());
    palette.setColor(QPalette::Highlight, accent());
    palette.setColor(QPalette::HighlightedText, Qt::white);
    palette.setColor(QPalette::ToolTipBase, QColor(0x1B, 0x1E, 0x27));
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
