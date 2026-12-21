#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

namespace inkdesk {

// One parsed clipping entry from Kindle "My Clippings.txt".
struct KindleClipping {
    QString bookTitle;
    QString author;
    QString locationLabel;
    QString addedAt;
    QString content;
    QString contentHash;
    bool isNote = false;

    bool isValid() const { return !bookTitle.trimmed().isEmpty() && !content.trimmed().isEmpty(); }
};

// All clippings belonging to one book.
struct ClippingsBookGroup {
    QString bookTitle;
    QString author;
    QVector<KindleClipping> items;
};

// Stateless parser / dedup / grouping / Markdown exporter for Kindle clippings.
class KindleClippingsParser {
public:
    // Parse raw "My Clippings.txt" text. Handles BOM / NUL / zero-width
    // characters, CRLF normalization, bookmarks & malformed fragments, and
    // always deduplicates by (bookTitle + contentHash) keeping first order.
    static QVector<KindleClipping> parseText(const QString& rawText);

    // Read a clippings file from disk and parse it. On failure returns an
    // empty vector and fills errorOut (when provided).
    static QVector<KindleClipping> parseFile(const QString& filePath, QString* errorOut = nullptr);

    // SHA-256 hex of content with folded whitespace.
    static QString contentHash(const QString& content);

    // In-place dedup by (bookTitle + contentHash), keeping first occurrences.
    static void deduplicate(QVector<KindleClipping>& items);

    // Group clippings by book title (order of first appearance).
    static QVector<ClippingsBookGroup> groupByBook(const QVector<KindleClipping>& items);

    // Render groups as tidy Markdown. When onlyBookTitle is non-empty only
    // that book is exported.
    static QString exportMarkdown(const QVector<ClippingsBookGroup>& groups,
                                  const QString& onlyBookTitle = {});

    // Scan all drives for <drive>/documents/My Clippings.txt.
    static QStringList findMountedClippingsFiles();
};

} // namespace inkdesk
