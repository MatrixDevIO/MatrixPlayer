#pragma once

#include <QString>

class QWidget;

// Reparents a Qt top-level window into the Windows desktop wallpaper layer
// (Progman / WorkerW).  No-op on other platforms.
namespace WallpaperMode {

bool isSupported();

bool enter(QWidget* window, QString* error = nullptr);

void leave(QWidget* window);

bool isActive();

} // namespace WallpaperMode
