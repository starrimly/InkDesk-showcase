#pragma once

#include "theme/ThemePalette.h"
#include <QWidget>

namespace inkdesk {

class WindowBackdrop {
public:
    static void applyTitleBarTheme(QWidget* window, const ThemePalette& palette);
};

} // namespace inkdesk
