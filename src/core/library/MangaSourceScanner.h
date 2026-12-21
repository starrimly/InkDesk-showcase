#pragma once

#include "core/library/BookModels.h"
#include "core/library/ImportIndex.h"
#include <QImage>
#include <QSet>
#include <QStringList>
#include <QVector>

namespace inkdesk {

class MangaSourceScanner {
public:
    static QVector<MangaSeriesGroup> scanDirectories(const QStringList& rootDirs,
                                                     const ImportIndex* importIndex = nullptr,
                                                     const QSet<QString>& deviceFileNamesLower = {},
                                                     QStringList* folders = nullptr);

    static QImage extractCoverThumbnail(const QString& bookFilePath, int maxDim = 260);
};

} // namespace inkdesk
