#include "theme/WindowBackdrop.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#endif

namespace inkdesk {

// Applies the native Windows 11 caption / border colours plus the immersive
// dark-mode flag so the DWM title bar blends seamlessly into the paper canvas.
// Kept intentionally allocation-free and cheap: a handful of DwmSetWindowAttribute
// calls, safe to invoke on every theme change (including mid-transition).
void WindowBackdrop::applyTitleBarTheme(QWidget* window, const ThemePalette& palette) {
#ifdef Q_OS_WIN
    if (!window) return;
    HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd) return;

    const BOOL dark = (palette.duskFactor >= 0.5) ? TRUE : FALSE;
    constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
    constexpr DWORD kDwmwaBorderColor = 34;
    constexpr DWORD kDwmwaCaptionColor = 35;
    constexpr DWORD kDwmwaTextColor = 36;

    DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode, &dark, sizeof(dark));

    const COLORREF captionRef = RGB(palette.bgCanvas.red(), palette.bgCanvas.green(), palette.bgCanvas.blue());
    const COLORREF textRef = RGB(palette.inkPrimary.red(), palette.inkPrimary.green(), palette.inkPrimary.blue());
    // Border tracks the sidebar tone so the window edge reads as paper, not chrome.
    const QColor border = palette.duskFactor >= 0.5 ? palette.bgSidebar : palette.hairlineStrong;
    const COLORREF borderRef = RGB(border.red(), border.green(), border.blue());

    DwmSetWindowAttribute(hwnd, kDwmwaCaptionColor, &captionRef, sizeof(captionRef));
    DwmSetWindowAttribute(hwnd, kDwmwaTextColor, &textRef, sizeof(textRef));
    DwmSetWindowAttribute(hwnd, kDwmwaBorderColor, &borderRef, sizeof(borderRef));
#else
    Q_UNUSED(window);
    Q_UNUSED(palette);
#endif
}

} // namespace inkdesk
