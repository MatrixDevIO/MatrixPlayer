#include "ui/Toast.h"

#include <QEasingCurve>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QTimer>

Toast::Toast(QWidget* parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setVisible(false);

    m_label = new QLabel(this);
    m_label->setStyleSheet(QStringLiteral("color: #F2F4FA; font-size: 13px;"));
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(20, 10, 20, 10);
    layout->addWidget(m_label);

    m_effect = new QGraphicsOpacityEffect(this);
    m_effect->setOpacity(1.0);
    setGraphicsEffect(m_effect);
}

void Toast::showMessage(const QString& text, int durationMs)
{
    m_label->setText(text);
    adjustSize();
    const int maxWidth = qMax(160, parentWidget() ? parentWidget()->width() - 80 : 600);
    if (width() > maxWidth) {
        setFixedWidth(maxWidth);
    } else {
        setMinimumWidth(0);
        setMaximumWidth(QWIDGETSIZE_MAX);
    }
    setFixedHeight(sizeHint().height());

    reposition();
    raise();
    show();

    if (m_fade) {
        m_fade->stop();
        m_fade->deleteLater();
    }
    m_fade = new QPropertyAnimation(m_effect, "opacity", this);
    m_fade->setDuration(280);
    m_fade->setStartValue(1.0);
    m_fade->setEndValue(0.0);
    m_fade->setEasingCurve(QEasingCurve::InQuad);
    connect(m_fade, &QPropertyAnimation::finished, this, &QWidget::hide);
    m_effect->setOpacity(1.0);
    QTimer::singleShot(durationMs, this, [this] {
        if (m_fade)
            m_fade->start();
    });
}

void Toast::reposition()
{
    if (!parentWidget())
        return;
    move((parentWidget()->width() - width()) / 2, parentWidget()->height() - height() - 130);
}

void Toast::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath path;
    path.addRoundedRect(rect().adjusted(1, 1, -1, -1), 14, 14);
    painter.fillPath(path, QColor(24, 27, 36, 236));

    QPen pen(QColor(255, 255, 255, 30));
    pen.setWidthF(1.0);
    painter.setPen(pen);
    painter.drawPath(path);
}
