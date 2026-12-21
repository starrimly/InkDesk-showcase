#pragma once

// ---------------------------------------------------------------------------
// InkDesk MdIcons — header-only, crisp HiDPI Material-Symbols-style outlined
// vector icon painter.
//
// Every glyph is authored on a 24x24 logical grid as a stroked QPainterPath
// with round caps / round joins, then uniformly scaled into the target rect.
// Stroke width is normalised so it stays visually constant (in device pixels)
// regardless of the requested icon size, which keeps 16-20px icons crisp.
// ---------------------------------------------------------------------------

#include <QColor>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QRectF>
#include <QtGlobal>
#include <cmath>
#include <initializer_list>

namespace inkdesk {
namespace icons {

enum class IconId {
    None,
    Dashboard,
    Library,
    Manga,
    Queue,
    Toolbox,
    Search,
    Refresh,
    Send,
    Plus,
    Check,
    Close,
    Sun,
    Moon,
    Trash,
    Folder,
    Audit,
    Grid,
    List,
    Download,
    Device,
    Quote,
    Statistics
};

namespace detail {

constexpr qreal kGrid = 24.0;
constexpr qreal kPi = 3.14159265358979323846;

inline void addChevron(QPainterPath& p, const QPointF& a, const QPointF& tip, const QPointF& b) {
    p.moveTo(a);
    p.lineTo(tip);
    p.lineTo(b);
}

// Small rounded square used by the grid / dashboard glyphs.
inline void addTile(QPainterPath& p, qreal x, qreal y, qreal w, qreal h, qreal r = 2.2) {
    p.addRoundedRect(QRectF(x, y, w, h), r, r);
}

} // namespace detail

// Returns the stroked outline path for an icon, authored in a 24x24 box.
inline QPainterPath pathFor(IconId id) {
    using namespace detail;
    QPainterPath p;

    switch (id) {
    case IconId::None:
        break;

    case IconId::Dashboard:
        // Material "dashboard" bento layout.
        addTile(p, 3.2, 3.2, 7.4, 17.6, 2.0);
        addTile(p, 13.4, 3.2, 7.4, 7.4, 2.0);
        addTile(p, 13.4, 13.4, 7.4, 7.4, 2.0);
        break;

    case IconId::Library:
        // "library_books": closed book with spine + text rules.
        p.addRoundedRect(QRectF(4.6, 3.4, 14.8, 17.2), 1.8, 1.8);
        p.moveTo(9.0, 3.4);
        p.lineTo(9.0, 20.6);
        p.moveTo(11.6, 8.2);
        p.lineTo(16.4, 8.2);
        p.moveTo(11.6, 12.0);
        p.lineTo(16.4, 12.0);
        break;

    case IconId::Manga:
        // Illustrated page: framed image with sun + mountain ridge.
        p.addRoundedRect(QRectF(3.4, 4.2, 17.2, 15.6), 2.2, 2.2);
        p.addEllipse(QPointF(9.0, 9.4), 1.7, 1.7);
        p.moveTo(4.2, 17.0);
        p.lineTo(9.6, 12.2);
        p.lineTo(13.2, 15.4);
        p.lineTo(16.2, 12.6);
        p.lineTo(19.8, 16.2);
        break;

    case IconId::Queue:
        // Stacked queue rows with a leading status dot.
        addTile(p, 7.6, 4.6, 12.8, 3.8, 1.6);
        addTile(p, 7.6, 10.1, 12.8, 3.8, 1.6);
        addTile(p, 7.6, 15.6, 12.8, 3.8, 1.6);
        p.addEllipse(QPointF(4.4, 6.5), 1.15, 1.15);
        p.addEllipse(QPointF(4.4, 12.0), 1.15, 1.15);
        p.addEllipse(QPointF(4.4, 17.5), 1.15, 1.15);
        break;

    case IconId::Toolbox:
        // Open-end spanner: diagonal handle + C-shaped jaw.
        p.moveTo(4.8, 19.8);
        p.lineTo(7.0, 21.4);
        p.lineTo(13.4, 13.6);
        p.lineTo(11.0, 11.4);
        p.closeSubpath();
        p.arcMoveTo(QRectF(10.4, 2.6, 10.6, 10.6), 18.0);
        p.arcTo(QRectF(10.4, 2.6, 10.6, 10.6), 18.0, 302.0);
        break;

    case IconId::Search:
        p.addEllipse(QPointF(10.6, 10.6), 6.1, 6.1);
        p.moveTo(15.2, 15.2);
        p.lineTo(20.2, 20.2);
        break;

    case IconId::Refresh:
        p.arcMoveTo(QRectF(4.4, 4.4, 15.2, 15.2), 62.0);
        p.arcTo(QRectF(4.4, 4.4, 15.2, 15.2), 62.0, 268.0);
        addChevron(p, QPointF(12.2, 3.0), QPointF(16.9, 4.7), QPointF(15.3, 9.3));
        break;

    case IconId::Send:
        // Paper plane with the classic centre notch.
        p.moveTo(20.8, 12.0);
        p.lineTo(3.6, 3.8);
        p.lineTo(6.9, 12.0);
        p.lineTo(3.6, 20.2);
        p.closeSubpath();
        p.moveTo(6.9, 12.0);
        p.lineTo(20.8, 12.0);
        break;

    case IconId::Plus:
        p.moveTo(12.0, 4.6);
        p.lineTo(12.0, 19.4);
        p.moveTo(4.6, 12.0);
        p.lineTo(19.4, 12.0);
        break;

    case IconId::Check:
        addChevron(p, QPointF(4.8, 12.6), QPointF(9.8, 17.6), QPointF(19.4, 6.6));
        break;

    case IconId::Close:
        p.moveTo(6.0, 6.0);
        p.lineTo(18.0, 18.0);
        p.moveTo(18.0, 6.0);
        p.lineTo(6.0, 18.0);
        break;

    case IconId::Sun:
        p.addEllipse(QPointF(12.0, 12.0), 4.1, 4.1);
        for (int i = 0; i < 8; ++i) {
            const qreal a = (kPi / 4.0) * i;
            const qreal ca = std::cos(a);
            const qreal sa = std::sin(a);
            p.moveTo(QPointF(12.0 + ca * 7.0, 12.0 + sa * 7.0));
            p.lineTo(QPointF(12.0 + ca * 9.1, 12.0 + sa * 9.1));
        }
        break;

    case IconId::Moon: {
        // Crescent authored with cubics so it reads crisply at 14px.
        p.moveTo(19.6, 5.6);
        p.cubicTo(12.6, 4.6, 6.0, 9.6, 6.0, 15.6);
        p.cubicTo(6.0, 18.6, 7.7, 20.5, 10.2, 21.2);
        p.cubicTo(6.6, 18.4, 7.0, 12.2, 11.3, 8.8);
        p.cubicTo(13.7, 7.0, 16.6, 6.1, 19.6, 5.6);
        p.closeSubpath();
        break;
    }

    case IconId::Trash:
        p.moveTo(4.4, 7.2);
        p.lineTo(19.6, 7.2);
        p.moveTo(9.2, 7.2);
        p.lineTo(9.2, 4.6);
        p.lineTo(14.8, 4.6);
        p.lineTo(14.8, 7.2);
        p.moveTo(6.4, 7.2);
        p.lineTo(7.4, 20.1);
        p.lineTo(16.6, 20.1);
        p.lineTo(17.6, 7.2);
        p.moveTo(10.6, 10.6);
        p.lineTo(10.9, 16.8);
        p.moveTo(13.4, 10.6);
        p.lineTo(13.1, 16.8);
        break;

    case IconId::Folder:
        p.moveTo(3.6, 18.6);
        p.lineTo(3.6, 6.6);
        p.quadTo(3.6, 5.4, 4.8, 5.4);
        p.lineTo(9.0, 5.4);
        p.lineTo(11.2, 8.0);
        p.lineTo(19.2, 8.0);
        p.quadTo(20.4, 8.0, 20.4, 9.2);
        p.lineTo(20.4, 17.4);
        p.quadTo(20.4, 18.6, 19.2, 18.6);
        p.closeSubpath();
        break;

    case IconId::Audit:
        // Clipboard with a verification check.
        p.addRoundedRect(QRectF(4.6, 4.2, 14.8, 16.4), 2.0, 2.0);
        p.addRoundedRect(QRectF(8.8, 2.6, 6.4, 3.6), 1.2, 1.2);
        addChevron(p, QPointF(8.4, 13.2), QPointF(10.9, 15.7), QPointF(15.6, 10.6));
        break;

    case IconId::Grid:
        // 3x3 module grid.
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                addTile(p, 3.6 + c * 6.0, 3.6 + r * 6.0, 4.2, 4.2, 1.2);
            }
        }
        break;

    case IconId::List:
        for (int i = 0; i < 3; ++i) {
            const qreal y = 6.4 + i * 5.6;
            p.addEllipse(QPointF(4.6, y), 1.1, 1.1);
            p.moveTo(8.4, y);
            p.lineTo(19.6, y);
        }
        break;

    case IconId::Download:
        p.moveTo(12.0, 3.8);
        p.lineTo(12.0, 15.2);
        addChevron(p, QPointF(7.2, 10.8), QPointF(12.0, 15.6), QPointF(16.8, 10.8));
        p.moveTo(4.2, 16.4);
        p.lineTo(4.2, 19.6);
        p.lineTo(19.8, 19.6);
        p.lineTo(19.8, 16.4);
        break;

    case IconId::Device:
        // E-reader: rounded slab, screen rule and home dot.
        p.addRoundedRect(QRectF(5.4, 2.6, 13.2, 18.8), 2.4, 2.4);
        p.moveTo(8.6, 6.2);
        p.lineTo(15.4, 6.2);
        p.addEllipse(QPointF(12.0, 18.4), 1.15, 1.15);
        break;

    case IconId::Statistics:
        p.moveTo(3, 20); p.lineTo(21, 20);
        p.addRoundedRect(QRectF(4, 10, 3, 7), 1, 1);
        p.addRoundedRect(QRectF(10.5, 4, 3, 13), 1, 1);
        p.addRoundedRect(QRectF(17, 7, 3, 10), 1, 1);
        break;

    case IconId::Quote:
        // Quote / note glyph: speech bubble with a tail and two text rules.
        p.addRoundedRect(QRectF(3.4, 3.6, 17.2, 13.0), 3.0, 3.0);
        p.moveTo(8.4, 16.2);
        p.lineTo(8.4, 21.0);
        p.lineTo(12.6, 16.6);
        p.moveTo(7.6, 8.4);
        p.lineTo(16.4, 8.4);
        p.moveTo(7.6, 11.6);
        p.lineTo(13.4, 11.6);
        break;
    }

    return p;
}

// Paint @p id into @p rect with a uniform, resolution-independent stroke.
inline void paint(QPainter& p, IconId id, const QRectF& rect, const QColor& color,
                  double strokeWidth = 1.6) {
    if (id == IconId::None || rect.isEmpty() || !color.isValid() || color.alpha() == 0) return;

    const qreal side = qMin(rect.width(), rect.height());
    if (side <= 0.0) return;

    const qreal s = side / detail::kGrid;
    if (s <= 0.0) return;

    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.translate(rect.center());
    p.scale(s, s);
    p.translate(-detail::kGrid / 2.0, -detail::kGrid / 2.0);

    QPen pen(color);
    pen.setWidthF(qMax(0.05, strokeWidth / s)); // constant visual width
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    pen.setCosmetic(false);

    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    p.drawPath(pathFor(id));
    p.restore();
}

// Build a multi-resolution QIcon (1x / 2x / 3x) so icons stay crisp on HiDPI.
inline QIcon makeQIcon(IconId id, const QColor& color, int size = 18) {
    QIcon icon;
    if (id == IconId::None || size <= 0) return icon;

    for (double dpr : {1.0, 2.0, 3.0}) {
        QPixmap pm(qRound(size * dpr), qRound(size * dpr));
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        paint(p, id, QRectF(0, 0, size, size), color);
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

} // namespace icons
} // namespace inkdesk
