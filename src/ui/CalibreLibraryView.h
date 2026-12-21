#pragma once

#include "core/library/BookModels.h"
#include "theme/GlowWidgets.h"

#include <QAbstractListModel>
#include <QHash>
#include <QListView>
#include <QTimer>
#include <QPixmap>
#include <QPointF>
#include <QPointer>
#include <QSet>
#include <QSize>
#include <QStackedWidget>
#include <QTableWidget>
#include <QThreadPool>
#include <QVector>
#include <QWidget>
#include <list>

class QLineEdit;
class QGridLayout;
class QLabel;
class QShowEvent;

namespace inkdesk {

// ---------------------------------------------------------------------------
// CalibreBookModel
//
// Holds the filtered list only. Cover decoding happens on a small dedicated
// thread pool and returns QImage; the GUI thread alone creates QPixmaps and
// stores them in m_covers. m_generation invalidates every in-flight result
// whenever the model is reset (new library / filter / shutdown).
// ---------------------------------------------------------------------------
class CalibreBookModel : public QAbstractListModel {
    Q_OBJECT
public:
    explicit CalibreBookModel(QObject* parent = nullptr);
    ~CalibreBookModel() override;

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;

    const BookRecord& bookAt(int row) const;
    void setBooks(const QVector<BookRecord>& books, bool clearCoverCache);

    // Returns a cached cover, or schedules an async decode and returns a null
    // pixmap for now. Must be called on the GUI thread.
    QPixmap coverFor(int row, const QSize& targetPx, qreal dpr);

    // Bounded LRU cover cache introspection / tuning (unit tests).
    int coverCacheCount() const { return m_covers.size(); }
    qint64 coverCacheBytes() const { return m_coverBytes; }
    void setCoverCacheLimits(int maxItems, qint64 maxBytes);

private:
    struct CoverEntry {
        QPixmap pixmap;
        qint64 bytes = 0;
        std::list<QString>::iterator orderIt{};
    };

    QString coverKey(const QString& path, const QSize& targetPx, qreal dpr) const;
    void insertCover(const QString& key, const QPixmap& pixmap);
    void evictCoverLRU();

    QVector<BookRecord> m_books;
    QHash<QString, CoverEntry> m_covers;
    // MRU at back, LRU at front.
    std::list<QString> m_coverOrder;
    QSet<QString> m_inFlight;
    QSet<QString> m_failed;
    qint64 m_coverBytes = 0;
    int m_coverMaxItems = 300;
    qint64 m_coverMaxBytes = 20LL * 1024 * 1024;
    quint64 m_generation = 0;
    QThreadPool m_coverPool;
};

// ---------------------------------------------------------------------------
// CalibreGalleryView
//
// Virtualized icon grid. The viewport excludes the visible scrollbar.
// ---------------------------------------------------------------------------
class CalibreGalleryView : public QListView {
    Q_OBJECT
public:
    explicit CalibreGalleryView(QWidget* parent = nullptr);

    int hoveredRow() const { return m_hoveredRow; }
    QPointF hoverPos() const { return m_hoverPos; }

protected:
    void resizeEvent(QResizeEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    int m_hoveredRow = -1;
    QPointF m_hoverPos;
};

class CalibreBookDelegate;

class CalibreLibraryView : public QWidget {
    Q_OBJECT
public:
    explicit CalibreLibraryView(QWidget* parent = nullptr);

    // Cheap when hidden: stores the list and light header text only; no cards,
    // no table rows and no cover I/O are touched until showEvent().
    void setBooks(const QVector<BookRecord>& books);

    // Search debounce tuning (default 130ms). Must be called before the user
    // types to take effect on the running timer interval.
    void setSearchDebounceMs(int ms);

protected:
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

signals:
    void bookSelected(const BookRecord& book);
    void sendBooksRequested(const QVector<BookRecord>& books);
    void addBooksRequested(const QStringList& filePaths);
    void refreshRequested();
    // Emitted when a batch metadata cleanup should start; MainWindow runs the
    // heavy Calibre CLI work off the GUI thread and reports back via toast.
    void batchCleanRequested(const QVector<AuditIssue>& issues);

private:
    void applyFilter();
    void recomputeFiltered();
    void updateCountLabel();
    void ensureRendered();
    void renderGallery();
    void handleGalleryClicked(const QModelIndex& index);
    void rebuildTable(const QVector<BookRecord>& filtered);
    void openAuditDialog();
    void updateSendButton();
    void updateHeaderCompact();
    void setSelectedCard(qint64 calibreId);

    QVector<BookRecord> m_allBooks;
    QVector<BookRecord> m_filtered;
    QString m_activeCategory = QStringLiteral("全部");
    qint64 m_selectedId = -1;
    bool m_compactHeader = false;
    bool m_headerApplied = false;

    // Lazy-render state. Each view keeps its own dirty bit so switching to the
    // table never pays for the gallery model (and vice versa).
    bool m_dirty = true;
    bool m_galleryDirty = true;
    bool m_tableDirty = true;
    bool m_clearCoverCache = true;

    QLineEdit* m_searchEdit = nullptr;
    QGridLayout* m_filterBar = nullptr;
    QWidget* m_categoryBox = nullptr;
    bool m_wrappedFilters = false;
    QTimer m_searchDebounce;
    QLabel* m_countLabel = nullptr;
    QLabel* m_libraryTitle = nullptr;
    QVector<GlowButton*> m_catButtons;
    GlowButton* m_galleryModeBtn = nullptr;
    GlowButton* m_tableModeBtn = nullptr;
    GlowButton* m_sendSelBtn = nullptr;
    GlowButton* m_auditBtn = nullptr;
    GlowButton* m_addBtn = nullptr;
    GlowButton* m_refreshBtn = nullptr;

    QStackedWidget* m_viewStack = nullptr;
    CalibreGalleryView* m_gallery = nullptr;
    CalibreBookModel* m_galleryModel = nullptr;
    CalibreBookDelegate* m_galleryDelegate = nullptr;
    QTableWidget* m_table = nullptr;
};

} // namespace inkdesk
