#pragma once

#include "core/AppConfig.h"
#include "theme/ThemePalette.h"

#include <QFont>
#include <QObject>
#include <QPixmap>
#include <QVariantAnimation>
#include <QWidget>

#include <functional>

namespace inkdesk {

// Central palette + global stylesheet authority.
//
// Theme switches are now a *single* atomic QSS application: the dawn/dusk
// global stylesheets are pre-built once and cached, and setMode() lands the
// new palette in one shot. Perceived smoothness comes from the
// ThemeTransitionOverlay cross-fade (a snapshot of the old window fades out
// on top of the already-restyled window) instead of N throttled
// qApp->setStyleSheet() storms during a palette animation.
class ThemeManager : public QObject {
    Q_OBJECT
public:
    static ThemeManager& instance();

    ThemeMode mode() const { return m_mode; }
    bool isDusk() const { return m_mode == ThemeMode::Dusk; }
    bool microGlowEnabled() const { return m_microGlowEnabled; }
    const ThemePalette& palette() const { return m_current; }

    void setMode(ThemeMode mode, bool animated = true);
    void toggleMode(bool animated = true);
    void setMicroGlowEnabled(bool enabled);

    QString buildGlobalStyleSheet() const;

    // Force a stylesheet push right now (used on startup / after a snap change).
    void applyStyleSheetNow();

    // --- lightweight test telemetry (zero cost in release paths) -----------
    int styleSheetBuildCount() const { return m_styleSheetBuildCount; }
    int styleSheetApplyCount() const { return m_styleSheetApplyCount; }
    void resetTelemetryForTest();

    static QFont displayFont(int pixelSize = 22, QFont::Weight weight = QFont::DemiBold);
    static QFont uiFont(int pixelSize = 13, QFont::Weight weight = QFont::Normal);
    static QFont monoFont(int pixelSize = 12, QFont::Weight weight = QFont::Normal);

    static constexpr int kTransitionMs = 240;
    static constexpr int kStyleSheetThrottleMs = 66; // kept for API compatibility

signals:
    void paletteUpdated();
    void modeChanged(inkdesk::ThemeMode newMode);
    void microGlowChanged(bool enabled);

private:
    ThemeManager();

    QString buildModeStyleSheet(const ThemePalette& p) const;

    ThemeMode m_mode = ThemeMode::Dawn;
    bool m_microGlowEnabled = true;
    ThemePalette m_dawn = ThemePalette::dawn();
    ThemePalette m_dusk = ThemePalette::dusk();
    ThemePalette m_current = ThemePalette::dawn();

    mutable QString m_cachedDawnQss;
    mutable QString m_cachedDuskQss;
    mutable int m_styleSheetBuildCount = 0;
    int m_styleSheetApplyCount = 0;
};

// Window-level double-buffered snapshot cross-fade overlay.
//
// Grabs the host window as a pixmap, lets `applySwitch` restyle everything
// underneath in one atomic pass, then fades the stale snapshot out on top so
// the switch reads as one silky dissolve instead of a hard repaint.
class ThemeTransitionOverlay : public QWidget {
    Q_OBJECT
public:
    // Falls back to a plain applySwitch() (no overlay) when the host is
    // unusable, micro-glow is off, or smoke-test mode is active.
    static void runCrossFade(QWidget* hostWindow, const std::function<void()>& applySwitch,
                             int durationMs = 200);

    ~ThemeTransitionOverlay() override;

protected:
    void paintEvent(QPaintEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    ThemeTransitionOverlay(QWidget* host, QPixmap snapshot, int durationMs);

    void destroyOverlay();

    QWidget* m_host = nullptr;
    QPixmap m_snapshot;
    QVariantAnimation m_fade;
    double m_opacity = 1.0;
};

} // namespace inkdesk
