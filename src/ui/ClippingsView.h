#pragma once

#include "core/library/KindleClippingsParser.h"
#include "theme/GlowWidgets.h"

#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QScrollArea>
#include <QSplitter>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

namespace inkdesk {

// Stage 2A — Kindle clippings review page.
//
// Reads "My Clippings.txt" either from a mounted KPW6 drive or via the WPD/MTP
// transport, groups entries by book, and offers live search plus Markdown
// export. All colours come from ThemeManager (cached global QSS / QPalette);
// the paletteUpdated handler never installs local stylesheets.
class ClippingsView : public QWidget {
    Q_OBJECT
public:
    explicit ClippingsView(QWidget* parent = nullptr);

    // Parse a local clippings file and load it (GUI thread, lightweight).
    bool loadFromFile(const QString& filePath, QString* errorOut = nullptr);

    // Replace the whole clipping set and rebuild both panes.
    void setClippings(const QVector<KindleClipping>& items);

    const QVector<KindleClipping>& clippings() const { return m_clippings; }

signals:
    void toastRequested(const QString& text, bool isError = false);

private:
    void buildUi();
    void applyFilter();
    void rebuildBookList();
    void showBook(int groupIndex);
    void updateStatsLabel();
    void readFromDeviceAsync();
    void exportMarkdownAsync(bool currentBookOnly);

    QLabel* m_statsLabel = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QListWidget* m_bookList = nullptr;
    QScrollArea* m_clippingsScroll = nullptr;
    QWidget* m_clippingsHost = nullptr;
    QVBoxLayout* m_clippingsLy = nullptr;
    QLabel* m_emptyHint = nullptr;

    // Single-shot 130ms debounce so the filter does not run per keystroke.
    QTimer m_searchDebounce;

    QVector<KindleClipping> m_clippings;
    QVector<ClippingsBookGroup> m_groups;
    QVector<ClippingsBookGroup> m_visibleGroups;
    QString m_searchText;
    int m_currentGroup = -1;
    bool m_deviceBusy = false;
};

} // namespace inkdesk
