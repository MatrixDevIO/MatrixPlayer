#pragma once

#include <QAbstractButton>
#include <QColor>
#include <QWidget>

class QPropertyAnimation;
class QTimer;

namespace Palette {

inline QColor panel() { return QColor(0x14, 0x17, 0x21); }
inline QColor panelDeep() { return QColor(0x0F, 0x11, 0x18); }
inline QColor text() { return QColor(0xE8, 0xEC, 0xF7); }
inline QColor textDim() { return QColor(0xA7, 0xB0, 0xC4); }
inline QColor textFaint() { return QColor(0x76, 0x7F, 0x95); }
inline QColor accent() { return QColor(0x7C, 0x5C, 0xFF); }
inline QColor accent2() { return QColor(0x35, 0xCF, 0xFF); }
inline QColor field() { return QColor(0x1B, 0x1F, 0x2D); }
inline QColor border() { return QColor(255, 255, 255, 24); }
inline QColor danger() { return QColor(0xFF, 0x6B, 0x81); }

} // namespace Palette

// 完全自绘的圆角按钮（主按钮使用品牌渐变，次按钮使用半透明幽灵样式）。
class FlatButton : public QAbstractButton {
    Q_OBJECT
    Q_PROPERTY(qreal hover READ hover WRITE setHover)

public:
    enum class Role { Primary, Ghost };

    explicit FlatButton(const QString& text, Role role, QWidget* parent = nullptr);

    void setCompact(bool compact);
    bool isCompact() const { return m_compact; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

    qreal hover() const { return m_hover; }
    void setHover(qreal value);

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    Role m_role;
    bool m_compact = false;
    qreal m_hover = 0.0;
    QPropertyAnimation* m_animation = nullptr;
};

// 自绘复选框，无系统原生 indicator。
class CheckRow : public QAbstractButton {
    Q_OBJECT
    Q_PROPERTY(qreal hover READ hover WRITE setHover)

public:
    explicit CheckRow(const QString& text, QWidget* parent = nullptr);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

    qreal hover() const { return m_hover; }
    void setHover(qreal value);

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    qreal m_hover = 0.0;
    QPropertyAnimation* m_animation = nullptr;
};

// 自绘进度条：渐变填充 + 流光，可切换不确定进度（循环滑动光块）。
class ProgressStrip : public QWidget {
    Q_OBJECT

public:
    explicit ProgressStrip(QWidget* parent = nullptr);

    void setValue(int value);
    int value() const { return m_value; }
    void setIndeterminate(bool indeterminate);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void tick();

    int m_value = 0;
    bool m_indeterminate = true;
    qreal m_phase = 0.0;
    QTimer* m_timer = nullptr;
};
