#pragma once

#include <QColor>
#include <QString>

class QApplication;

namespace Theme {

QColor accent();
QColor accentSecondary();
QColor background();
QColor surface();
QColor textPrimary();
QColor textSecondary();
QColor border();

QString styleSheet();
void apply(QApplication& app);

} // namespace Theme
