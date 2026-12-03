#pragma once

#include <QColor>
#include <QRectF>
#include <QWidget>

class SubtitleService;

// Transparent overlay painted on top of the video widget.  It draws the
// currently active subtitle events with outline / ASS style support.
class SubtitleOverlay : public QWidget {
    Q_OBJECT

public:
    explicit SubtitleOverlay(SubtitleService* service, QWidget* parent = nullptr);

    void setTime(double seconds);
    void setVideoAspect(double aspect);

    void setFontScale(double scale);
    void setTextColor(const QColor& color);
    void setColorOverride(bool enabled);
    void setPositionMode(int mode); // 0 top, 1 middle, 2 bottom
    void setVerticalOffset(double percent); // -50 .. 50
    void setEnabled(bool enabled);
    void setOutlineScale(double scale); // outline width relative to font size
    void setOutlineOverride(bool enabled);

    double fontScale() const { return m_fontScale; }
    QColor textColor() const { return m_textColor; }
    bool colorOverride() const { return m_colorOverride; }
    int positionMode() const { return m_positionMode; }
    double verticalOffset() const { return m_verticalOffset; }
    bool isEnabled() const { return m_enabled; }
    double outlineScale() const { return m_outlineScale; }
    bool outlineOverride() const { return m_outlineOverride; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QRectF videoRect() const;

    SubtitleService* m_service = nullptr;
    double m_time = 0.0;
    double m_videoAspect = 16.0 / 9.0;
    double m_fontScale = 1.0;
    QColor m_textColor = QColor(255, 255, 255);
    bool m_colorOverride = false;
    int m_positionMode = 2;
    double m_verticalOffset = 0.0;
    bool m_enabled = true;
    double m_outlineScale = 0.09;
    bool m_outlineOverride = false;
};
