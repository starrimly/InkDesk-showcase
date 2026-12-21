#include "core/library/MangaSourceScanner.h"
#include "core/converter/ZipArchive.h"
#include "core/library/MetadataCleaner.h"

#include <QCollator>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QXmlStreamReader>
#include <algorithm>

namespace inkdesk {

namespace {

struct QuickEpubMeta {
    QString title;
    QString author;
    int imageCount = 0;
};

QuickEpubMeta probeEpubMeta(const QString& path) {
    QuickEpubMeta m;
    ZipArchive zip;
    if (!zip.openRead(path)) return m;

    QString opfEntry;
    for (const QString& name : zip.entries()) {
        const QString low = name.toLower();
        if (opfEntry.isEmpty() && low.endsWith(QStringLiteral(".opf"))) {
            opfEntry = name;
        }
        if (low.endsWith(QStringLiteral(".jpg")) || low.endsWith(QStringLiteral(".jpeg")) ||
            low.endsWith(QStringLiteral(".png")) || low.endsWith(QStringLiteral(".webp"))) {
            m.imageCount++;
        }
    }
    if (!opfEntry.isEmpty()) {
        QXmlStreamReader xml(zip.readFile(opfEntry));
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement()) {
                const QString local = xml.name().toString().toLower();
                if (local == QStringLiteral("title") && m.title.isEmpty()) {
                    m.title = xml.readElementText().trimmed();
                } else if (local == QStringLiteral("creator") && m.author.isEmpty()) {
                    m.author = xml.readElementText().trimmed();
                }
            }
        }
    }
    return m;
}

} // namespace

QVector<MangaSeriesGroup> MangaSourceScanner::scanDirectories(const QStringList& rootDirs,
                                                              const ImportIndex* importIndex,
                                                              const QSet<QString>& deviceFileNamesLower,
                                                              QStringList* folders) {
    QHash<QString, MangaSeriesGroup> groups;

    for (const QString& root : rootDirs) {
        QDir rootDir(root);
        if (!rootDir.exists()) continue;
        if (folders) folders->append(rootDir.absolutePath());

        QDirIterator it(root,
                        {QStringLiteral("*.epub"), QStringLiteral("*.cbz"), QStringLiteral("*.pdf"),
                         QStringLiteral("*.mobi"), QStringLiteral("*.azw3")},
                        folders ? QDir::Files | QDir::AllDirs | QDir::NoDotAndDotDot : QDir::Files,
                        QDirIterator::Subdirectories);

        while (it.hasNext()) {
            const QString filePath = it.next();
            const QFileInfo fi = it.fileInfo();
            if (fi.isDir()) {
                if (folders) folders->append(fi.absoluteFilePath());
                continue;
            }
            const QString rel = rootDir.relativeFilePath(filePath);
            const QString ext = fi.suffix().toLower();
            const QStringList parts = rel.split(QLatin1Char('/'), Qt::SkipEmptyParts);
            const QString topFolder = parts.size() > 1 ? parts.first() : QString();

            const bool isSingleBookFolder = (topFolder == QStringLiteral("单本书") ||
                                             topFolder == QStringLiteral("单本书2") ||
                                             topFolder.isEmpty());

            QuickEpubMeta meta;
            if (ext == QStringLiteral("epub") && !isSingleBookFolder) {
                // Fast metadata parse only when needed; for root files check quickly too
                meta = probeEpubMeta(filePath);
            } else if (ext == QStringLiteral("epub") && topFolder.isEmpty()) {
                meta = probeEpubMeta(filePath);
            }

            MangaVolumeItem vol;
            vol.sourcePath = QDir::toNativeSeparators(filePath);
            vol.relativeKey = QString(rel).replace(QLatin1Char('/'), QLatin1Char('\\')).toLower();
            vol.sourceSizeBytes = fi.size();
            vol.isPdf = (ext == QStringLiteral("pdf"));

            const ParsedVolumeInfo parsed = MetadataCleaner::parseVolumeInfo(meta.title, fi.fileName(), topFolder);
            vol.author = meta.author;

            if (vol.isPdf) {
                vol.isManga = false;
                vol.seriesName = topFolder.isEmpty() ? QStringLiteral("散落单本书 / PDF") : topFolder;
                vol.displayTitle = MetadataCleaner::cleanBookTitle(fi.completeBaseName());
                vol.outputFileName = MetadataCleaner::sanitizeFileName(vol.displayTitle) + QStringLiteral(".pdf");
            } else if (ext == QStringLiteral("cbz") ||
                       (!isSingleBookFolder && ext == QStringLiteral("epub")) ||
                       (parsed.isMangaPattern && meta.imageCount >= 60)) {
                vol.isManga = true;
                vol.seriesName = parsed.series.isEmpty() ? topFolder : parsed.series;
                vol.volumeIndex = parsed.volumeIndex;
                vol.subRange = parsed.subRange;
                vol.displayTitle = parsed.normalizedTitle;
                vol.outputFileName = MetadataCleaner::sanitizeFileName(vol.displayTitle) + QStringLiteral(".azw3");
            } else {
                vol.isManga = false;
                vol.seriesName = isSingleBookFolder
                                     ? (topFolder.isEmpty() ? QStringLiteral("散落单本书 / 文字书") : topFolder)
                                     : topFolder;
                QString extractedAuthor;
                vol.displayTitle = MetadataCleaner::cleanBookTitle(
                    meta.title.isEmpty() ? fi.completeBaseName() : meta.title, &extractedAuthor);
                if (vol.author.isEmpty()) vol.author = extractedAuthor;
                vol.outputFileName = MetadataCleaner::sanitizeFileName(vol.displayTitle) + QStringLiteral(".azw3");
            }

            if (importIndex) {
                vol.imported = importIndex->isImported(vol.relativeKey) ||
                               importIndex->isImported(vol.sourcePath) ||
                               importIndex->hasOutputFile(vol.outputFileName);
            }
            vol.onDevice = deviceFileNamesLower.contains(vol.outputFileName.toLower());
            if (vol.onDevice) vol.imported = true;

            const QString groupKey = root + QStringLiteral("::") + vol.seriesName;
            auto& g = groups[groupKey];
            if (g.seriesName.isEmpty()) {
                g.seriesName = vol.seriesName;
                g.sourceRoot = root;
                g.folderPath = fi.absolutePath();
                g.firstVolumePath = vol.sourcePath;
            }
            g.totalSizeBytes += vol.sourceSizeBytes;
            if (vol.imported) g.importedCount++;
            if (vol.onDevice) g.onDeviceCount++;
            g.volumes.append(std::move(vol));
        }
    }

    QCollator collator;
    collator.setNumericMode(true);

    QVector<MangaSeriesGroup> result;
    result.reserve(groups.size());
    for (auto it = groups.begin(); it != groups.end(); ++it) {
        auto& g = it.value();
        std::sort(g.volumes.begin(), g.volumes.end(), [&](const MangaVolumeItem& a, const MangaVolumeItem& b) {
            if (a.volumeIndex >= 0 && b.volumeIndex >= 0 && a.volumeIndex != b.volumeIndex) {
                return a.volumeIndex < b.volumeIndex;
            }
            return collator.compare(a.displayTitle, b.displayTitle) < 0;
        });
        if (!g.volumes.isEmpty()) {
            g.firstVolumePath = g.volumes.first().sourcePath;
        }
        result.append(std::move(g));
    }

    std::sort(result.begin(), result.end(), [&](const MangaSeriesGroup& a, const MangaSeriesGroup& b) {
        const bool aMisc = a.seriesName.startsWith(QStringLiteral("散落")) || a.seriesName.startsWith(QStringLiteral("单本书"));
        const bool bMisc = b.seriesName.startsWith(QStringLiteral("散落")) || b.seriesName.startsWith(QStringLiteral("单本书"));
        if (aMisc != bMisc) return !aMisc;
        return a.totalSizeBytes > b.totalSizeBytes;
    });
    return result;
}

QImage MangaSourceScanner::extractCoverThumbnail(const QString& bookFilePath, int maxDim) {
    if (!bookFilePath.endsWith(QStringLiteral(".epub"), Qt::CaseInsensitive) &&
        !bookFilePath.endsWith(QStringLiteral(".cbz"), Qt::CaseInsensitive)) {
        return {};
    }
    ZipArchive zip;
    if (!zip.openRead(bookFilePath)) return {};

    QString coverCandidate;
    QString firstImage;
    QStringList entries = zip.entries();
    std::sort(entries.begin(), entries.end());

    for (const QString& e : entries) {
        const QString low = e.toLower();
        if (!(low.endsWith(QStringLiteral(".jpg")) || low.endsWith(QStringLiteral(".jpeg")) ||
              low.endsWith(QStringLiteral(".png")) || low.endsWith(QStringLiteral(".webp")))) {
            continue;
        }
        if (firstImage.isEmpty()) firstImage = e;
        if (low.contains(QStringLiteral("cover")) || low.contains(QStringLiteral("000")) ||
            low.contains(QStringLiteral("001"))) {
            coverCandidate = e;
            break;
        }
    }
    if (coverCandidate.isEmpty()) coverCandidate = firstImage;
    if (coverCandidate.isEmpty()) return {};

    QImage img;
    if (!img.loadFromData(zip.readFile(coverCandidate))) return {};
    if (img.width() > maxDim || img.height() > maxDim) {
        img = img.scaled(maxDim, maxDim, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    return img;
}

} // namespace inkdesk
