#pragma once

#include <QColor>
#include <QFrame>
#include <QVector>

#include <functional>

class QVBoxLayout;
class QLabel;

class SettingsPanel : public QFrame {
    Q_OBJECT

public:
    explicit SettingsPanel(QWidget* parent = nullptr);

    // 主题切换后重建弹层底色。
    void refreshTheme();

    void showPicture(const QPoint& anchor, int brightness, int contrast, int saturation);
    void showSubtitle(const QPoint& anchor, double fontScale, const QColor& color,
                      bool colorOverride, int position, double offsetPercent,
                      bool enabled, double outlineScale, bool outlineOverride);
    void showGeneral(const QPoint& anchor, bool hardware, bool showIntro,
                     const QString& themeId);

signals:
    void pictureChanged(int brightness, int contrast, int saturation);
    void subtitleAppearanceChanged(double fontScale, const QColor& color, bool colorOverride,
                                   int position, double offsetPercent);
    void subtitleVisibilityChanged(bool enabled);
    void subtitleOutlineChanged(double scale, bool overrideEnabled);
    void hardwareChanged(bool enabled);
    void introChanged(bool enabled);
    // 颜色主题：id 对应 Theme::paletteId。
    void themeSelected(const QString& id);

private:
    void applyTheme();
    void clearContent();
    void positionPanel(const QPoint& anchor);
    QWidget* makeSliderRow(const QString& label, int minimum, int maximum, int value,
                           const QString& suffix, int* currentValue,
                           const std::function<void(int)>& onChange);
    QWidget* makeSectionTitle(const QString& text);
    void appendAbout();
    void updateColorButtons();

    QVBoxLayout* m_content = nullptr;
    QVector<class QPushButton*> m_colorButtons;
    QColor m_color = QColor(255, 255, 255);
    double m_fontScale = 1.0;
    bool m_colorOverride = false;
    int m_position = 2;
    double m_offset = 0.0;
    bool m_enabled = true;
    double m_outlineScale = 0.09;
    bool m_outlineOverride = false;
    int m_brightness = 0;
    int m_contrast = 0;
    int m_saturation = 0;
};
