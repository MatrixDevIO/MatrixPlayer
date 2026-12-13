#include "ui/Toast.h"

#include "ui/Theme.h"

#include <QEasingCurve>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QPushButton>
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
    m_actionButton = new QPushButton(this);
    m_actionButton->setCursor(Qt::PointingHandCursor);
    m_actionButton->setFocusPolicy(Qt::NoFocus);
    m_actionButton->setStyleSheet(QStringLiteral(
        "QPushButton { background: transparent; border: none; color: %1;"
        " font-size: 13px; font-weight: 600; padding: 2px 4px; }"
        "QPushButton:hover { color: #FFFFFF; }"
        "QPushButton:pressed { color: %2; }")
        .arg(Theme::accent().lighter(135).name(), Theme::accent().lighter(115).name()));
    m_actionButton->hide();
    connect(m_actionButton, &QPushButton::clicked, this, [this] {
        if (m_hideTimer)
            m_hideTimer->stop();
        hide();
        emit actionTriggered();
    });

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(20, 10, 16, 10);
    layout->setSpacing(14);
    layout->addWidget(m_label);
    layout->addWidget(m_actionButton);

    m_hideTimer = new QTimer(this);
    m_hideTimer->setSingleShot(true);
    connect(m_hideTimer, &QTimer::timeout, this, &Toast::fadeOut);

    m_effect = new QGraphicsOpacityEffect(this);
    m_effect->setOpacity(1.0);
    setGraphicsEffect(m_effect);
}

void Toast::showMessage(const QString& text, int durationMs)
{
    m_actionButton->hide();
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    present(text, durationMs);
}

void Toast::showAction(const QString& text, const QString& actionText, int durationMs)
{
    m_actionButton->setText(actionText);
    m_actionButton->show();
    setAttribute(Qt::WA_TransparentForMouseEvents, false);
    present(text, durationMs);
}

void Toast::present(const QString& text, int durationMs)
{
    m_label->setText(text);
    setMinimumWidth(0);
    setMaximumWidth(QWIDGETSIZE_MAX);
    setMinimumHeight(0);
    setMaximumHeight(QWIDGETSIZE_MAX);
    adjustSize();
    const int anchorWidth = m_anchor.isValid() && m_anchor.width() > 0
                                ? m_anchor.width()
                                : (parentWidget() ? parentWidget()->width() : 600);
    const int maxWidth = qMax(160, anchorWidth - 80);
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
    m_effect->setOpacity(1.0);

    if (m_fade) {
        m_fade->stop();
        m_fade->deleteLater();
        m_fade = nullptr;
    }
    m_hideTimer->start(qMax(400, durationMs));
}

void Toast::fadeOut()
{
    if (m_fade) {
        m_fade->stop();
        m_fade->deleteLater();
    }
    m_fade = new QPropertyAnimation(m_effect, "opacity", this);
    m_fade->setDuration(280);
    m_fade->setStartValue(m_effect->opacity());
    m_fade->setEndValue(0.0);
    m_fade->setEasingCurve(QEasingCurve::InQuad);
    connect(m_fade, &QPropertyAnimation::finished, this, &QWidget::hide);
    m_fade->start();
}

void Toast::setAnchorRect(const QRect& rect)
{
    if (m_anchor == rect)
        return;
    m_anchor = rect;
    if (isVisible())
        reposition();
}

void Toast::reposition()
{
    if (!parentWidget())
        return;
    if (m_anchor.isValid() && m_anchor.width() > 0) {
        move(m_anchor.x() + (m_anchor.width() - width()) / 2,
             m_anchor.y() + m_anchor.height() - height() - 130);
        return;
    }
    move((parentWidget()->width() - width()) / 2, parentWidget()->height() - height() - 130);
}

void Toast::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath path;
    path.addRoundedRect(rect().adjusted(1, 1, -1, -1), 14, 14);
    painter.fillPath(path, Theme::withAlpha(Theme::elevated().lighter(104), 236));

    QPen pen(QColor(255, 255, 255, 30));
    pen.setWidthF(1.0);
    painter.setPen(pen);
    painter.drawPath(path);
}
