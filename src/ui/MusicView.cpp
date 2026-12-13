#include "ui/MusicView.h"

#include "ui/Theme.h"

#include <QFontMetrics>
#include <QHideEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QResizeEvent>
#include <QShowEvent>
#include <QTimer>
#include <QtMath>

#include <algorithm>

namespace {

// 底部控制栏高度：曲目信息整体上移，避免被覆盖式工具栏压住。
constexpr int ControlBarSpace = 92;
constexpr int SpinIntervalMs = 60;

} // namespace

MusicView::MusicView(QWidget* parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setAutoFillBackground(false);
    setMouseTracking(true);

    m_spinTimer = new QTimer(this);
    m_spinTimer->setInterval(SpinIntervalMs);
    connect(m_spinTimer, &QTimer::timeout, this, [this] {
        m_rotation = std::fmod(m_rotation + 1.2, 360.0);
        update();
    });
}

void MusicView::setTrack(const QString& title, const QString& artist, const QString& album)
{
    if (m_title == title && m_artist == artist && m_album == album)
        return;
    m_title = title;
    m_artist = artist;
    m_album = album;
    update();
}

void MusicView::setCover(const QImage& cover)
{
    m_cover = cover;
    m_coverPixmap = QPixmap();
    m_coverPixmapSide = 0;
    refreshAccent();
    update();
}

void MusicView::setPlaying(bool playing)
{
    if (m_playing == playing)
        return;
    m_playing = playing;
    updateSpinTimer();
    update();
}

void MusicView::clearTrack()
{
    setTrack(QString(), QString(), QString());
    setCover(QImage());
}

void MusicView::refreshTheme()
{
    refreshAccent();
    update();
}

void MusicView::refreshAccent()
{
    if (m_cover.isNull()) {
        m_accent = Theme::accent();
        return;
    }
    const QImage sample = m_cover.scaled(16, 16, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                              .convertToFormat(QImage::Format_RGB32);
    qint64 red = 0;
    qint64 green = 0;
    qint64 blue = 0;
    qint64 count = 0;
    for (int y = 0; y < sample.height(); ++y) {
        const QRgb* line = reinterpret_cast<const QRgb*>(sample.constScanLine(y));
        for (int x = 0; x < sample.width(); ++x) {
            const QRgb pixel = line[x];
            red += qRed(pixel);
            green += qGreen(pixel);
            blue += qBlue(pixel);
            ++count;
        }
    }
    if (count == 0) {
        m_accent = Theme::accent();
        return;
    }
    QColor color(int(red / count), int(green / count), int(blue / count));
    // 偏灰的封面提一点饱和度，做光环时不会糊成一团灰。
    int hue = 0;
    int saturation = 0;
    int value = 0;
    color.getHsv(&hue, &saturation, &value);
    saturation = std::max(saturation, 110);
    value = std::clamp(value, 120, 225);
    m_accent = QColor::fromHsv(std::max(hue, 0), saturation, value);
}

qreal MusicView::coverSide() const
{
    const qreal availableHeight = std::max<qreal>(240.0, height() - ControlBarSpace);
    const qreal availableWidth = std::max<qreal>(240.0, width());
    qreal side = std::min(availableWidth * 0.44, availableHeight * 0.62);
    side = std::clamp(side, 140.0, 360.0);
    return side;
}

void MusicView::rebuildCoverPixmap(qreal side)
{
    const int pixelSide = std::max(1, qRound(side));
    if (m_coverPixmapSide == pixelSide && !m_coverPixmap.isNull())
        return;
    m_coverPixmapSide = pixelSide;

    const qreal dpr = devicePixelRatioF();
    if (m_cover.isNull()) {
        m_coverPixmap = QPixmap();
        return;
    }
    QImage scaled = m_cover.scaled(pixelSide * dpr, pixelSide * dpr, Qt::KeepAspectRatioByExpanding,
                                   Qt::SmoothTransformation);
    const int cropX = std::max(0, (scaled.width() - qRound(pixelSide * dpr)) / 2);
    const int cropY = std::max(0, (scaled.height() - qRound(pixelSide * dpr)) / 2);
    scaled = scaled.copy(cropX, cropY, qRound(pixelSide * dpr), qRound(pixelSide * dpr));
    m_coverPixmap = QPixmap::fromImage(scaled);
    m_coverPixmap.setDevicePixelRatio(dpr);
}

void MusicView::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QRectF area = rect();
    QLinearGradient background(0, 0, 0, area.height());
    background.setColorAt(0.0, QColor(11, 13, 19));
    background.setColorAt(0.55, QColor(13, 16, 24));
    background.setColorAt(1.0, Theme::background());
    painter.fillRect(area, background);

    const qreal side = coverSide();
    const qreal blockHeight = side + 26 + 104;
    const qreal availableHeight = std::max<qreal>(240.0, height() - ControlBarSpace);
    const qreal top = std::max<qreal>(20.0, (availableHeight - blockHeight) / 2.0);
    const QPointF center(width() / 2.0, top + side / 2.0);
    const QRectF disc(center.x() - side / 2.0, center.y() - side / 2.0, side, side);

    // 封面主色晕染背景，让整个画面与专辑色调一致。
    QRadialGradient glow(center, side * 1.35);
    glow.setColorAt(0.0, QColor(m_accent.red(), m_accent.green(), m_accent.blue(), 64));
    glow.setColorAt(0.45, QColor(m_accent.red(), m_accent.green(), m_accent.blue(), 22));
    glow.setColorAt(1.0, QColor(m_accent.red(), m_accent.green(), m_accent.blue(), 0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(glow);
    painter.drawEllipse(center, side * 1.35, side * 1.35);

    drawDisc(painter, disc);

    // 曲目信息
    const qreal textTop = disc.bottom() + 26;
    const QString title = m_title.trimmed().isEmpty() ? QStringLiteral("未知曲目")
                                                      : m_title.trimmed();

    QFont titleFont = font();
    titleFont.setPixelSize(std::clamp(int(width() / 42), 18, 26));
    titleFont.setWeight(QFont::DemiBold);
    painter.setFont(titleFont);
    painter.setPen(QColor(240, 244, 252));
    const QFontMetrics titleMetrics(titleFont);
    painter.drawText(QRectF(0, textTop, width(), 36), Qt::AlignCenter,
                     titleMetrics.elidedText(title, Qt::ElideRight,
                                             int(std::max<qreal>(120.0, width() - 140))));

    QFont infoFont = font();
    infoFont.setPixelSize(std::clamp(int(width() / 74), 12, 15));
    const QFontMetrics infoMetrics(infoFont);

    const QString artist = m_artist.trimmed();
    if (!artist.isEmpty()) {
        painter.setFont(infoFont);
        painter.setPen(QColor(172, 182, 202, 240));
        painter.drawText(QRectF(0, textTop + 38, width(), 24), Qt::AlignCenter,
                         infoMetrics.elidedText(artist, Qt::ElideRight,
                                                int(std::max<qreal>(120.0, width() - 140))));
    }

    const QString album = m_album.trimmed();
    if (!album.isEmpty()) {
        painter.setFont(infoFont);
        painter.setPen(QColor(136, 146, 168, 210));
        painter.drawText(QRectF(0, textTop + 64, width(), 22), Qt::AlignCenter,
                         infoMetrics.elidedText(album, Qt::ElideRight,
                                                int(std::max<qreal>(120.0, width() - 140))));
    }
}

void MusicView::drawDisc(QPainter& painter, const QRectF& rect)
{
    const qreal side = rect.width();
    rebuildCoverPixmap(side);

    // 柔和投影，让唱片从深色背景里浮起来。
    QRadialGradient shadow(rect.center() + QPointF(0, side * 0.04), side * 0.72);
    shadow.setColorAt(0.0, QColor(0, 0, 0, 0));
    shadow.setColorAt(0.80, QColor(0, 0, 0, 110));
    shadow.setColorAt(1.0, QColor(0, 0, 0, 0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(shadow);
    painter.drawEllipse(rect.center() + QPointF(0, side * 0.04), side * 0.72, side * 0.72);

    QPainterPath clip;
    clip.addEllipse(rect);
    painter.save();
    painter.setClipPath(clip);
    if (!m_coverPixmap.isNull()) {
        painter.drawPixmap(rect.toRect(), m_coverPixmap);
        // 淡淡的唱片纹理
        painter.setBrush(Qt::NoBrush);
        for (int i = 1; i <= 4; ++i) {
            painter.setPen(QPen(QColor(255, 255, 255, 14), 1.0));
            const qreal inset = side * 0.06 * i;
            painter.drawEllipse(rect.adjusted(inset, inset, -inset, -inset));
        }
    } else {
        QRadialGradient placeholder(rect.center(), side * 0.7);
        placeholder.setColorAt(0.0, QColor(m_accent.red(), m_accent.green(), m_accent.blue(), 210));
        placeholder.setColorAt(0.55, QColor(38, 42, 58));
        placeholder.setColorAt(1.0, QColor(22, 25, 36));
        painter.setBrush(placeholder);
        painter.setPen(Qt::NoPen);
        painter.drawEllipse(rect);

        QFont noteFont = font();
        noteFont.setPixelSize(int(side * 0.30));
        painter.setFont(noteFont);
        painter.setPen(QColor(255, 255, 255, 190));
        painter.drawText(rect.translated(0, -side * 0.02), Qt::AlignCenter,
                         QStringLiteral("♪"));
    }
    painter.restore();

    // 外圈描边 + 中心唱片孔
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(255, 255, 255, 36), 1.4));
    painter.drawEllipse(rect.adjusted(0.7, 0.7, -0.7, -0.7));

    const qreal holeRadius = side * 0.058;
    painter.setPen(QPen(QColor(255, 255, 255, 46), 1.2));
    painter.setBrush(Theme::withAlpha(Theme::background(), 240));
    painter.drawEllipse(rect.center(), holeRadius, holeRadius);
    painter.setBrush(QColor(255, 255, 255, 58));
    painter.setPen(Qt::NoPen);
    painter.drawEllipse(rect.center(), holeRadius * 0.34, holeRadius * 0.34);

    // 播放时外圈有旋转的光弧，暂停时是一圈静止的淡环。
    const QRectF ringRect = rect.adjusted(-11, -11, 11, 11);
    painter.setBrush(Qt::NoBrush);
    if (m_playing) {
        painter.save();
        painter.translate(ringRect.center());
        painter.rotate(m_rotation);
        QPen pen(m_accent, 2.6);
        pen.setCapStyle(Qt::RoundCap);
        painter.setPen(pen);
        painter.drawArc(QRectF(-ringRect.width() / 2, -ringRect.height() / 2,
                               ringRect.width(), ringRect.height()),
                        0, 100 * 16);
        painter.setPen(QPen(QColor(m_accent.red(), m_accent.green(), m_accent.blue(), 90), 1.8));
        painter.drawArc(QRectF(-ringRect.width() / 2, -ringRect.height() / 2,
                               ringRect.width(), ringRect.height()),
                        150 * 16, 60 * 16);
        painter.restore();
    } else {
        painter.setPen(QPen(QColor(255, 255, 255, 26), 1.4));
        painter.drawEllipse(ringRect);
    }
}

void MusicView::updateSpinTimer()
{
    if (!m_spinTimer)
        return;
    if (m_playing && isVisible()) {
        if (!m_spinTimer->isActive())
            m_spinTimer->start();
    } else {
        m_spinTimer->stop();
    }
}

void MusicView::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    m_coverPixmap = QPixmap();
    m_coverPixmapSide = 0;
}

void MusicView::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        emit doubleClicked();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void MusicView::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    updateSpinTimer();
}

void MusicView::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    updateSpinTimer();
}
