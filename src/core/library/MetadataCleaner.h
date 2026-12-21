#pragma once

#include "core/library/BookModels.h"
#include <QString>

namespace inkdesk {

struct ParsedVolumeInfo {
    QString series;
    int volumeIndex = -1;
    QString subRange;
    QString normalizedTitle;
    bool isMangaPattern = false;
};

class MetadataCleaner {
public:
    static QString sanitizeFileName(const QString& input);
    static QString cleanBookTitle(const QString& rawTitle, QString* extractedAuthor = nullptr);
    static ParsedVolumeInfo parseVolumeInfo(const QString& opfTitle,
                                            const QString& fileName,
                                            const QString& parentFolder);
    static QString normalizeMainTag(const BookRecord& book);
    static bool isLikelyLightNovelSeries(const QString& series, const QString& title);
    static bool isLikelyVerticalTitle(const QString& title, const QString& series);
    static AuditReport auditLibrary(const QVector<BookRecord>& books);
};

} // namespace inkdesk
