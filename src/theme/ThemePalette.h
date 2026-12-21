#pragma once

#include <QColor>
#include <algorithm>

namespace inkdesk {

// ---------------------------------------------------------------------------
// InkDesk "Dawn / Dusk Paper" tonal system.
//
// Monet-inspired water garden, with Material Design tonal roles:
//   bgCanvas / bgSidebar / bgCard / bgCardHover / bgInput
//   textPrimary / textSecondary / textMuted
//
// All legacy field names (bgSurface, inkPrimary, ...) are kept alive and are
// kept numerically in sync with the MD3 tokens so existing UI code keeps
// compiling and rendering correctly.
// ---------------------------------------------------------------------------
struct ThemePalette {
    // ---- Surfaces (legacy names) -----------------------------------------
    QColor bgCanvas;
    QColor bgSurface;      // == bgCard
    QColor bgSurfaceHover; // == bgCardHover
    QColor bgSunken;       // == bgInput

    // ---- Text (legacy names) ---------------------------------------------
    QColor inkPrimary;   // == textPrimary
    QColor inkSecondary; // == textSecondary
    QColor inkMuted;     // == textMuted

    QColor hairline;
    QColor hairlineStrong;

    QColor accentPrimary;
    QColor accentPrimaryHover;
    QColor accentOnPrimary;
    QColor accentSoft;

    QColor accentSage;
    QColor accentSageSoft;
    QColor accentWarn;
    QColor accentWarnSoft;
    QColor accentDanger;
    QColor accentOnDanger;
    QColor iris, irisSoft;
    QColor rose, roseSoft;

    QColor glowColor;
    QColor glowRim;
    QColor sweepHighlight;

    double paperNoiseAlpha = 0.022;
    double duskFactor = 0.0; // 0.0 = Dawn, 1.0 = Dusk

    // ---- Material Design 3 tonal roles (canonical aliases) ---------------
    QColor bgSidebar;   // navigation rail
    QColor bgCard;      // elevated card surface
    QColor bgCardHover; // state-layer lift
    QColor bgInput;     // tonal input container
    QColor textPrimary;
    QColor textSecondary;
    QColor textMuted;

    bool isDark() const { return duskFactor >= 0.5; }

    // Water lilies on pale, cool paper.
    static ThemePalette dawn() {
        ThemePalette p;
        p.bgCanvas = QColor(0xF2F7F6);
        p.bgSidebar = QColor(0xE2EFEE);
        p.bgCard = QColor(0xFDFFFE);
        p.bgCardHover = QColor(0xF0F7F6);
        p.bgInput = QColor(0xEEF4F4);

        p.textPrimary = QColor(0x1C343C);
        p.textSecondary = QColor(0x405960);
        p.textMuted = QColor(0x566B71);

        p.hairline = QColor(0xD4E3E2);
        p.hairlineStrong = QColor(0xB5CCCB);

        p.accentPrimary = QColor(0x20666B);
        p.accentPrimaryHover = QColor(0x19555B);
        p.accentOnPrimary = QColor(0xFFFFFF);
        p.accentSoft = QColor(0xC9E9E6);

        p.accentSage = QColor(0x386849);
        p.accentSageSoft = QColor(0xDDF0E0);
        p.accentWarn = QColor(0x895518);
        p.accentWarnSoft = QColor(0xF9ECD2);
        p.accentDanger = QColor(0xA7384A);
        p.accentOnDanger = QColor(0xFFFFFF);

        p.iris = QColor(0x5B568F);
        p.irisSoft = QColor(0xEAE7F9);
        p.rose = QColor(0x914C6B);
        p.roseSoft = QColor(0xF6E2EC);
        p.syncAliases();
        p.glowColor = p.accentPrimary;
        p.glowColor.setAlpha(34);
        p.glowRim = p.accentPrimary;
        p.glowRim.setAlpha(84);
        p.sweepHighlight = QColor(246, 255, 254, 120);
        p.paperNoiseAlpha = 0.014;
        p.duskFactor = 0.0;
        return p;
    }

    // Blue hour, with mint highlights against a deep indigo surface.
    static ThemePalette dusk() {
        ThemePalette p;
        p.bgCanvas = QColor(0x111C29);
        p.bgSidebar = QColor(0x172636);
        p.bgCard = QColor(0x1E2E3E);
        p.bgCardHover = QColor(0x273B4C);
        p.bgInput = QColor(0x162432);

        p.textPrimary = QColor(0xE6F1F5);
        p.textSecondary = QColor(0xC0D2DC);
        p.textMuted = QColor(0x9BB3BF);

        p.hairline = QColor(0x33485B);
        p.hairlineStrong = QColor(0x496278);

        p.accentPrimary = QColor(0x8FDAD6);
        p.accentPrimaryHover = QColor(0xA6E9DF);
        p.accentOnPrimary = QColor(0x0C343A);
        p.accentSoft = QColor(0x244952);

        p.accentSage = QColor(0xA6DBAC);
        p.accentSageSoft = QColor(0x26463D);
        p.accentWarn = QColor(0xF1C78E);
        p.accentWarnSoft = QColor(0x4C3C2D);
        p.accentDanger = QColor(0xFFAFBA);
        p.accentOnDanger = QColor(0x4D1021);

        p.iris = QColor(0xC4BDFF);
        p.irisSoft = QColor(0x3A395E);
        p.rose = QColor(0xF3B6D2);
        p.roseSoft = QColor(0x4C334E);
        p.syncAliases();
        p.glowColor = p.accentPrimary;
        p.glowColor.setAlpha(44);
        p.glowRim = p.accentPrimary;
        p.glowRim.setAlpha(100);
        p.sweepHighlight = QColor(200, 250, 247, 105);
        p.paperNoiseAlpha = 0.016;
        p.duskFactor = 1.0;
        return p;
    }

    void syncAliases() {
        bgSurface = bgCard;
        bgSurfaceHover = bgCardHover;
        bgSunken = bgInput;
        inkPrimary = textPrimary;
        inkSecondary = textSecondary;
        inkMuted = textMuted;
    }

    static QColor lerpColor(const QColor& a, const QColor& b, double t) {
        t = std::clamp(t, 0.0, 1.0);
        return QColor(
            static_cast<int>(a.red() + (b.red() - a.red()) * t),
            static_cast<int>(a.green() + (b.green() - a.green()) * t),
            static_cast<int>(a.blue() + (b.blue() - a.blue()) * t),
            static_cast<int>(a.alpha() + (b.alpha() - a.alpha()) * t));
    }

    static ThemePalette lerp(const ThemePalette& a, const ThemePalette& b, double t) {
        ThemePalette p;
        p.bgCanvas = lerpColor(a.bgCanvas, b.bgCanvas, t);
        p.bgSidebar = lerpColor(a.bgSidebar, b.bgSidebar, t);
        p.bgCard = lerpColor(a.bgCard, b.bgCard, t);
        p.bgCardHover = lerpColor(a.bgCardHover, b.bgCardHover, t);
        p.bgInput = lerpColor(a.bgInput, b.bgInput, t);

        p.bgSurface = lerpColor(a.bgSurface, b.bgSurface, t);
        p.bgSurfaceHover = lerpColor(a.bgSurfaceHover, b.bgSurfaceHover, t);
        p.bgSunken = lerpColor(a.bgSunken, b.bgSunken, t);

        p.inkPrimary = lerpColor(a.inkPrimary, b.inkPrimary, t);
        p.inkSecondary = lerpColor(a.inkSecondary, b.inkSecondary, t);
        p.inkMuted = lerpColor(a.inkMuted, b.inkMuted, t);
        p.textPrimary = p.inkPrimary;
        p.textSecondary = p.inkSecondary;
        p.textMuted = p.inkMuted;

        p.hairline = lerpColor(a.hairline, b.hairline, t);
        p.hairlineStrong = lerpColor(a.hairlineStrong, b.hairlineStrong, t);

        p.accentPrimary = lerpColor(a.accentPrimary, b.accentPrimary, t);
        p.accentPrimaryHover = lerpColor(a.accentPrimaryHover, b.accentPrimaryHover, t);
        p.accentOnPrimary = lerpColor(a.accentOnPrimary, b.accentOnPrimary, t);
        p.accentSoft = lerpColor(a.accentSoft, b.accentSoft, t);

        p.accentSage = lerpColor(a.accentSage, b.accentSage, t);
        p.accentSageSoft = lerpColor(a.accentSageSoft, b.accentSageSoft, t);
        p.accentWarn = lerpColor(a.accentWarn, b.accentWarn, t);
        p.accentWarnSoft = lerpColor(a.accentWarnSoft, b.accentWarnSoft, t);
        p.accentDanger = lerpColor(a.accentDanger, b.accentDanger, t);

        p.accentOnDanger = lerpColor(a.accentOnDanger, b.accentOnDanger, t);
        p.iris = lerpColor(a.iris, b.iris, t);
        p.irisSoft = lerpColor(a.irisSoft, b.irisSoft, t);
        p.rose = lerpColor(a.rose, b.rose, t);
        p.roseSoft = lerpColor(a.roseSoft, b.roseSoft, t);

        p.glowColor = lerpColor(a.glowColor, b.glowColor, t);
        p.glowRim = lerpColor(a.glowRim, b.glowRim, t);
        p.sweepHighlight = lerpColor(a.sweepHighlight, b.sweepHighlight, t);

        p.paperNoiseAlpha = a.paperNoiseAlpha + (b.paperNoiseAlpha - a.paperNoiseAlpha) * t;
        p.duskFactor = a.duskFactor + (b.duskFactor - a.duskFactor) * t;
        return p;
    }
};

} // namespace inkdesk
