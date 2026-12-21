#include "theme/PaperCanvas.h"
#include "theme/ThemeManager.h"

#include <QImage>
#include <QRadialGradient>
#include <cstdint>

namespace inkdesk {

namespace {

// Deterministic xorshift32 -> reproducible organic xuan-paper grain with fine
// horizontal fibres. Generous use of neighbouring values keeps the tile soft
// and airy instead of TV-static noisy.
QPixmap buildPaperGrainTile(bool darkMode) {
    constexpr int kSize = 256;
    QImage img(kSize, kSize, QImage::Format_ARGB32_Premultiplied);
    uint32_t state = darkMode ? 0x4455534Bu : 0x50415052u;
    auto nextRand = [&]() -> uint32_t {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    };

    // Subtle fibre modulation per row for authentic cotton / xuan paper feel.
    int rowBias[kSize];
    for (int y = 0; y < kSize; ++y) {
        rowBias[y] = static_cast<int>(nextRand() % 7) - 3;
    }

    for (int y = 0; y < kSize; ++y) {
        QRgb* line = reinterpret_cast<QRgb*>(img.scanLine(y));
        const int bias = rowBias[y];
        for (int x = 0; x < kSize; ++x) {
            const uint32_t r = nextRand();
            const int n = static_cast<int>(r & 0xFF) - 128;
            const int v = std::clamp(128 + n / 3 + bias * 3, 0, 255);
            // Very low alpha: the tile is a whisper of tooth, not visible noise.
            const int alpha = (r & 0x7) == 0 ? 20 : 9;
            if (darkMode) {
                const int warm = std::clamp(v + 16, 0, 255);
                line[x] = qRgba(warm * alpha / 255, (warm - 6) * alpha / 255,
                                (warm - 14) * alpha / 255, alpha);
            } else {
                // Warm sepia ink micro-speckle on bright rice paper.
                const int tint = v < 128 ? 96 : 232;
                line[x] = qRgba(tint * alpha / 255, (tint - 6) * alpha / 255,
                                (tint - 16) * alpha / 255, alpha);
            }
        }
    }
    return QPixmap::fromImage(img);
}

} // namespace

const QPixmap& PaperCanvas::dawnNoiseTile() {
    static const QPixmap tile = buildPaperGrainTile(false);
    return tile;
}

const QPixmap& PaperCanvas::duskNoiseTile() {
    static const QPixmap tile = buildPaperGrainTile(true);
    return tile;
}

void PaperCanvas::paintPaperRect(QPainter& painter, const QRect& rect, bool sunken) {
    if (rect.isEmpty()) return;

    const ThemePalette& p = ThemeManager::instance().palette();
    const bool dark = p.duskFactor >= 0.5;

    const QColor paper = sunken ? p.bgSidebar : p.bgCanvas;
    QLinearGradient wash(rect.topLeft(), sunken ? rect.bottomLeft() : rect.bottomRight());
    wash.setColorAt(0, ThemePalette::lerpColor(paper, p.accentSoft, sunken ? 0.33 : 0.14));
    wash.setColorAt(0.5, paper);
    wash.setColorAt(1, ThemePalette::lerpColor(paper, p.irisSoft, sunken ? 0.47 : 0.22));
    painter.fillRect(rect, wash);

    // Paper tooth: one cached tiled blit, opacity derived from the palette so
    // the Dawn/Dusk cross-fade stays continuous.
    painter.save();
    painter.setOpacity(std::clamp(p.paperNoiseAlpha / 0.022 * 0.62, 0.30, 0.85));
    painter.drawTiledPixmap(rect, dark ? duskNoiseTile() : dawnNoiseTile());
    painter.restore();
}

PaperBackgroundWidget::PaperBackgroundWidget(bool sunken, QWidget* parent)
    : QWidget(parent), m_sunken(sunken) {
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    connect(&ThemeManager::instance(), &ThemeManager::paletteUpdated, this,
            qOverload<>(&QWidget::update));
}

void PaperBackgroundWidget::setSunken(bool sunken) {
    if (m_sunken == sunken) return;
    m_sunken = sunken;
    update();
}

void PaperBackgroundWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    PaperCanvas::paintPaperRect(p, rect(), m_sunken);
}

} // namespace inkdesk
