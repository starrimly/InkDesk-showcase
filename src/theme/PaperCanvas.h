#pragma once

#include <QPainter>
#include <QPixmap>
#include <QWidget>

namespace inkdesk {

// Lightweight, fully-cached xuan-paper renderer.
//
// The 256x256 procedural grain tiles are generated exactly once (static,
// per app run) and then only blitted with drawTiledPixmap, so painting a
// full-window paper backdrop costs one tiled blit plus one radial gradient.
class PaperCanvas {
public:
    static const QPixmap& dawnNoiseTile();
    static const QPixmap& duskNoiseTile();

    // Paints background + gentle warm ambient glow + subtle paper grain.
    static void paintPaperRect(QPainter& painter, const QRect& rect, bool sunken = false);
};

class PaperBackgroundWidget : public QWidget {
    Q_OBJECT
public:
    explicit PaperBackgroundWidget(bool sunken = false, QWidget* parent = nullptr);
    void setSunken(bool sunken);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    bool m_sunken = false;
};

} // namespace inkdesk
