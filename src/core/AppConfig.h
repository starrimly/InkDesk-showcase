#pragma once

#include <QString>
#include <QDir>
#include <QStringList>

namespace inkdesk {

enum class ThemeMode {
    Dawn,
    Dusk
};

enum class MangaQualityPreset {
    Ultra = 88,     // 极清 q88
    Balanced = 80,  // 均衡 q80 (默认，防翻页卡顿)
    Compact = 72    // 省空间 q72
};

enum class PdfImportMode {
    PassThrough,    // 原样直传
    VectorCrop      // 无损矢量切白边 (CropBox)
};

enum class CachePolicy {
    AutoCleanAfterTransfer, // 传机校验成功后自动清理（默认）
    KeepLru2GB,             // 保留最多 2 GB
    KeepLru5GB              // 保留最多 5 GB
};

struct AppConfig {
    ThemeMode themeMode = ThemeMode::Dawn;
    bool enableMicroGlow = true;

    QString calibreLibraryPath = QDir::home().filePath(QStringLiteral("Calibre Library"));
    QString calibreBinDir = QStringLiteral(R"(C:\Program Files\Calibre2)");
    QStringList mangaSourceDirs;
    QString kindlegenPath;
    QString fontsDir;
    QString cacheDir;
    QString pythonExe = QStringLiteral("python");

    MangaQualityPreset mangaQuality = MangaQualityPreset::Balanced;
    PdfImportMode pdfMode = PdfImportMode::VectorCrop;
    CachePolicy cachePolicy = CachePolicy::AutoCleanAfterTransfer;
    bool preferKfxWhenAvailable = false;
    int maxConvertWorkers = 4;
    qint64 reserveDeviceBytes = 1536LL * 1024 * 1024; // 1.5 GiB

    static QString dataRootDir();
    static QString configFilePath();
    static QString importIndexFilePath();
    static QString defaultCacheDir();
    static QString defaultFontsDir();
    static QString resolveKindlegenPath(const QString& configured);
    static QString resolvePdfCropScript();

    QString calibredbExe() const;
    QString ebookConvertExe() const;
    QString ebookMetaExe() const;

    static AppConfig load();
    bool save() const;
};

} // namespace inkdesk
