#include "ui/CalibreLibraryView.h"
#include "core/library/MetadataCleaner.h"
#include "theme/MdIcons.h"
#include "theme/ThemeManager.h"

#include <QCheckBox>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QHash>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QRadialGradient>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent>
#include <algorithm>

namespace inkdesk {

namespace {

constexpr int kMinCellWidth = 180;
constexpr int kCellGap = 6;
constexpr int kCardHeight = 264;
constexpr int kCoverHeight = 138;
constexpr int kCardPadding = 12;

QStringList wrapTwoLines(const QString& text, const QFontMetrics& fm, int width) {
    QStringList lines;
    if (text.isEmpty() || width <= 0) return lines;

    if (fm.horizontalAdvance(text) <= width) {
        lines.append(text);
        return lines;
    }

    int lo = 1;
    int hi = text.size();
    while (lo < hi) {
        const int mid = (lo + hi + 1) / 2;
        if (fm.horizontalAdvance(text.left(mid)) <= width) {
            lo = mid;
        } else {
            hi = mid - 1;
        }
    }
    // Keep a trailing Latin word or volume number intact where it fits.
    if (lo < text.size() && text[lo].isLetterOrNumber() && text[lo].unicode() < 128) {
        int start = lo;
        while (start > 0 && text[start - 1].isLetterOrNumber() && text[start - 1].unicode() < 128)
            --start;
        if (start > 0 && start >= lo / 2) lo = start;
    }
    lines.append(text.left(lo).trimmed());
    const QString rest = text.mid(lo).trimmed();
    if (!rest.isEmpty()) {
        lines.append(fm.elidedText(rest, Qt::ElideRight, width));
    }
    return lines;
}

int drawBadge(QPainter* painter, qreal x, qreal y, const QString& text,
              const QColor& bg, const QColor& fg, const QColor& edge,
              const QFont& font) {
    if (text.isEmpty()) return 0;
    painter->setFont(font);
    const QFontMetrics fm(font);
    const int w = fm.horizontalAdvance(text) + 14;
    const int h = 20;
    const QRectF r(x, y, w, h);
    QPainterPath path;
    path.addRoundedRect(r, h / 2.0, h / 2.0);
    painter->fillPath(path, bg);
    painter->setPen(QPen(edge, 1.0));
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(path);
    painter->setPen(fg);
    painter->drawText(r, Qt::AlignCenter, text);
    return w;
}

} // namespace

// ============================================================================
// CalibreBookModel
// ============================================================================
CalibreBookModel::CalibreBookModel(QObject* parent) : QAbstractListModel(parent) {
    // Deliberately bounded: visible covers only, so a fast scroll cannot spawn
    // dozens of competing disk decoders.
    m_coverPool.setMaxThreadCount(2);
}

CalibreBookModel::~CalibreBookModel() {
    ++m_generation;
    m_coverPool.clear();
    m_coverPool.waitForDone();
}

int CalibreBookModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : m_books.size();
}

QVariant CalibreBookModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_books.size()) return {};
    const BookRecord& b = m_books.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case Qt::ToolTipRole:
        return b.title;
    case Qt::DecorationRole:
        // Covers are painted by the delegate; the decoration role stays empty
        // so QListView never performs its own synchronous icon lookup.
        return {};
    default:
        return {};
    }
}

const BookRecord& CalibreBookModel::bookAt(int row) const {
    static const BookRecord empty;
    if (row < 0 || row >= m_books.size()) return empty;
    return m_books.at(row);
}

void CalibreBookModel::setBooks(const QVector<BookRecord>& books, bool clearCoverCache) {
    beginResetModel();
    // Invalidate every callback that may already be running. A late result can
    // never be applied to the new list.
    ++m_generation;
    m_inFlight.clear();
    if (clearCoverCache) {
        m_covers.clear();
        m_coverOrder.clear();
        m_coverBytes = 0;
        m_failed.clear();
    }
    m_books = books;
    endResetModel();
}

void CalibreBookModel::setCoverCacheLimits(int maxItems, qint64 maxBytes) {
    m_coverMaxItems = std::max(1, maxItems);
    m_coverMaxBytes = std::max<qint64>(1, maxBytes);
    // Re-tighten against the new limits immediately.
    while ((m_covers.size() > m_coverMaxItems) ||
           (m_coverBytes > m_coverMaxBytes && !m_covers.isEmpty())) {
        evictCoverLRU();
    }
}

void CalibreBookModel::evictCoverLRU() {
    if (m_coverOrder.empty()) return;
    const QString key = m_coverOrder.front();
    const auto it = m_covers.find(key);
    if (it != m_covers.end()) {
        m_coverBytes -= it->bytes;
        m_covers.erase(it);
    }
    m_coverOrder.pop_front();
}

void CalibreBookModel::insertCover(const QString& key, const QPixmap& pixmap) {
    qint64 bytes = 0;
    if (!pixmap.isNull()) {
        bytes = static_cast<qint64>(pixmap.width()) * pixmap.height() *
                pixmap.depth() / 8;
    }
    // Replace-in-place keeps a single order entry per key.
    const auto existing = m_covers.find(key);
    if (existing != m_covers.end()) {
        m_coverBytes -= existing->bytes;
        existing->pixmap = pixmap;
        existing->bytes = bytes;
        m_coverOrder.erase(existing->orderIt);
        existing->orderIt = m_coverOrder.insert(m_coverOrder.end(), key);
    } else {
        CoverEntry entry;
        entry.pixmap = pixmap;
        entry.bytes = bytes;
        entry.orderIt = m_coverOrder.insert(m_coverOrder.end(), key);
        m_covers.insert(key, entry);
    }
    m_coverBytes += bytes;

    while ((m_covers.size() > m_coverMaxItems) ||
           (m_coverBytes > m_coverMaxBytes && m_covers.size() > 1)) {
        evictCoverLRU();
    }
}

QString CalibreBookModel::coverKey(const QString& path, const QSize& targetPx, qreal dpr) const {
    // The file mtime is part of the key, so an unchanged cover survives any
    // model reset with a 0-I/O hit, while a rewritten file decodes fresh.
    const qint64 mtimeMs = QFileInfo::exists(path)
                               ? QFileInfo(path).lastModified().toMSecsSinceEpoch()
                               : 0;
    return path + QLatin1Char('#') + QString::number(mtimeMs) + QLatin1Char('#') +
           QString::number(targetPx.width()) + QLatin1Char('x') +
           QString::number(targetPx.height()) + QLatin1Char('@') +
           QString::number(dpr, 'f', 2);
}

QPixmap CalibreBookModel::coverFor(int row, const QSize& targetPx, qreal dpr) {
    if (row < 0 || row >= m_books.size()) return {};
    const BookRecord& b = m_books.at(row);
    if (b.coverPath.isEmpty()) return {};

    const QSize px = targetPx.isEmpty() ? QSize(102, 136) : targetPx;
    const QString key = coverKey(b.coverPath, px, dpr);
    const auto cached = m_covers.find(key);
    if (cached != m_covers.end()) {
        // LRU hit: promote to the MRU end.
        m_coverOrder.erase(cached->orderIt);
        cached->orderIt = m_coverOrder.insert(m_coverOrder.end(), key);
        return cached->pixmap;
    }

    // A failed decode is remembered so paint() never hammers a missing or
    // corrupt cover on every frame.
    if (m_failed.contains(key) || m_inFlight.contains(key)) return {};

    m_inFlight.insert(key);
    const QString path = b.coverPath;
    const quint64 gen = m_generation;
    QPointer<CalibreBookModel> self(this);

    (void)QtConcurrent::run(&m_coverPool, [self, path, px, dpr, gen, key]() {
        // Worker thread: QImageReader / QImage only. QPixmap is NEVER touched
        // outside the GUI thread.
        QImage img;
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const QSize original = reader.size();
        if (original.isValid() && !original.isEmpty()) {
            const QSize scaled = original.scaled(px, Qt::KeepAspectRatio);
            if (scaled.isValid() && !scaled.isEmpty()) reader.setScaledSize(scaled);
        }
        img = reader.read();
        if (!img.isNull() &&
            (img.width() > px.width() || img.height() > px.height())) {
            img = img.scaled(px, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        if (!self) return;

        QMetaObject::invokeMethod(
            self.data(),
            [self, path, key, img, dpr, gen]() {
                if (!self || gen != self->m_generation) return;
                self->m_inFlight.remove(key);
                if (img.isNull()) {
                    self->m_failed.insert(key);
                    return;
                }
                QPixmap pm = QPixmap::fromImage(img);
                if (pm.isNull()) {
                    self->m_failed.insert(key);
                    return;
                }
                pm.setDevicePixelRatio(dpr);
                self->insertCover(key, pm);

                // Repaint only the rows that actually own this cover.
                for (int r = 0; r < self->m_books.size(); ++r) {
                    if (self->m_books.at(r).coverPath == path) {
                        const QModelIndex idx = self->index(r, 0);
                        emit self->dataChanged(idx, idx, {Qt::DecorationRole});
                    }
                }
            },
            Qt::QueuedConnection);
    });

    return {};
}

// ============================================================================
// CalibreGalleryView
// ============================================================================
CalibreGalleryView::CalibreGalleryView(QWidget* parent) : QListView(parent) {
    setViewMode(QListView::IconMode);
    setFlow(QListView::LeftToRight);
    setWrapping(true);
    setResizeMode(QListView::Adjust);
    setMovement(QListView::Static);
    setUniformItemSizes(true);
    setGridSize(QSize(kMinCellWidth, kCardHeight + kCellGap));
    setSpacing(0);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setSelectionBehavior(QAbstractItemView::SelectItems);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    // Keep the usable width stable when filtering across a scrollbar threshold.
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFrameShape(QFrame::NoFrame);
    setMouseTracking(true);
    setAttribute(Qt::WA_Hover, true);
    setStyleSheet(QStringLiteral(
        "QListView { background: transparent; border: none; }"
        "QListView::item { background: transparent; }"
        "QScrollBar::handle:vertical:disabled { background: transparent; }"));

    connect(&ThemeManager::instance(), &ThemeManager::paletteUpdated, this,
            [this]() { if (isVisible()) viewport()->update(); });
    connect(this, &QListView::entered, this, [this](const QModelIndex& index) {
        if (index.row() == m_hoveredRow) return;
        const QModelIndex old = m_hoveredRow >= 0 && model()
                                    ? model()->index(m_hoveredRow, 0)
                                    : QModelIndex();
        m_hoveredRow = index.row();
        if (old.isValid()) viewport()->update(visualRect(old));
        if (index.isValid()) viewport()->update(visualRect(index));
    });
}

void CalibreGalleryView::resizeEvent(QResizeEvent* event) {
    // Leave a pixel at the wrapping edge even for evenly divisible widths.
    const int available = viewport()->width() - 1;
    if (available > 0) {
        const int columns = std::max(1, available / kMinCellWidth);
        const int cellWidth = available / columns;
        if (gridSize().width() != cellWidth)
            setGridSize(QSize(cellWidth, kCardHeight + kCellGap));
    }
    QListView::resizeEvent(event);
}

void CalibreGalleryView::mouseMoveEvent(QMouseEvent* event) {
    m_hoverPos = event->position();
    const QModelIndex index = indexAt(event->position().toPoint());
    const int row = index.isValid() ? index.row() : -1;
    if (row != m_hoveredRow) {
        const QModelIndex old = m_hoveredRow >= 0 && model()
                                    ? model()->index(m_hoveredRow, 0)
                                    : QModelIndex();
        m_hoveredRow = row;
        if (old.isValid()) viewport()->update(visualRect(old));
    }
    if (index.isValid()) viewport()->update(visualRect(index));
    QListView::mouseMoveEvent(event);
}

void CalibreGalleryView::leaveEvent(QEvent* event) {
    if (m_hoveredRow >= 0 && model()) {
        viewport()->update(visualRect(model()->index(m_hoveredRow, 0)));
    }
    m_hoveredRow = -1;
    QListView::leaveEvent(event);
}

// ============================================================================
// CalibreBookDelegate
// ============================================================================
class CalibreBookDelegate : public QStyledItemDelegate {
public:
    explicit CalibreBookDelegate(CalibreGalleryView* view, QObject* parent = nullptr)
        : QStyledItemDelegate(parent), m_view(view) {}

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override {
        return {std::max(1, m_view->gridSize().width() - kCellGap), kCardHeight};
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        const auto* model = qobject_cast<const CalibreBookModel*>(index.model());
        if (!model || !index.isValid()) return;

        const BookRecord& b = model->bookAt(index.row());
        const ThemePalette& p = ThemeManager::instance().palette();
        const bool selected = option.state & QStyle::State_Selected;
        const bool hovered = m_view && m_view->hoveredRow() == index.row();

        const QRectF itemRect(option.rect);
        const QRectF card = itemRect.adjusted(3, 3, -3, -3);
        if (card.width() < 40 || card.height() < 40) return;

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        painter->setRenderHint(QPainter::SmoothPixmapTransform, true);

        QPainterPath cardPath;
        cardPath.addRoundedRect(card, 16, 16);

        const QColor fill = selected
                                ? ThemePalette::lerpColor(p.bgCard, p.accentSoft, 0.85)
                                : (hovered ? p.bgCardHover : p.bgCard);
        painter->fillPath(cardPath, fill);

        // Cursor-following micro-glow, clipped to the card exactly like
        // the original GlowCard.
        if (hovered && ThemeManager::instance().microGlowEnabled()) {
            painter->save();
            painter->setClipPath(cardPath);
            const double radius = std::max(150.0, std::min(card.width(), card.height()) * 0.62);
            QRadialGradient glow(m_view->hoverPos(), radius);
            QColor center = p.glowColor;
            center.setAlphaF(std::clamp(center.alphaF() * 0.42, 0.0, 1.0));
            QColor mid = center;
            mid.setAlpha(static_cast<int>(center.alpha() * 0.34));
            QColor edge = center;
            edge.setAlpha(0);
            glow.setColorAt(0.0, center);
            glow.setColorAt(0.5, mid);
            glow.setColorAt(1.0, edge);
            painter->fillRect(card, glow);
            painter->restore();
        }

        // Specular paper-edge catch-light.
        {
            painter->save();
            painter->setClipPath(cardPath);
            const int alpha = static_cast<int>((p.duskFactor > 0.5 ? 26 : 120) *
                                               (hovered ? 1.0 : 0.55));
            QLinearGradient sheen(0, card.top(), 0,
                                  card.top() + std::min<double>(28.0, card.height() * 0.45));
            sheen.setColorAt(0.0, QColor(255, 255, 255, alpha));
            sheen.setColorAt(1.0, QColor(255, 255, 255, 0));
            painter->fillRect(card, sheen);
            painter->restore();
        }

        QPen borderPen(p.hairline, 1.0);
        if (selected) {
            borderPen = QPen(p.accentPrimary, 1.5);
        } else if (hovered) {
            borderPen = QPen(ThemePalette::lerpColor(p.hairlineStrong, p.accentPrimary, 0.55), 1.2);
        }
        painter->setPen(borderPen);
        painter->setBrush(Qt::NoBrush);
        painter->drawPath(cardPath);

        const QRectF cover(card.left() + kCardPadding, card.top() + kCardPadding,
                           card.width() - kCardPadding * 2, kCoverHeight);
        QPainterPath coverPath;
        coverPath.addRoundedRect(cover, 10, 10);
        painter->fillPath(coverPath, p.bgInput);

        const qreal dpr = std::max(1.0, painter->device() ? painter->device()->devicePixelRatioF() : 1.0);
        // One decode size per display scale, even while the drawer animates.
        const QSize targetPx(qRound(2 * kCoverHeight * dpr), qRound(kCoverHeight * dpr));
        const QPixmap coverPixmap =
            const_cast<CalibreBookModel*>(model)->coverFor(index.row(), targetPx, dpr);
        if (!coverPixmap.isNull()) {
            painter->save();
            painter->setClipPath(coverPath);
            const qreal pixDpr = std::max(1.0, coverPixmap.devicePixelRatio());
            const QSizeF logical(coverPixmap.width() / pixDpr, coverPixmap.height() / pixDpr);
            QSizeF fitted = logical.scaled(cover.size(), Qt::KeepAspectRatio);
            if (fitted.width() <= 0 || fitted.height() <= 0) {
                fitted = QSizeF(cover.width(), cover.height());
            }
            const QRectF target(cover.center().x() - fitted.width() / 2.0,
                                cover.center().y() - fitted.height() / 2.0,
                                fitted.width(), fitted.height());
            painter->drawPixmap(target, coverPixmap, QRectF(coverPixmap.rect()));
            painter->restore();
        } else {
            QString placeholder = b.primaryFormat();
            if (placeholder.isEmpty()) placeholder = QStringLiteral("BOOK");
            painter->setPen(p.inkMuted);
            painter->setFont(ThemeManager::monoFont(14, QFont::DemiBold));
            painter->drawText(cover, Qt::AlignCenter, placeholder);
        }

        const QFont titleFont = ThemeManager::uiFont(12, QFont::DemiBold);
        const QFont subFont = ThemeManager::uiFont(11);
        const QFontMetrics titleFm(titleFont);
        const QFontMetrics subFm(subFont);

        const QRectF titleRect(cover.left(), cover.bottom() + 8, cover.width(),
                               titleFm.height() * 2.0);
        painter->setFont(titleFont);
        painter->setPen(p.textPrimary);
        const QStringList titleLines =
            wrapTwoLines(b.title, titleFm, static_cast<int>(titleRect.width()));
        for (int i = 0; i < titleLines.size() && i < 2; ++i) {
            const QRectF lineRect(titleRect.left(), titleRect.top() + i * titleFm.height(),
                                  titleRect.width(), titleFm.height());
            painter->drawText(lineRect, Qt::AlignLeft | Qt::AlignVCenter, titleLines.at(i));
        }

        const QString authorText =
            b.authors.isEmpty() ? QStringLiteral("未知作者") : b.authors;
        const QRectF authorRect(cover.left(), titleRect.bottom() + 1, cover.width(),
                                subFm.height());
        painter->setFont(subFont);
        painter->setPen(p.inkSecondary);
        painter->drawText(authorRect, Qt::AlignLeft | Qt::AlignVCenter,
                          subFm.elidedText(authorText, Qt::ElideRight,
                                           static_cast<int>(authorRect.width())));

        const QFont badgeFont = ThemeManager::uiFont(10, QFont::Medium);
        const qreal badgeY = card.bottom() - kCardPadding - 20;
        const QColor neutralBg = p.bgInput;
        const QColor neutralFg = p.textSecondary;
        const QColor neutralEdge = p.hairline;
        int x = static_cast<int>(cover.left());
        const int fmtW = drawBadge(painter, x, badgeY, b.primaryFormat(), neutralBg,
                                   neutralFg, neutralEdge, badgeFont);
        x += fmtW + 6;

        const QString category = b.primaryCategoryTag();
        if (!category.isEmpty()) {
            QColor bg = p.accentSoft, fg = p.accentPrimary;
            if (category == QStringLiteral("輕小說")) { bg = p.roseSoft; fg = p.rose; }
            if (category == QStringLiteral("漫畫")) { bg = p.irisSoft; fg = p.iris; }
            if (category == QStringLiteral("學習資料")) { bg = p.accentSageSoft; fg = p.accentSage; }
            QColor edge = fg;
            edge.setAlpha(70);
            // Clip the badge row to the cover width so over-wide category
            // tags can never bleed past the rounded card edge.
            painter->save();
            painter->setClipRect(QRectF(cover.left(), badgeY - 2.0, cover.width(), 24.0));
            const int catW = drawBadge(painter, x, badgeY, category, bg, fg, edge, badgeFont);
            painter->restore();
            if (x + catW > card.right() - kCardPadding) {
                // The format badge already consumed the row; never overdraw the
                // rounded card edge.
            }
        }

        painter->restore();
    }

private:
    CalibreGalleryView* m_view = nullptr;
};

// ============================================================================
// CalibreLibraryView
// ============================================================================
CalibreLibraryView::CalibreLibraryView(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 24);
    root->setSpacing(16);

    // Header row
    auto* hdr = new QHBoxLayout();
    auto* title = new QLabel(QStringLiteral("Calibre 主库"), this);
    m_libraryTitle = title;
    title->setFont(ThemeManager::displayFont(24, QFont::DemiBold));
    m_countLabel = new QLabel(QStringLiteral("0 本"), this);
    m_countLabel->setFont(ThemeManager::monoFont(12));

    auto* auditBtn = new GlowButton(QStringLiteral("书库体检"), GlowButton::Variant::Subtle, this);
    auditBtn->setIconId(icons::IconId::Audit);
    auto* addBtn = new GlowButton(QStringLiteral("导入新书"), GlowButton::Variant::Subtle, this);
    addBtn->setIconId(icons::IconId::Plus);
    m_sendSelBtn = new GlowButton(QStringLiteral("发送选中至 KPW6"), GlowButton::Variant::Primary, this);
    m_sendSelBtn->setIconId(icons::IconId::Send);
    auto* refreshBtn = new GlowButton(QStringLiteral("刷新"), GlowButton::Variant::Ghost, this);
    refreshBtn->setIconId(icons::IconId::Refresh);
    m_auditBtn = auditBtn;
    m_addBtn = addBtn;
    m_refreshBtn = refreshBtn;

    hdr->addWidget(title);
    hdr->addSpacing(10);
    hdr->addWidget(m_countLabel);
    hdr->addStretch();
    hdr->addWidget(auditBtn);
    hdr->addWidget(addBtn);
    hdr->addWidget(m_sendSelBtn);
    hdr->addWidget(refreshBtn);
    root->addLayout(hdr);

    // Filter bar
    auto* bar = new QGridLayout();
    m_filterBar = bar;
    bar->setSpacing(6);
    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(QStringLiteral("搜索书名、作者或系列..."));
    m_searchEdit->setMinimumWidth(130);
    bar->addWidget(m_searchEdit, 0, 0);
    bar->setColumnStretch(0, 1);
    m_categoryBox = new QWidget(this);
    auto* categories = new QHBoxLayout(m_categoryBox);
    categories->setContentsMargins(0, 0, 0, 0);
    categories->setSpacing(6);
    bar->addWidget(m_categoryBox, 0, 1);

    const QStringList cats = {QStringLiteral("全部"), QStringLiteral("文字書"),
                              QStringLiteral("輕小說"), QStringLiteral("漫畫"), QStringLiteral("學習資料")};
    for (const QString& cat : cats) {
        auto* b = new GlowButton(cat, GlowButton::Variant::Subtle, this);
        b->setCheckable(true);
        b->setFixedHeight(32);
        b->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        b->setChecked(cat == m_activeCategory);
        connect(b, &QAbstractButton::clicked, this, [this, cat]() {
            m_activeCategory = cat;
            for (auto* btn : m_catButtons) btn->setChecked(btn->text() == cat);
            applyFilter();
        });
        m_catButtons.append(b);
        categories->addWidget(b);
    }

    m_galleryModeBtn = new GlowButton(QStringLiteral("画廊"), GlowButton::Variant::Ghost, this);
    m_tableModeBtn = new GlowButton(QStringLiteral("表格"), GlowButton::Variant::Ghost, this);
    m_galleryModeBtn->setIconId(icons::IconId::Grid);
    m_tableModeBtn->setIconId(icons::IconId::List);
    m_galleryModeBtn->setCheckable(true);
    m_tableModeBtn->setCheckable(true);
    m_galleryModeBtn->setChecked(true);
    m_galleryModeBtn->setFixedSize(72, 32);
    m_tableModeBtn->setFixedSize(72, 32);
    bar->addWidget(m_galleryModeBtn, 0, 2);
    bar->addWidget(m_tableModeBtn, 0, 3);
    root->addLayout(bar);

    // View stack: 0=Gallery, 1=Table
    m_viewStack = new QStackedWidget(this);

    m_gallery = new CalibreGalleryView(this);
    m_galleryModel = new CalibreBookModel(m_gallery);
    m_galleryDelegate = new CalibreBookDelegate(m_gallery, m_gallery);
    m_gallery->setModel(m_galleryModel);
    m_gallery->setItemDelegate(m_galleryDelegate);

    m_table = new QTableWidget(0, 6, this);
    m_table->setHorizontalHeaderLabels({QStringLiteral("书名"), QStringLiteral("作者"),
                                        QStringLiteral("系列"), QStringLiteral("分类"),
                                        QStringLiteral("格式"), QStringLiteral("大小")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);

    m_viewStack->addWidget(m_gallery);
    m_viewStack->addWidget(m_table);
    root->addWidget(m_viewStack, 1);

    // Debounced search: rapid keystrokes coalesce into exactly one filter
    // rebuild once typing settles (130ms, like DeviceToolboxView).
    m_searchDebounce.setSingleShot(true);
    m_searchDebounce.setInterval(130);
    connect(&m_searchDebounce, &QTimer::timeout, this, [this]() { applyFilter(); });
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this]() {
        if (m_searchDebounce.interval() > 0) {
            m_searchDebounce.start();
        } else {
            applyFilter();
        }
    });
    connect(m_gallery, &QListView::clicked, this, &CalibreLibraryView::handleGalleryClicked);
    connect(m_galleryModeBtn, &QAbstractButton::clicked, this, [this]() {
        m_galleryModeBtn->setChecked(true);
        m_tableModeBtn->setChecked(false);
        m_viewStack->setCurrentIndex(0);
        ensureRendered();
        updateSendButton();
    });
    connect(m_tableModeBtn, &QAbstractButton::clicked, this, [this]() {
        m_tableModeBtn->setChecked(true);
        m_galleryModeBtn->setChecked(false);
        m_viewStack->setCurrentIndex(1);
        ensureRendered();
        updateSendButton();
    });
    connect(m_table, &QTableWidget::cellClicked, this, [this](int row, int) {
        if (row >= 0 && row < m_filtered.size()) emit bookSelected(m_filtered[row]);
    });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this]() { updateSendButton(); });
    connect(refreshBtn, &QAbstractButton::clicked, this, &CalibreLibraryView::refreshRequested);
    connect(addBtn, &QAbstractButton::clicked, this, [this]() {
        const QStringList files = QFileDialog::getOpenFileNames(
            this, QStringLiteral("选择新书入库 Calibre"), {},
            QStringLiteral("电子书 (*.epub *.pdf *.mobi *.azw3);;所有文件 (*.*)"));
        if (!files.isEmpty()) emit addBooksRequested(files);
    });
    connect(m_sendSelBtn, &QAbstractButton::clicked, this, [this]() {
        QVector<BookRecord> sel;
        if (m_viewStack->currentIndex() == 1) {
            const auto rows = m_table->selectionModel()->selectedRows();
            for (const auto& idx : rows) {
                if (idx.row() >= 0 && idx.row() < m_filtered.size()) sel.append(m_filtered[idx.row()]);
            }
        } else if (m_selectedId >= 0) {
            for (const auto& b : m_filtered) {
                if (b.calibreId == m_selectedId) {
                    sel.append(b);
                    break;
                }
            }
        }
        if (sel.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("提示"),
                                     QStringLiteral("请在画廊单击书目在右侧抽屉发送，或切换至「表格」模式多选后批量发送。"));
            return;
        }
        emit sendBooksRequested(sel);
    });
    connect(auditBtn, &QAbstractButton::clicked, this, &CalibreLibraryView::openAuditDialog);

    updateHeaderCompact();
    updateSendButton();
}

void CalibreLibraryView::setBooks(const QVector<BookRecord>& books) {
    m_allBooks = books;

    bool stillPresent = false;
    for (const auto& b : m_allBooks) {
        if (b.calibreId == m_selectedId) {
            stillPresent = true;
            break;
        }
    }
    if (!stillPresent) m_selectedId = -1;

    // The cheap path: update filter state and header text, but never build a
    // card, table row or cover until this page is actually shown. The cover
    // cache survives a reset: keys embed the file mtime, so unchanged covers
    // hit with zero I/O and rewritten files decode fresh.
    recomputeFiltered();
    updateCountLabel();
    m_dirty = true;
    m_galleryDirty = true;
    m_tableDirty = true;

    if (isVisible()) ensureRendered();
}

void CalibreLibraryView::setSearchDebounceMs(int ms) {
    m_searchDebounce.setInterval(std::max(0, ms));
    if (ms <= 0) m_searchDebounce.stop();
}

void CalibreLibraryView::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    ensureRendered();
}

void CalibreLibraryView::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    updateHeaderCompact();
    // QListView::Adjust reflows its icon grid on resize; no cover re-decode and
    // no widget churn.
}

void CalibreLibraryView::recomputeFiltered() {
    const QString kw = m_searchEdit ? m_searchEdit->text().trimmed() : QString();
    m_filtered.clear();
    m_filtered.reserve(m_allBooks.size());

    for (const auto& b : m_allBooks) {
        if (m_activeCategory != QStringLiteral("全部") && b.primaryCategoryTag() != m_activeCategory) {
            continue;
        }
        if (!kw.isEmpty()) {
            const bool hit = b.title.contains(kw, Qt::CaseInsensitive) ||
                             b.authors.contains(kw, Qt::CaseInsensitive) ||
                             b.series.contains(kw, Qt::CaseInsensitive);
            if (!hit) continue;
        }
        m_filtered.append(b);
    }
}

void CalibreLibraryView::updateCountLabel() {
    if (!m_countLabel) return;
    m_countLabel->setText(QStringLiteral("%1 / %2 本").arg(m_filtered.size()).arg(m_allBooks.size()));
}

void CalibreLibraryView::applyFilter() {
    recomputeFiltered();
    updateCountLabel();
    m_dirty = true;
    m_galleryDirty = true;
    m_tableDirty = true;
    if (isVisible()) ensureRendered();
}

void CalibreLibraryView::ensureRendered() {
    if (!m_viewStack) return;

    if (m_viewStack->currentIndex() == 0) {
        if (!m_galleryDirty) {
            m_dirty = m_tableDirty;
            return;
        }
        m_galleryDirty = false;
        renderGallery();
    } else {
        if (!m_tableDirty) {
            m_dirty = m_galleryDirty;
            return;
        }
        m_tableDirty = false;
        rebuildTable(m_filtered);
    }
    m_dirty = m_galleryDirty || m_tableDirty;
}

void CalibreLibraryView::renderGallery() {
    if (!m_galleryModel) return;

    m_galleryModel->setBooks(m_filtered, m_clearCoverCache);
    m_clearCoverCache = false;

    if (m_selectedId >= 0) {
        setSelectedCard(m_selectedId);
    } else if (m_gallery && m_gallery->selectionModel()) {
        QSignalBlocker blocker(m_gallery->selectionModel());
        m_gallery->selectionModel()->clearSelection();
    }
    updateSendButton();
}

void CalibreLibraryView::handleGalleryClicked(const QModelIndex& index) {
    if (!m_galleryModel || !index.isValid()) return;
    const BookRecord captured = m_galleryModel->bookAt(index.row());
    m_selectedId = captured.calibreId;
    updateSendButton();
    emit bookSelected(captured);
}

void CalibreLibraryView::setSelectedCard(qint64 calibreId) {
    m_selectedId = calibreId;
    if (!m_gallery || !m_galleryModel || !m_gallery->selectionModel()) return;

    int row = -1;
    for (int i = 0; i < m_filtered.size(); ++i) {
        if (m_filtered.at(i).calibreId == calibreId) {
            row = i;
            break;
        }
    }

    QSignalBlocker blocker(m_gallery->selectionModel());
    if (row >= 0) {
        const QModelIndex idx = m_galleryModel->index(row, 0);
        m_gallery->selectionModel()->setCurrentIndex(
            idx, QItemSelectionModel::ClearAndSelect);
        m_gallery->scrollTo(idx);
    } else {
        m_gallery->selectionModel()->clearSelection();
    }
}

void CalibreLibraryView::updateSendButton() {
    int count = 0;
    if (m_viewStack->currentIndex() == 1) {
        count = m_table->selectionModel() ? m_table->selectionModel()->selectedRows().size() : 0;
    } else if (m_selectedId >= 0) {
        const bool present = std::any_of(m_filtered.cbegin(), m_filtered.cend(),
                                         [this](const BookRecord& b) {
                                             return b.calibreId == m_selectedId;
                                         });
        count = present ? 1 : 0;
    }
    const QString full = count > 0 ? QStringLiteral("发送选中至 KPW6 (%1)").arg(count)
                                   : QStringLiteral("发送选中至 KPW6");
    const QString compact = count > 0 ? QStringLiteral("发送 (%1)").arg(count) : QStringLiteral("发送");
    m_sendSelBtn->setText(m_compactHeader ? compact : full);
    m_sendSelBtn->setToolTip(full);

    const QFontMetrics fm(m_sendSelBtn->font());
    m_sendSelBtn->setMinimumWidth(fm.horizontalAdvance(m_sendSelBtn->text()) + 58);
    m_sendSelBtn->updateGeometry();
}

void CalibreLibraryView::updateHeaderCompact() {
    const bool narrow = width() < 650;
    m_libraryTitle->setText(narrow ? QStringLiteral("主库") : QStringLiteral("Calibre 主库"));
    m_countLabel->setVisible(!narrow);
    const bool wrap = width() < 790;
    if (wrap != m_wrappedFilters) {
        m_wrappedFilters = wrap;
        m_filterBar->removeWidget(m_searchEdit);
        m_filterBar->removeWidget(m_categoryBox);
        m_filterBar->addWidget(m_searchEdit, 0, 0, 1, wrap ? 2 : 1);
        if (wrap) m_filterBar->addWidget(m_categoryBox, 1, 0, 1, 4, Qt::AlignLeft);
        else m_filterBar->addWidget(m_categoryBox, 0, 1);
    }
    // Short labels keep the action row visible next to the detail drawer.
    const bool compact = width() < 1000;
    if (compact == m_compactHeader && m_headerApplied) return;
    m_compactHeader = compact;
    m_headerApplied = true;

    m_auditBtn->setText(compact ? QStringLiteral("体检") : QStringLiteral("书库体检"));
    m_addBtn->setText(compact ? QStringLiteral("导入") : QStringLiteral("导入新书"));
    if (compact) {
        m_refreshBtn->setText({});
        m_refreshBtn->setMinimumWidth(38);
        m_refreshBtn->setMaximumWidth(38);
    } else {
        m_refreshBtn->setText(QStringLiteral("刷新"));
        m_refreshBtn->setMinimumWidth(0);
        m_refreshBtn->setMaximumWidth(QWIDGETSIZE_MAX);
    }
    m_refreshBtn->updateGeometry();
    updateSendButton();
}

void CalibreLibraryView::rebuildTable(const QVector<BookRecord>& filtered) {
    if (!m_table) return;

    m_table->setUpdatesEnabled(false);
    m_table->setSortingEnabled(false);
    m_table->setRowCount(filtered.size());
    for (int i = 0; i < filtered.size(); ++i) {
        const auto& b = filtered[i];
        m_table->setItem(i, 0, new QTableWidgetItem(b.title));
        m_table->setItem(i, 1, new QTableWidgetItem(b.authors));
        m_table->setItem(i, 2, new QTableWidgetItem(b.series));
        m_table->setItem(i, 3, new QTableWidgetItem(b.primaryCategoryTag()));
        m_table->setItem(i, 4, new QTableWidgetItem(b.primaryFormat()));
        m_table->setItem(i, 5, new QTableWidgetItem(QStringLiteral("%1 MB").arg(b.totalSizeBytes() / 1048576.0, 0, 'f', 2)));
    }
    m_table->setUpdatesEnabled(true);
}

void CalibreLibraryView::openAuditDialog() {
    // The audit itself (regex sweep over the whole library) is CPU-heavy, so it
    // runs on a worker thread; the dialog only materialises the finished report.
    const QVector<BookRecord> books = m_allBooks;
    auto* watcher = new QFutureWatcher<AuditReport>(this);
    connect(watcher, &QFutureWatcher<AuditReport>::finished, this, [this, watcher, books]() {
        const AuditReport rep = watcher->result();
        watcher->deleteLater();

        QPointer<CalibreLibraryView> self(this);
        QDialog dlg(this);
        dlg.setWindowTitle(QStringLiteral("Calibre 书库健康体检"));
        dlg.resize(840, 540);

        auto* ly = new QVBoxLayout(&dlg);
        ly->setContentsMargins(20, 20, 20, 20);
        ly->setSpacing(12);

        auto* summary = new QLabel(
            QStringLiteral("共扫描 %1 本：轻小说错标 %2 | 脏书名 %3 | 乱码系列 %4 | 零散 DOCX %5 | 疑似重复 %6")
                .arg(rep.totalBooks)
                .arg(rep.misTaggedLightNovels)
                .arg(rep.dirtyTitles)
                .arg(rep.brokenSeries)
                .arg(rep.looseDocx)
                .arg(rep.possibleDuplicates),
            &dlg);
        summary->setFont(ThemeManager::uiFont(13, QFont::DemiBold));
        summary->setWordWrap(true);
        ly->addWidget(summary);

        // Kinds that batchCleanRequested can auto-fix, vs. manual-only notes.
        const auto isFixable = [](const QString& kind) {
            return kind == QStringLiteral("mis_tagged_ln") || kind == QStringLiteral("dirty_title");
        };

        // Lookup by calibreId so previews are computed from the live records.
        QHash<qint64, BookRecord> byId;
        for (const BookRecord& b : books) byId.insert(b.calibreId, b);

        auto* tbl = new QTableWidget(rep.issues.size(), 5, &dlg);
        tbl->setHorizontalHeaderLabels({QStringLiteral("选"),
                                        QStringLiteral("ID"),
                                        QStringLiteral("修改前（书名 / 标签）"),
                                        QStringLiteral("修改后预览"),
                                        QStringLiteral("问题说明")});
        tbl->verticalHeader()->setVisible(false);
        tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        tbl->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        tbl->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        tbl->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
        tbl->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);

        // Slot i mirrors issues.at(i); nullptr marks a manual-only row.
        QVector<QCheckBox*> fixBoxes(rep.issues.size(), nullptr);
        for (int i = 0; i < rep.issues.size(); ++i) {
            const AuditIssue& issue = rep.issues[i];
            const BookRecord rec = byId.value(issue.calibreId);

            if (isFixable(issue.kind)) {
                auto* box = new QCheckBox(&dlg);
                box->setChecked(true);
                tbl->setCellWidget(i, 0, box);
                fixBoxes[i] = box;
            } else {
                // Manual-only rows render an inert dash so they cannot be
                // batch-submitted by accident.
                auto* dash = new QLabel(QStringLiteral("—"), &dlg);
                dash->setAlignment(Qt::AlignCenter);
                tbl->setCellWidget(i, 0, dash);
            }

            tbl->setItem(i, 1, new QTableWidgetItem(QString::number(issue.calibreId)));
            tbl->setItem(i, 2, new QTableWidgetItem(QStringLiteral("%1 / %2").arg(issue.title, rec.primaryCategoryTag())));

            QString preview = QStringLiteral("需人工处理");
            if (issue.kind == QStringLiteral("mis_tagged_ln")) {
                preview = QStringLiteral("主标签：%1 → %2").arg(rec.primaryCategoryTag(), MetadataCleaner::normalizeMainTag(rec));
            } else if (issue.kind == QStringLiteral("dirty_title")) {
                QString extractedAuthor;
                const QString cleaned = MetadataCleaner::cleanBookTitle(rec.title, &extractedAuthor);
                preview = QStringLiteral("书名：%1 → %2").arg(rec.title, cleaned);
                if (!extractedAuthor.isEmpty() && extractedAuthor != rec.authors) {
                    preview += QStringLiteral(" | 作者：%1 → %2").arg(rec.authors, extractedAuthor);
                }
            }
            auto* previewItem = new QTableWidgetItem(preview);
            if (!isFixable(issue.kind)) previewItem->setForeground(palette().brush(QPalette::Disabled, QPalette::Text));
            tbl->setItem(i, 3, previewItem);
            tbl->setItem(i, 4, new QTableWidgetItem(issue.suggestion));
        }
        ly->addWidget(tbl, 1);

        auto* btns = new QHBoxLayout();
        auto* selectAllBtn = new GlowButton(QStringLiteral("全选可修"), GlowButton::Variant::Ghost, &dlg);
        selectAllBtn->setIconId(icons::IconId::Audit);
        auto* clearAllBtn = new GlowButton(QStringLiteral("取消全选"), GlowButton::Variant::Ghost, &dlg);
        clearAllBtn->setIconId(icons::IconId::Close);
        auto* fixBtn = new GlowButton(QStringLiteral("执行已勾选修正 (0)"), GlowButton::Variant::Primary, &dlg);
        fixBtn->setIconId(icons::IconId::Audit);
        fixBtn->setEnabled(false);

        const auto refreshCount = [fixBtn, &fixBoxes]() {
            int n = 0;
            for (const QCheckBox* b : fixBoxes) {
                if (b && b->isChecked()) ++n;
            }
            fixBtn->setText(QStringLiteral("执行已勾选修正 (%1)").arg(n));
            fixBtn->setEnabled(n > 0);
            return n;
        };
        for (QCheckBox* b : fixBoxes) {
            if (b) connect(b, &QCheckBox::toggled, &dlg, [refreshCount](bool) { refreshCount(); });
        }
        const bool anyFixable = std::any_of(fixBoxes.cbegin(), fixBoxes.cend(), [](QCheckBox* b) { return b != nullptr; });
        if (anyFixable) {
            connect(selectAllBtn, &QAbstractButton::clicked, &dlg, [&fixBoxes, refreshCount]() {
                for (QCheckBox* b : fixBoxes) {
                    if (b) b->setChecked(true);
                }
                refreshCount();
            });
            connect(clearAllBtn, &QAbstractButton::clicked, &dlg, [&fixBoxes, refreshCount]() {
                for (QCheckBox* b : fixBoxes) {
                    if (b) b->setChecked(false);
                }
                refreshCount();
            });
        }
        refreshCount();

        btns->addWidget(selectAllBtn);
        btns->addWidget(clearAllBtn);
        btns->addStretch();
        auto* closeBtn = new GlowButton(QStringLiteral("关闭"), GlowButton::Variant::Subtle, &dlg);
        closeBtn->setIconId(icons::IconId::Close);
        connect(closeBtn, &QAbstractButton::clicked, &dlg, &QDialog::reject);
        btns->addWidget(closeBtn);
        btns->addWidget(fixBtn);
        ly->addLayout(btns);

        if (!rep.issues.isEmpty()) {
            const QVector<AuditIssue> issues = rep.issues;
            connect(fixBtn, &QAbstractButton::clicked, &dlg, [self, issues, &fixBoxes, refreshCount, &dlg]() {
                // Only the checked subset reaches the heavy Calibre CLI handler;
                // non-fixable reminders are never silently auto-applied.
                const int n = refreshCount();
                if (n == 0) return;
                QVector<AuditIssue> selected;
                for (int i = 0; i < issues.size(); ++i) {
                    const QCheckBox* box = fixBoxes.at(i);
                    if (box && box->isChecked()) selected.append(issues.at(i));
                }
                if (selected.isEmpty()) return;
                dlg.accept();
                if (self) emit self->batchCleanRequested(selected);
            });
        }
        dlg.exec();
    });
    watcher->setFuture(QtConcurrent::run([books]() { return MetadataCleaner::auditLibrary(books); }));
}

} // namespace inkdesk
