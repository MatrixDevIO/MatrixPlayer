#pragma once

#include <QIcon>
#include <QPixmap>

class QPainter;
class QRectF;

// Vector brand mark: a hexagonal "matrix prism" with a play core.  The same
// drawing routine is used for the application icon, the title bar and the
// animated intro screen so the identity stays consistent everywhere.
namespace BrandLogo {

void paint(QPainter& painter, const QRectF& rect, bool withBackground = true,
           qreal glow = 0.0);

QPixmap pixmap(int size, bool withBackground = true);

QIcon icon();

} // namespace BrandLogo
