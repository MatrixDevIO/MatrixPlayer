#include "ui/WallpaperWindow.h"

#include "core/VideoRender.h"

#include <QGuiApplication>
#include <QPainter>
#include <QScreen>

WallpaperWindow::WallpaperWindow(QWidget* parent)
    : QWidget(parent)
{
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_TranslucentBackground, false);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setAutoFillBackground(false);
    setAttribute(Qt::WA_DeleteOnClose, false);
    setCursor(Qt::BlankCursor);

    QRect virtualGeometry;
    for (QScreen* screen : QGuiApplication::screens())
        virtualGeometry = virtualGeometry.united(screen->geometry());
    if (virtualGeometry.isEmpty())
        virtualGeometry = QRect(0, 0, 1920, 1080);
    setGeometry(virtualGeometry);

    m_render = new VideoRender(this);
    m_render->setGeometry(rect());
}

void WallpaperWindow::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::black);
}

void WallpaperWindow::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (m_render)
        m_render->setGeometry(rect());
}
