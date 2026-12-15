#pragma once

#include <QColor>
#include <QFrame>
#include <QPoint>
#include <QString>
#include <QVector>

class QMouseEvent;
class QPaintEvent;

#include <functional>

class QLabel;
class QPushButton;
class QCheckBox;
class QVBoxLayout;

class SettingsPanel : public QFrame {
    Q_OBJECT

public:
    // 设置面板内的分区，与顶部页签一一对应。
    enum class Section { Playback = 0, Picture, Subtitle };

    // 打开面板所需的完整状态：切换页签时各分区都从这里取值。
    struct State {
        bool hardwareDecoding = true;
        // 低内存模式：限制解码输出分辨率并收窄帧队列 / 包队列，设置项持久化在 video/lowMemory。
        bool lowMemory = false;
        bool showIntro = false;
        QString themeId;
        QColor customThemeColor;
        int brightness = 0;
        int contrast = 0;
        int saturation = 0;
        double subtitleFontScale = 1.0;
        QColor subtitleColor = QColor(255, 255, 255);
        bool subtitleColorOverride = false;
        int subtitlePosition = 2;
        double subtitleOffset = 0.0;
        bool subtitleEnabled = true;
        double subtitleOutlineScale = 0.09;
        bool subtitleOutlineOverride = false;
        // 窗口形态：无边框模式与主窗口不透明度（百分比）。
        bool borderlessMode = false;
        int windowOpacity = 100;
    };

    explicit SettingsPanel(QWidget* parent = nullptr);

    // 主题切换后重建弹层底色。
    void refreshTheme();

    // 打开设置面板并切到指定分区：面板默认在 anchor 所在屏幕居中显示。
    void showSection(const QPoint& anchor, Section section, const State& state);

protected:
    void paintEvent(QPaintEvent* event) override;
    // 面板无边框，按住非交互区域即可拖动。
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

signals:
    void pictureChanged(int brightness, int contrast, int saturation);
    void subtitleAppearanceChanged(double fontScale, const QColor& color, bool colorOverride,
                                   int position, double offsetPercent);
    void subtitleVisibilityChanged(bool enabled);
    void subtitleOutlineChanged(double scale, bool overrideEnabled);
    void hardwareChanged(bool enabled);
    void lowMemoryChanged(bool enabled);
    void introChanged(bool enabled);
    // 颜色主题：id 对应 Theme::paletteId。
    void themeSelected(const QString& id);
    // 自定义主题色：用户在取色面板选定后发出。
    void customThemeSelected(const QColor& color);
    // 无边框模式与主窗口不透明度。
    void borderlessModeChanged(bool enabled);
    void windowOpacityChanged(int percent);

private:
    void applyTheme();
    void clearContent();
    // 面板内切换页签：重建内容，但保持面板位置与尺寸不变。
    void setSection(Section section);
    void renderSection();
    void buildPlaybackSection();
    void buildPictureSection();
    void buildSubtitleSection();
    void updateTabStates();
    void positionPanel(const QPoint& anchor);
    void keepPanelOnScreen();
    QWidget* makeSliderRow(const QString& label, int minimum, int maximum, int value,
                           const QString& suffix, int* currentValue,
                           const std::function<void(int)>& onChange);
    void appendAbout();
    void updateColorButtons();

    QVBoxLayout* m_content = nullptr;
    QCheckBox* m_lowMemoryBox = nullptr;
    QVector<QPushButton*> m_tabButtons;
    QVector<QPushButton*> m_colorButtons;
    Section m_section = Section::Playback;
    QPoint m_dragOffset;
    bool m_dragging = false;
    QWidget* m_dragHandle = nullptr;
    State m_state;
};
