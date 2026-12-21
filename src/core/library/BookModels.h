#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>

namespace inkdesk {

enum class BookKind {
    Book,       // 文字书
    LightNovel, // 輕小說
    Manga,      // 漫畫
    StudyPdf    // 學習資料 / PDF
};

struct BookFormatFile {
    QString format;   // e.g. "EPUB", "PDF", "AZW3", "DOCX", "MOBI"
    QString filePath; // full path on disk
    qint64 sizeBytes = 0;
};

struct BookRecord {
    qint64 calibreId = -1;
    QString title;
    QString authors;
    QString series;
    double seriesIndex = 0.0;
    QStringList tags;
    QString relativeDir;
    QString coverPath;
    QVector<BookFormatFile> formats;
    QDateTime timestamp;
    bool verticalLayout = false;
    bool onDevice = false;

    QString primaryFormat() const {
        static const QStringList pref = {QStringLiteral("EPUB"), QStringLiteral("AZW3"),
                                         QStringLiteral("MOBI"), QStringLiteral("PDF"),
                                         QStringLiteral("DOCX")};
        for (const QString& p : pref) {
            for (const auto& f : formats) {
                if (f.format.compare(p, Qt::CaseInsensitive) == 0) return f.format;
            }
        }
        return formats.isEmpty() ? QString() : formats.first().format;
    }

    QString primaryFilePath() const {
        const QString pf = primaryFormat();
        for (const auto& f : formats) {
            if (f.format.compare(pf, Qt::CaseInsensitive) == 0) return f.filePath;
        }
        return formats.isEmpty() ? QString() : formats.first().filePath;
    }

    qint64 totalSizeBytes() const {
        qint64 s = 0;
        for (const auto& f : formats) s += f.sizeBytes;
        return s;
    }

    QString primaryCategoryTag() const {
        for (const QString& t : tags) {
            if (t == QStringLiteral("輕小說") || t == QStringLiteral("漫畫") ||
                t == QStringLiteral("學習資料") || t == QStringLiteral("文字書")) {
                return t;
            }
        }
        return QStringLiteral("文字書");
    }
};

struct AuditIssue {
    qint64 calibreId = -1;
    QString kind;       // "mis_tagged_ln" | "dirty_title" | "loose_docx" | "duplicate" | "broken_series"
    QString title;
    QString suggestion;
};

struct AuditReport {
    int totalBooks = 0;
    int misTaggedLightNovels = 0;
    int dirtyTitles = 0;
    int looseDocx = 0;
    int possibleDuplicates = 0;
    int brokenSeries = 0;
    QVector<AuditIssue> issues;

    int totalIssueCount() const { return issues.size(); }
};

struct MangaVolumeItem {
    QString sourcePath;
    QString relativeKey; // relative path under source root, lowercase key for ImportIndex
    QString seriesName;
    QString displayTitle; // e.g. "龍珠完全版 001"
    QString author;
    int volumeIndex = -1;
    QString subRange; // e.g. "-110" for 107-110
    QString outputFileName; // e.g. "龍珠完全版 001.azw3"
    qint64 sourceSizeBytes = 0;
    bool isManga = true;
    bool isPdf = false;
    bool imported = false;
    bool onDevice = false;
};

struct MangaSeriesGroup {
    QString seriesName;
    QString sourceRoot;
    QString folderPath;
    QString firstVolumePath; // used to lazily extract cover image
    QVector<MangaVolumeItem> volumes;
    qint64 totalSizeBytes = 0;
    int importedCount = 0;
    int onDeviceCount = 0;
};

struct ImportRecord {
    QString sourceKey; // normalized relative or absolute path (lowercase)
    QString outputName; // filename on Kindle documents/
    qint64 outputSize = 0;
    QDateTime importedAt;
};

} // namespace inkdesk
