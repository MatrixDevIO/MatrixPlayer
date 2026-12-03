#include "core/SubtitleOverlay.h"

#include "core/SubtitleService.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

SubtitleOverlay::SubtitleOverlay(SubtitleService* service, QWidget* parent)
    : QWidget(parent)
    , m_service(service)
{
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFocusPolicy(Qt::NoFocus);
}

void SubtitleOverlay::setTime(double seconds)
{
    if (std::abs(seconds - m_time) < 0.001)
        return;
    m_time = seconds;
    update();
}

void SubtitleOverlay::setVideoAspect(double aspect)
{
    if (aspect <= 0.0)
        aspect = 16.0 / 9.0;
    if (std::abs(aspect - m_videoAspect) < 0.0001)
        return;
    m_videoAspect = aspect;
    update();
}

void SubtitleOverlay::setFontScale(double scale)
{
    m_fontScale = std::max(0.4, std::min(2.5, scale));
    update();
}

void SubtitleOverlay::setTextColor(const QColor& color)
{
    if (color.isValid())
        m_textColor = color;
    update();
}

void SubtitleOverlay::setColorOverride(bool enabled)
{
    m_colorOverride = enabled;
    update();
}

void SubtitleOverlay::setPositionMode(int mode)
{
    m_positionMode = std::max(0, std::min(2, mode));
    update();
}

void SubtitleOverlay::setVerticalOffset(double percent)
{
    m_verticalOffset = std::max(-50.0, std::min(50.0, percent));
    update();
}

void SubtitleOverlay::setEnabled(bool enabled)
{
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;
    update();
}

void SubtitleOverlay::setOutlineScale(double scale)
{
    m_outlineScale = std::max(0.0, std::min(0.3, scale));
    update();
}

void SubtitleOverlay::setOutlineOverride(bool enabled)
{
    m_outlineOverride = enabled;
    update();
}

QRectF SubtitleOverlay::videoRect() const
{
    const double w = width();
    const double h = height();
    if (w <= 1.0 || h <= 1.0)
        return QRectF();

    const double aspect = std::max(0.1, std::min(10.0, m_videoAspect));
    if (w / h > aspect) {
        const double vw = h * aspect;
        return QRectF((w - vw) / 2.0, 0.0, vw, h);
    }
    const double vh = w / aspect;
    return QRectF(0.0, (h - vh) / 2.0, w, vh);
}

void SubtitleOverlay::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    if (!m_service || !m_enabled)
        return;

    const QVector<SubtitleEvent> events = m_service->eventsAt(m_time);
    if (events.isEmpty())
        return;

    const QRectF video = videoRect();
    if (video.width() < 2.0 || video.height() < 2.0)
        return;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    const double basePixel = std::max(12.0, video.height() * 0.048);
    double bottomStack = 0.0;

    for (const SubtitleEvent& item : events) {
        if (item.text.isEmpty())
            continue;

        QFont font = painter.font();
        font.setFamilies(QStringList{QStringLiteral("Microsoft YaHei UI"),
                                     QStringLiteral("PingFang SC"),
                                     QStringLiteral("Noto Sans CJK SC"),
                                     QStringLiteral("Segoe UI"),
                                     QStringLiteral("Arial")});
        if (!item.fontFamily.isEmpty())
            font.setFamilies(QStringList{item.fontFamily} + font.families());
        font.setBold(item.bold);
        font.setItalic(item.italic);
        font.setStyleStrategy(QFont::PreferAntialias);
        font.setHintingPreference(QFont::PreferNoHinting);

        double pixelSize = item.fontSize > 0.0
                               ? item.fontSize * video.height() / 1080.0
                               : basePixel;
        pixelSize *= m_fontScale;
        pixelSize = std::max(10.0, std::min(video.height() * 0.2, pixelSize));
        font.setPixelSize(std::max(8, static_cast<int>(std::lround(pixelSize))));

        const QFontMetricsF metrics(font);
        const QStringList lines = item.text.split(QLatin1Char('\n'));
        if (lines.isEmpty())
            continue;

        double maxWidth = 0.0;
        for (const QString& line : lines)
            maxWidth = std::max(maxWidth, metrics.horizontalAdvance(line));
        if (maxWidth <= 0.0)
            continue;

        const double lineHeight = metrics.lineSpacing();
        const double totalHeight = lineHeight * lines.size();

        const int align = std::max(1, std::min(9, item.align));
        const int horizontal = align % 3;                  // 1 left, 2 center, 0 right
        int vertical = align <= 3 ? 2 : (align <= 6 ? 1 : 0); // 2 bottom, 1 middle, 0 top
        if (!item.hasPos)
            vertical = m_positionMode;

        const double margin = std::max(video.height() * 0.05,
                                       item.marginV * video.height());
        const double offset = m_verticalOffset / 100.0 * video.height();

        double blockLeft = 0.0;
        double blockTop = 0.0;

        if (item.hasPos) {
            const double anchorX = video.left() + item.posX * video.width();
            const double anchorY = video.top() + item.posY * video.height();
            if (horizontal == 1)
                blockLeft = anchorX;
            else if (horizontal == 2)
                blockLeft = anchorX - maxWidth / 2.0;
            else
                blockLeft = anchorX - maxWidth;

            if (vertical == 0)
                blockTop = anchorY;
            else if (vertical == 1)
                blockTop = anchorY - totalHeight / 2.0;
            else
                blockTop = anchorY - totalHeight;
        } else {
            if (vertical == 2) {
                blockTop = video.bottom() - margin - totalHeight - bottomStack + offset;
                bottomStack += totalHeight + lineHeight * 0.25;
            } else if (vertical == 1) {
                blockTop = video.center().y() - totalHeight / 2.0 + offset;
            } else {
                blockTop = video.top() + margin + offset;
            }

            if (horizontal == 1)
                blockLeft = video.left() + margin;
            else if (horizontal == 0)
                blockLeft = video.right() - margin - maxWidth;
            else
                blockLeft = video.center().x() - maxWidth / 2.0;
        }

        blockLeft = std::max(video.left() + 6.0,
                             std::min(blockLeft, video.right() - maxWidth - 6.0));
        blockTop = std::max(video.top() + 4.0,
                            std::min(blockTop, video.bottom() - totalHeight - 4.0));

        QColor fill = (m_colorOverride || !item.hasColor) ? m_textColor : item.color;
        if (!fill.isValid())
            fill = QColor(255, 255, 255);
        if (fill.alpha() == 0)
            fill.setAlpha(255);

        double outlineWidth = m_outlineOverride
                                  ? pixelSize * m_outlineScale
                                  : (item.hasOutline
                                         ? item.outline * video.height() / 1080.0
                                         : pixelSize * 0.09);
        outlineWidth = std::max(0.0, std::min(pixelSize * 0.3, outlineWidth));

        for (int i = 0; i < lines.size(); ++i) {
            const QString& line = lines.at(i);
            if (line.isEmpty())
                continue;
            const double lineWidth = metrics.horizontalAdvance(line);
            double x = blockLeft;
            if (horizontal == 2)
                x += (maxWidth - lineWidth) / 2.0;
            else if (horizontal == 0)
                x += maxWidth - lineWidth;

            const double baseline = blockTop + metrics.ascent() + i * lineHeight;

            QPainterPath path;
            path.addText(QPointF(x, baseline), font, line);

            if (outlineWidth > 0.4) {
                painter.setPen(QPen(QColor(0, 0, 0, 190), outlineWidth, Qt::SolidLine,
                                    Qt::RoundCap, Qt::RoundJoin));
            } else {
                painter.setPen(Qt::NoPen);
            }
            painter.setBrush(fill);
            painter.drawPath(path);
        }
    }
}
