#include "ui/ImageView.h"

#include "ui/Theme.h"

#include <QContextMenuEvent>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QImageReader>
#include <QMouseEvent>
#include <QMovie>
#include <QPainter>
#include <QPixmap>
#include <QResizeEvent>
#include <QWheelEvent>

#include <cmath>

namespace {
constexpr double kMinScale = 0.02;
constexpr double kMaxScale = 20.0;
constexpr double kStepFactor = 1.25;
constexpr qint64 kMaxSourcePixels = 120000000; // 1.2 亿像素上限，防止超大图把内存吃光
constexpr int kMaxSourceSide = 12000;
} // namespace

ImageView::ImageView(QWidget* parent)
    : QWidget(parent)
{
    setMouseTracking(false);
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setCursor(Qt::ArrowCursor);
}

bool ImageView::loadFile(const QString& path, QString* error)
{
    clear();

    const QString suffix = QFileInfo(path).suffix().toLower();
    // gif / mng：按帧动画播放，每帧重绘。
    if (suffix == QLatin1String("gif") || suffix == QLatin1String("mng")) {
        auto* movie = new QMovie(path, QByteArray(), this);
        if (movie->isValid()) {
            movie->setCacheMode(QMovie::CacheAll);
            connect(movie, &QMovie::frameChanged, this, [this](int) { update(); });
            m_movie = movie;
            movie->start();
            if (movie->currentPixmap().isNull() && !movie->jumpToFrame(0)) {
                movie->stop();
                delete m_movie;
                m_movie = nullptr;
            } else {
                m_rotation = 0;
                m_fit = true;
                m_manualScale = 1.0;
                m_offset = QPointF();
                updateCursorShape();
                update();
                return true;
            }
        } else {
            delete movie;
        }
    }

    QImageReader reader(path);
    reader.setAutoTransform(true); // 按 EXIF 方向自动旋转
    const QSize declared = reader.size();
    if (declared.isValid()) {
        const qint64 pixels = qint64(declared.width()) * declared.height();
        if (pixels > kMaxSourcePixels || declared.width() > kMaxSourceSide ||
            declared.height() > kMaxSourceSide) {
            const QSize scaled = declared.scaled(QSize(kMaxSourceSide, kMaxSourceSide),
                                                 Qt::KeepAspectRatio);
            if (scaled.isValid())
                reader.setScaledSize(scaled);
        }
    }
    QImage image = reader.read();
    if (image.isNull()) {
        if (error) {
            *error = reader.errorString().isEmpty() ? QStringLiteral("无法读取图片")
                                                    : reader.errorString();
        }
        return false;
    }

    m_image = image;
    m_rotation = 0;
    m_fit = true;
    m_manualScale = 1.0;
    m_offset = QPointF();
    updateCursorShape();
    update();
    return true;
}

void ImageView::clear()
{
    if (m_movie) {
        m_movie->stop();
        m_movie->disconnect(this);
        m_movie->deleteLater();
        m_movie = nullptr;
    }
    m_image = QImage();
    m_rotation = 0;
    m_fit = true;
    m_manualScale = 1.0;
    m_offset = QPointF();
    m_panning = false;
    m_infoText.clear();
    m_slideshow = false;
    setCursor(Qt::ArrowCursor);
    update();
}

QSize ImageView::currentSourceSize() const
{
    if (m_movie) {
        const QPixmap pixmap = m_movie->currentPixmap();
        return pixmap.isNull() ? m_movie->frameRect().size() : pixmap.size();
    }
    return m_image.size();
}

QSize ImageView::sourceSize() const
{
    return currentSourceSize();
}

QSizeF ImageView::rotatedSize() const
{
    const QSize raw = currentSourceSize();
    if (m_rotation == 90 || m_rotation == 270)
        return QSizeF(raw.height(), raw.width());
    return QSizeF(raw.width(), raw.height());
}

double ImageView::fitScale() const
{
    const QSizeF src = rotatedSize();
    if (src.width() <= 0.0 || src.height() <= 0.0 || width() <= 0 || height() <= 0)
        return 1.0;
    const double fit = std::min(double(width()) / src.width(), double(height()) / src.height());
    // 适应窗口不放大：小图按 100% 居中显示，避免模糊。
    return qBound(kMinScale, std::min(1.0, fit), kMaxScale);
}

double ImageView::scale() const
{
    return m_fit ? fitScale() : m_manualScale;
}

void ImageView::setFitMode()
{
    m_fit = true;
    m_offset = QPointF();
    clampOffset();
    updateCursorShape();
    update();
    emit zoomChanged(scale(), true);
}

void ImageView::setActualScale()
{
    m_fit = false;
    m_manualScale = 1.0;
    m_offset = QPointF();
    clampOffset();
    updateCursorShape();
    update();
    emit zoomChanged(m_manualScale, false);
}

void ImageView::zoomBy(double factor)
{
    if (!hasImage() || factor <= 0.0)
        return;
    zoomAt(QPointF(width() / 2.0, height() / 2.0), factor);
}

void ImageView::zoomAt(const QPointF& anchor, double factor)
{
    if (!hasImage() || factor <= 0.0)
        return;
    const double before = scale();
    const double after = qBound(kMinScale, before * factor, kMaxScale);
    if (std::fabs(after - before) < 1e-6)
        return;
    // 锚点缩放：记录光标下对应的图像点，缩放后重新求解偏移让它仍停在光标下。
    const QPointF widgetCenter(width() / 2.0, height() / 2.0);
    const QPointF imagePoint = (anchor - widgetCenter - m_offset) / before;
    m_fit = false;
    m_manualScale = after;
    m_offset = anchor - widgetCenter - imagePoint * after;
    clampOffset();
    updateCursorShape();
    update();
    emit zoomChanged(after, false);
}

void ImageView::zoomStep(int direction)
{
    zoomBy(direction >= 0 ? kStepFactor : 1.0 / kStepFactor);
}

void ImageView::rotateClockwise()
{
    if (!hasImage())
        return;
    m_rotation = (m_rotation + 90) % 360;
    if (m_fit)
        m_offset = QPointF();
    else
        clampOffset();
    updateCursorShape();
    update();
    emit zoomChanged(scale(), m_fit);
}

void ImageView::setInfoText(const QString& text)
{
    if (m_infoText == text)
        return;
    m_infoText = text;
    update();
}

void ImageView::setSlideshowActive(bool active)
{
    if (m_slideshow == active)
        return;
    m_slideshow = active;
    update();
}

void ImageView::setInfoBottomMargin(int margin)
{
    margin = std::max(0, margin);
    if (m_infoBottomMargin == margin)
        return;
    m_infoBottomMargin = margin;
    update();
}

bool ImageView::canPan() const
{
    if (!hasImage())
        return false;
    const double s = scale();
    const QSizeF src = rotatedSize();
    return src.width() * s > width() + 0.5 || src.height() * s > height() + 0.5;
}

void ImageView::clampOffset()
{
    if (m_fit || !hasImage()) {
        m_offset = QPointF();
        return;
    }
    const double s = scale();
    const QSizeF src = rotatedSize();
    const double maxX = std::max(0.0, (src.width() * s - width()) / 2.0);
    const double maxY = std::max(0.0, (src.height() * s - height()) / 2.0);
    m_offset.setX(qBound(-maxX, maxX, m_offset.x()));
    m_offset.setY(qBound(-maxY, maxY, m_offset.y()));
}

void ImageView::updateCursorShape()
{
    if (m_panning) {
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (canPan())
        setCursor(Qt::OpenHandCursor);
    else
        setCursor(Qt::ArrowCursor);
}

void ImageView::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.fillRect(rect(), Theme::background());
    if (!hasImage())
        return;

    const QSize raw = currentSourceSize();
    const double s = scale();
    const QPointF center(width() / 2.0 + m_offset.x(), height() / 2.0 + m_offset.y());

    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.save();
    painter.translate(center);
    painter.rotate(m_rotation);
    const QRectF target(-raw.width() * s / 2.0, -raw.height() * s / 2.0,
                        raw.width() * s, raw.height() * s);
    if (m_movie) {
        const QPixmap pixmap = m_movie->currentPixmap();
        if (!pixmap.isNull())
            painter.drawPixmap(target, pixmap, QRectF(pixmap.rect()));
    } else {
        painter.drawImage(target, m_image, QRectF(m_image.rect()));
    }
    painter.restore();

    // 底部信息条：文件名 / 尺寸 / 序号 + 动态缩放比例。
    QString info = m_infoText;
    if (!info.isEmpty()) {
        info += QStringLiteral(" · %1%2")
                    .arg(qRound(s * 100.0))
                    .arg(m_fit ? QStringLiteral("（适应）") : QString());
        if (m_slideshow)
            info += QStringLiteral(" · 幻灯片播放中");
    }
    if (!info.isEmpty()) {
        QFont infoFont = font();
        infoFont.setPixelSize(12);
        painter.setFont(infoFont);
        const QFontMetricsF metrics(infoFont);
        const QSizeF textSize = metrics.size(Qt::TextSingleLine, info);
        const double pillW = textSize.width() + 28.0;
        const double pillH = textSize.height() + 12.0;
        QRectF pill((width() - pillW) / 2.0, height() - pillH - m_infoBottomMargin, pillW, pillH);
        if (pill.left() < 8.0) {
            pill.moveLeft(8.0);
            pill.setWidth(width() - 16.0);
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 150));
        painter.drawRoundedRect(pill, 8.0, 8.0);
        painter.setPen(QColor(238, 241, 248, 235));
        painter.drawText(pill, Qt::AlignCenter, info);
    }
}

void ImageView::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    clampOffset();
    updateCursorShape();
    update();
    // 适应窗口模式下画布尺寸变化会改变实际缩放比例，通知外部刷新比例显示。
    if (m_fit && hasImage())
        emit zoomChanged(scale(), true);
}

void ImageView::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && canPan()) {
        m_panning = true;
        m_panStart = event->globalPosition().toPoint();
        m_panOffsetStart = m_offset;
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void ImageView::mouseMoveEvent(QMouseEvent* event)
{
    if (m_panning && (event->buttons() & Qt::LeftButton)) {
        const QPoint delta = event->globalPosition().toPoint() - m_panStart;
        m_offset = m_panOffsetStart + QPointF(delta);
        clampOffset();
        update();
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void ImageView::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && m_panning) {
        m_panning = false;
        updateCursorShape();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void ImageView::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        if (m_fit)
            setActualScale();
        else
            setFitMode();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void ImageView::wheelEvent(QWheelEvent* event)
{
    const int delta = event->angleDelta().y();
    if (delta == 0) {
        event->ignore();
        return;
    }
    // 滚轮直接以光标为锚点缩放；按住 Shift 仍保留翻页。
    if (event->modifiers() & Qt::ShiftModifier) {
        emit stepRequested(delta < 0 ? 1 : -1);
        event->accept();
        return;
    }
    const double steps = delta / 120.0;
    const double factor =
        steps >= 0.0 ? std::pow(kStepFactor, steps) : std::pow(1.0 / kStepFactor, -steps);
    zoomAt(event->position(), factor);
    event->accept();
}

void ImageView::contextMenuEvent(QContextMenuEvent* event)
{
    emit contextMenuRequested(event->globalPos());
    event->accept();
}
