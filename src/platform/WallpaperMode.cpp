#include "platform/WallpaperMode.h"

#include <QWidget>

#ifdef Q_OS_WIN
#include <windows.h>

namespace {

HWND g_attached = nullptr;

BOOL CALLBACK findWallpaperWorker(HWND topLevel, LPARAM parameter)
{
    auto** result = reinterpret_cast<HWND*>(parameter);
    HWND shellView = FindWindowExW(topLevel, nullptr, L"SHELLDLL_DefView", nullptr);
    if (shellView) {
        // The wallpaper WorkerW is the sibling that follows the window hosting
        // SHELLDLL_DefView.
        HWND sibling = FindWindowExW(nullptr, topLevel, L"WorkerW", nullptr);
        if (sibling) {
            *result = sibling;
            return FALSE;
        }
        *result = topLevel;
        return FALSE;
    }
    return TRUE;
}

HWND resolveWallpaperWorker()
{
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (!progman)
        return nullptr;

    // Ask Explorer to spawn the WorkerW used for wallpaper rendering.
    SendMessageTimeoutW(progman, 0x052C, 0, 0, SMTO_NORMAL, 1200, nullptr);

    HWND result = nullptr;
    EnumWindows(findWallpaperWorker, reinterpret_cast<LPARAM>(&result));
    if (result)
        return result;

    // Windows 11 sometimes does not create WorkerW; Progman itself works.
    return progman;
}

} // namespace
#endif

namespace WallpaperMode {

bool isSupported()
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

bool enter(QWidget* window, QString* error)
{
#ifdef Q_OS_WIN
    if (!window || g_attached) {
        if (error)
            *error = QStringLiteral("壁纸模式状态无效");
        return false;
    }

    HWND hwnd = reinterpret_cast<HWND>(window->winId());
    HWND worker = resolveWallpaperWorker();
    if (!worker) {
        if (error)
            *error = QStringLiteral("未找到 Windows 桌面壁纸层（Progman/WorkerW）");
        return false;
    }

    // 先把窗口改成子窗口样式，再挂到 WorkerW 下。不要先 SW_HIDE：
    // 隐藏会让 Qt 认为窗口不可见，后续即使原生层重新显示也不会再绘制。
    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    style &= ~(WS_CAPTION | WS_THICKFRAME | WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX |
               WS_MAXIMIZEBOX);
    style |= WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN;
    SetWindowLongPtrW(hwnd, GWL_STYLE, style);

    LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    exStyle |= WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW;
    exStyle &= ~WS_EX_APPWINDOW;
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, exStyle);

    SetParent(hwnd, worker);

    RECT client{};
    GetClientRect(worker, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;

    SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, width > 0 ? width : 1920,
                 height > 0 ? height : 1080,
                 SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);

    g_attached = hwnd;
    return true;
#else
    Q_UNUSED(window);
    Q_UNUSED(error);
    return false;
#endif
}

void leave(QWidget* window)
{
#ifdef Q_OS_WIN
    if (!window)
        return;
    HWND hwnd = reinterpret_cast<HWND>(window->winId());
    ShowWindow(hwnd, SW_HIDE);
    SetParent(hwnd, nullptr);
    if (g_attached == hwnd)
        g_attached = nullptr;
#else
    Q_UNUSED(window);
#endif
}

bool isActive()
{
#ifdef Q_OS_WIN
    return g_attached != nullptr;
#else
    return false;
#endif
}

} // namespace WallpaperMode
