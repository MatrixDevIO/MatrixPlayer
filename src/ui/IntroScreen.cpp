#include "ui/IntroScreen.h"

#include "ui/BrandLogo.h"
#include "ui/I18n.h"
#include "ui/Theme.h"

#include <QCloseEvent>
#include <QCursor>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QScreen>
#include <QTimer>
#include <QVector>

#include <algorithm>
#include <cmath>

namespace {

constexpr qreal kDuration = 5.4;

qreal clamp01(qreal value)
{
    return std::max<qreal>(0.0, std::min<qreal>(1.0, value));
}

qreal phase(qreal time, qreal begin, qreal end)
{
    if (end <= begin)
        return time >= end ? 1.0 : 0.0;
    return clamp01((time - begin) / (end - begin));
}

qreal easeOutCubic(qreal t)
{
    const qreal inv = 1.0 - t;
    return 1.0 - inv * inv * inv;
}

qreal easeOutBack(qreal t)
{
    constexpr qreal c1 = 1.70158;
    constexpr qreal c3 = c1 + 1.0;
    const qreal inv = t - 1.0;
    return 1.0 + c3 * inv * inv * inv + c1 * inv * inv;
}

qreal hash01(int index, int salt)
{
    quint32 value = static_cast<quint32>(index) * 747796405u + salt * 2891336453u;
    value = ((value >> ((value >> 28) + 4)) ^ value) * 277803737u;
    value = (value >> 22) ^ value;
    return static_cast<qreal>(value % 10000u) / 10000.0;
}

} // namespace

IntroScreen::IntroScreen(QWidget* parent)
    : QWidget(parent)
{
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_DeleteOnClose, false);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::PointingHandCursor);

    const QRect available =
        QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->availableGeometry()
                                         : QRect(0, 0, 1280, 720);
    const int width = std::min(1120, available.width() - 60);
    const int height = std::min(630, available.height() - 60);
    resize(width, height);
    move(available.center() - QPoint(width / 2, height / 2));

    m_frameTimer = new QTimer(this);
    m_frameTimer->setInterval(16);
    connect(m_frameTimer, &QTimer::timeout, this, &IntroScreen::tick);
}

void IntroScreen::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if (!m_started) {
        m_started = true;
        m_clock.start();
        m_frameTimer->start();
    }
    setFocus();
}

qreal IntroScreen::elapsedSeconds() const
{
    return m_clock.isValid() ? m_clock.elapsed() / 1000.0 : 0.0;
}

void IntroScreen::tick()
{
    update();
    if (elapsedSeconds() >= kDuration)
        finish();
}

void IntroScreen::finish()
{
    if (m_done)
        return;
    m_done = true;
    if (m_frameTimer)
        m_frameTimer->stop();
    emit finished();
}

QRectF IntroScreen::skipRect() const
{
    return QRectF(width() - 24 - 108, height() - 24 - 34, 108, 34);
}

void IntroScreen::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        if (elapsedSeconds() > 0.7) {
            finish();
            return;
        }
    }
    QWidget::mousePressEvent(event);
}

void IntroScreen::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape || event->key() == Qt::Key_Space ||
        event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        finish();
        return;
    }
    QWidget::keyPressEvent(event);
}

void IntroScreen::closeEvent(QCloseEvent* event)
{
    emit finished();
    event->accept();
}

void IntroScreen::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    const qreal t = elapsedSeconds();
    const qreal intro = phase(t, 0.0, 0.55);
    const qreal outro = phase(t, 4.9, kDuration);
    painter.setOpacity(1.0 - outro);

    const qreal w = width();
    const qreal h = height();
    const QRectF card = QRectF(rect()).adjusted(7, 7, -7, -7);
    QPainterPath cardPath;
    cardPath.addRoundedRect(card, 26, 26);

    // Soft drop shadow.
    for (int i = 6; i >= 1; --i) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 10 + i * 5));
        painter.drawRoundedRect(card.adjusted(-i * 2, -i * 2, i * 2, i * 2), 28 + i,
                                28 + i);
    }

    QLinearGradient base(card.topLeft(), card.bottomRight());
    base.setColorAt(0.0, QColor(9, 11, 17, 252));
    base.setColorAt(0.55, QColor(6, 8, 13, 252));
    base.setColorAt(1.0, QColor(10, 11, 20, 252));
    painter.setPen(Qt::NoPen);
    painter.setBrush(base);
    painter.drawPath(cardPath);

    painter.save();
    painter.setClipPath(cardPath);

    const QPointF logoCenter(w / 2.0, h * 0.37);
    const qreal logoSize = std::min<qreal>(172.0, std::min(w, h) * 0.27);
    const QRectF logoRect(logoCenter.x() - logoSize / 2, logoCenter.y() - logoSize / 2,
                          logoSize, logoSize);

    // Ambient light.
    QRadialGradient violet(logoCenter + QPointF(-w * 0.18, -h * 0.12), w * 0.62);
    violet.setColorAt(0.0, Theme::withAlpha(Theme::accent(), static_cast<int>(88 * intro)));
    violet.setColorAt(0.6, Theme::withAlpha(Theme::accent(), static_cast<int>(20 * intro)));
    violet.setColorAt(1.0, Theme::withAlpha(Theme::accent(), 0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(violet);
    painter.drawRect(card);

    QRadialGradient cyan(logoCenter + QPointF(w * 0.24, h * 0.24), w * 0.5);
    cyan.setColorAt(0.0, Theme::withAlpha(Theme::accentSecondary(), static_cast<int>(52 * intro)));
    cyan.setColorAt(1.0, Theme::withAlpha(Theme::accentSecondary(), 0));
    painter.setBrush(cyan);
    painter.drawRect(card);

    // Slowly drifting diagonal grid.
    painter.setPen(QPen(QColor(255, 255, 255, 7), 1.0));
    const qreal gridOffset = std::fmod(t * 10.0, 58.0);
    for (qreal x = -h; x < w + h; x += 58.0)
        painter.drawLine(QPointF(x + gridOffset, card.top()),
                         QPointF(x + gridOffset + h, card.bottom()));

    // Converging particles.
    for (int i = 0; i < 64; ++i) {
        const qreal entry = phase(t, 0.35 + hash01(i, 3) * 0.55,
                                  1.25 + hash01(i, 7) * 0.55);
        if (entry <= 0.0)
            continue;
        const qreal baseAngle = hash01(i, 11) * 6.283185307;
        const qreal radius = (150.0 + hash01(i, 13) * 320.0) * (1.0 - easeOutCubic(entry)) +
                             58.0 + std::sin(t * 1.4 + i) * 5.0;
        const QPointF position(logoCenter.x() + std::cos(baseAngle) * radius,
                               logoCenter.y() + std::sin(baseAngle) * radius * 0.72);
        const QColor color = (i % 3 == 0) ? Theme::accentSecondary() : Theme::accent().lighter(115);
        QColor dot = color;
        dot.setAlpha(static_cast<int>((1.0 - entry) * 130 + 26));
        painter.setPen(Qt::NoPen);
        painter.setBrush(dot);
        const qreal dotSize = 1.2 + hash01(i, 17) * 1.8;
        painter.drawEllipse(position, dotSize, dotSize);
    }

    // Expanding halo behind the mark.
    const qreal pulse = phase(t, 1.05, 2.2);
    if (pulse > 0.0 && pulse < 1.0) {
        QColor ring = Theme::accent();
        ring.setAlpha(static_cast<int>((1.0 - pulse) * 110));
        painter.setPen(QPen(ring, 1.4));
        painter.setBrush(Qt::NoBrush);
        const qreal radius = logoSize * (0.55 + pulse * 0.75);
        painter.drawEllipse(logoCenter, radius, radius);
        QColor ring2 = Theme::accentSecondary();
        ring2.setAlpha(static_cast<int>((1.0 - pulse) * 60));
        painter.setPen(QPen(ring2, 1.0));
        painter.drawEllipse(logoCenter, radius * 0.82, radius * 0.82);
    }

    // Logo reveal.
    const qreal logoPhase = phase(t, 0.25, 1.35);
    if (logoPhase > 0.0) {
        const qreal scale = 0.62 + 0.38 * easeOutBack(logoPhase);
        painter.save();
        painter.setOpacity(logoPhase);
        painter.translate(logoCenter);
        painter.rotate(-8.0 * (1.0 - easeOutCubic(logoPhase)));
        painter.scale(scale, scale);
        const qreal glow = 0.55 + 0.45 * std::sin(t * 2.2);
        BrandLogo::paint(painter, QRectF(-logoSize / 2, -logoSize / 2, logoSize, logoSize),
                         true, glow);
        painter.restore();
    }

    // Wordmark, revealed letter by letter.
    const QString wordmark = I18n::introTitle();
    QFont titleFont(I18n::introTitleFontFamily());
    titleFont.setPixelSize(static_cast<int>(std::max<qreal>(30.0, std::min(w / 23.0, 52.0))));
    titleFont.setWeight(QFont::DemiBold);

    QFontMetricsF metrics(titleFont);
    const qreal tracking = I18n::introTitleTracking();
    qreal totalWidth = 0.0;
    for (const QChar& ch : wordmark)
        totalWidth += metrics.horizontalAdvance(ch) + tracking;
    totalWidth -= tracking;

    qreal penX = (w - totalWidth) / 2.0;
    const qreal wordBaseline = logoRect.bottom() + 96.0;
    for (int i = 0; i < wordmark.size(); ++i) {
        const QChar ch = wordmark.at(i);
        const qreal advance = metrics.horizontalAdvance(ch);
        const qreal letterPhase =
            phase(t, 0.98 + i * 0.035, 0.98 + i * 0.035 + 0.5);
        if (letterPhase > 0.0 && ch != QLatin1Char(' ')) {
            painter.save();
            painter.setOpacity(letterPhase);
            const qreal lift = (1.0 - easeOutCubic(letterPhase)) * 20.0;
            painter.translate(penX, wordBaseline + lift);
            QPainterPath glyph;
            glyph.addText(0, 0, titleFont, QString(ch));
            QLinearGradient fill(0, -titleFont.pixelSize(), 0, 6);
            fill.setColorAt(0.0, QColor(255, 255, 255));
            fill.setColorAt(0.55, QColor(226, 232, 255));
            fill.setColorAt(1.0, QColor(158, 172, 220));
            painter.setPen(Qt::NoPen);
            painter.setBrush(fill);
            painter.drawPath(glyph);
            painter.restore();
        }
        penX += advance + tracking;
    }

    const qreal taglinePhase = phase(t, 1.65, 2.35);
    if (taglinePhase > 0.0) {
        painter.save();
        painter.setOpacity(taglinePhase);
        QFont tagFont(I18n::introTitleFontFamily());
        tagFont.setPixelSize(13);
        tagFont.setWeight(QFont::Medium);
        tagFont.setLetterSpacing(QFont::AbsoluteSpacing, 4.0);
        painter.setFont(tagFont);
        painter.setPen(QColor(172, 184, 212, 200));
        painter.drawText(QRectF(0, wordBaseline + 26, w, 24), Qt::AlignHCenter,
                         I18n::introTagline());
        painter.restore();
    }

    const qreal linePhase = phase(t, 1.9, 2.7);
    if (linePhase > 0.0) {
        const qreal lineWidth = 46.0 + 210.0 * easeOutCubic(linePhase);
        QLinearGradient line(w / 2 - lineWidth / 2, 0, w / 2 + lineWidth / 2, 0);
        line.setColorAt(0.0, Theme::withAlpha(Theme::accent(), 0));
        line.setColorAt(0.5, Theme::withAlpha(Theme::accent().lighter(115), 210));
        line.setColorAt(1.0, Theme::withAlpha(Theme::accentSecondary(), 0));
        painter.setPen(QPen(QBrush(line), 1.2));
        painter.drawLine(QPointF(w / 2 - lineWidth / 2, wordBaseline + 72),
                         QPointF(w / 2 + lineWidth / 2, wordBaseline + 72));
    }

    // Light sweep across the composition.
    const qreal sweep = phase(t, 2.0, 3.15);
    if (sweep > 0.0 && sweep < 1.0) {
        const qreal sweepX = card.left() - 280.0 + sweep * (w + 560.0);
        QLinearGradient shine(sweepX - 120.0, 0, sweepX + 120.0, 0);
        shine.setColorAt(0.0, QColor(255, 255, 255, 0));
        shine.setColorAt(0.5, QColor(255, 255, 255, 20));
        shine.setColorAt(1.0, QColor(255, 255, 255, 0));
        painter.setPen(Qt::NoPen);
        painter.setBrush(shine);
        painter.drawRect(card);
    }

    painter.restore();

    // Border highlight.
    QLinearGradient border(card.topLeft(), card.bottomRight());
    border.setColorAt(0.0, QColor(255, 255, 255, 38));
    border.setColorAt(0.5, QColor(255, 255, 255, 12));
    border.setColorAt(1.0, Theme::withAlpha(Theme::accent(), 60));
    painter.setPen(QPen(QBrush(border), 1.2));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(cardPath);

    // Skip pill.
    const QRectF skip = skipRect();
    const bool skipHot = skip.contains(mapFromGlobal(QCursor::pos()));
    painter.setPen(QPen(QColor(255, 255, 255, skipHot ? 52 : 26), 1.0));
    painter.setBrush(QColor(255, 255, 255, skipHot ? 22 : 10));
    painter.drawRoundedRect(skip, 17, 17);
    QFont skipFont(I18n::introTitleFontFamily());
    skipFont.setPixelSize(12);
    painter.setFont(skipFont);
    painter.setPen(QColor(230, 235, 248, 190));
    painter.drawText(skip, Qt::AlignCenter, I18n::introSkip());

    // Timeline progress.
    const qreal progress = clamp01(t / kDuration);
    const QRectF progressTrack(24, h - 13, w - 48, 2);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 255, 255, 16));
    painter.drawRoundedRect(progressTrack, 1, 1);
    QLinearGradient progressFill(progressTrack.topLeft(), progressTrack.topRight());
    progressFill.setColorAt(0.0, Theme::accent());
    progressFill.setColorAt(1.0, Theme::accentSecondary());
    painter.setBrush(progressFill);
    painter.drawRoundedRect(
        QRectF(progressTrack.left(), progressTrack.top(),
               progressTrack.width() * progress, progressTrack.height()),
        1, 1);
}
