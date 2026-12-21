#include "core/AppConfig.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QSaveFile>
#include <QTemporaryFile>

namespace inkdesk {

QString AppConfig::dataRootDir() {
    QString base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (base.isEmpty()) {
        base = QDir::homePath() + QStringLiteral("/AppData/Local/InkDesk");
    }
    QDir().mkpath(base);
    return base;
}

QString AppConfig::configFilePath() {
    return QDir(dataRootDir()).filePath(QStringLiteral("config.json"));
}

QString AppConfig::importIndexFilePath() {
    return QDir(dataRootDir()).filePath(QStringLiteral("imported_index.json"));
}

static bool isDirWritable(const QString& path) {
    QDir dir(path);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        return false;
    }
    QTemporaryFile probe(dir.filePath(QStringLiteral(".inkdesk_write_XXXXXX")));
    return probe.open();
}

QString AppConfig::defaultCacheDir() {
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        const QString besideApp = QDir(appDir).filePath(QStringLiteral("cache"));
        if (isDirWritable(besideApp)) {
            return besideApp;
        }
    }
    const QString fallback = QDir(dataRootDir()).filePath(QStringLiteral("cache"));
    QDir().mkpath(fallback);
    return fallback;
}

QString AppConfig::defaultFontsDir() {
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        QDir(appDir).filePath(QStringLiteral("resources/fonts")),
    };
    for (const QString& c : candidates) {
        if (QDir(c).exists() && !QDir(c).entryList({"*.ttf", "*.ttc", "*.otf"}, QDir::Files).isEmpty()) {
            return c;
        }
    }
    return QDir(appDir).filePath(QStringLiteral("resources/fonts"));
}

QString AppConfig::resolveKindlegenPath(const QString& configured) {
    if (!configured.isEmpty() && QFileInfo::exists(configured)) {
        return configured;
    }
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        QDir(appDir).filePath(QStringLiteral("tools/kindlegen.exe")),
        QDir(appDir).filePath(QStringLiteral("../tools/kindlegen.exe")),
    };
    for (const QString& c : candidates) {
        if (QFileInfo::exists(c)) {
            return QDir::cleanPath(c);
        }
    }
    return configured;
}

QString AppConfig::resolvePdfCropScript() {
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        QDir(appDir).filePath(QStringLiteral("tools/pdf_crop.py")),
        QDir(appDir).filePath(QStringLiteral("../tools/pdf_crop.py")),
        QDir(appDir).filePath(QStringLiteral("../../tools/pdf_crop.py")),
    };
    for (const QString& c : candidates) {
        if (QFileInfo::exists(c)) {
            return QDir::cleanPath(c);
        }
    }
    return {};
}

QString AppConfig::calibredbExe() const {
    return QDir(calibreBinDir).filePath(QStringLiteral("calibredb.exe"));
}

QString AppConfig::ebookConvertExe() const {
    return QDir(calibreBinDir).filePath(QStringLiteral("ebook-convert.exe"));
}

QString AppConfig::ebookMetaExe() const {
    return QDir(calibreBinDir).filePath(QStringLiteral("ebook-meta.exe"));
}

AppConfig AppConfig::load() {
    AppConfig cfg;
    QFile f(configFilePath());
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        if (doc.isObject()) {
            const QJsonObject o = doc.object();
            cfg.themeMode = (o.value(QStringLiteral("theme")).toString() == QStringLiteral("dusk"))
                                ? ThemeMode::Dusk
                                : ThemeMode::Dawn;
            cfg.enableMicroGlow = o.value(QStringLiteral("enableMicroGlow")).toBool(true);
            if (o.contains(QStringLiteral("calibreLibraryPath"))) {
                cfg.calibreLibraryPath = o.value(QStringLiteral("calibreLibraryPath")).toString(cfg.calibreLibraryPath);
            }
            if (o.contains(QStringLiteral("calibreBinDir"))) {
                cfg.calibreBinDir = o.value(QStringLiteral("calibreBinDir")).toString(cfg.calibreBinDir);
            }
            if (o.contains(QStringLiteral("mangaSourceDirs")) && o.value(QStringLiteral("mangaSourceDirs")).isArray()) {
                cfg.mangaSourceDirs.clear();
                for (const QJsonValue& v : o.value(QStringLiteral("mangaSourceDirs")).toArray()) {
                    const QString s = v.toString().trimmed();
                    if (!s.isEmpty()) cfg.mangaSourceDirs.append(s);
                }
            }
            cfg.kindlegenPath = o.value(QStringLiteral("kindlegenPath")).toString();
            cfg.fontsDir = o.value(QStringLiteral("fontsDir")).toString();
            cfg.cacheDir = o.value(QStringLiteral("cacheDir")).toString();
            cfg.pythonExe = o.value(QStringLiteral("pythonExe")).toString(cfg.pythonExe);

            const int q = o.value(QStringLiteral("mangaQuality")).toInt(80);
            if (q >= 85) cfg.mangaQuality = MangaQualityPreset::Ultra;
            else if (q <= 74) cfg.mangaQuality = MangaQualityPreset::Compact;
            else cfg.mangaQuality = MangaQualityPreset::Balanced;

            cfg.pdfMode = (o.value(QStringLiteral("pdfMode")).toString() == QStringLiteral("passthrough"))
                              ? PdfImportMode::PassThrough
                              : PdfImportMode::VectorCrop;

            const QString cp = o.value(QStringLiteral("cachePolicy")).toString();
            if (cp == QStringLiteral("lru2g")) cfg.cachePolicy = CachePolicy::KeepLru2GB;
            else if (cp == QStringLiteral("lru5g")) cfg.cachePolicy = CachePolicy::KeepLru5GB;
            else cfg.cachePolicy = CachePolicy::AutoCleanAfterTransfer;

            cfg.preferKfxWhenAvailable = o.value(QStringLiteral("preferKfxWhenAvailable")).toBool(false);
            cfg.maxConvertWorkers = qBound(1, o.value(QStringLiteral("maxConvertWorkers")).toInt(4), 8);
            cfg.reserveDeviceBytes = o.value(QStringLiteral("reserveDeviceBytes")).toInteger(cfg.reserveDeviceBytes);
        }
    }

    if (cfg.cacheDir.isEmpty()) cfg.cacheDir = defaultCacheDir();
    if (cfg.fontsDir.isEmpty()) cfg.fontsDir = defaultFontsDir();
    cfg.kindlegenPath = resolveKindlegenPath(cfg.kindlegenPath);
    return cfg;
}

bool AppConfig::save() const {
    QJsonObject o;
    o.insert(QStringLiteral("theme"), themeMode == ThemeMode::Dusk ? QStringLiteral("dusk") : QStringLiteral("dawn"));
    o.insert(QStringLiteral("enableMicroGlow"), enableMicroGlow);
    o.insert(QStringLiteral("calibreLibraryPath"), calibreLibraryPath);
    o.insert(QStringLiteral("calibreBinDir"), calibreBinDir);
    QJsonArray dirs;
    for (const QString& d : mangaSourceDirs) dirs.append(d);
    o.insert(QStringLiteral("mangaSourceDirs"), dirs);
    o.insert(QStringLiteral("kindlegenPath"), kindlegenPath);
    o.insert(QStringLiteral("fontsDir"), fontsDir);
    o.insert(QStringLiteral("cacheDir"), cacheDir);
    o.insert(QStringLiteral("pythonExe"), pythonExe);
    o.insert(QStringLiteral("mangaQuality"), static_cast<int>(mangaQuality));
    o.insert(QStringLiteral("pdfMode"), pdfMode == PdfImportMode::PassThrough ? QStringLiteral("passthrough") : QStringLiteral("vector_crop"));
    o.insert(QStringLiteral("cachePolicy"),
             cachePolicy == CachePolicy::KeepLru2GB ? QStringLiteral("lru2g")
             : (cachePolicy == CachePolicy::KeepLru5GB ? QStringLiteral("lru5g") : QStringLiteral("auto_clean")));
    o.insert(QStringLiteral("preferKfxWhenAvailable"), preferKfxWhenAvailable);
    o.insert(QStringLiteral("maxConvertWorkers"), maxConvertWorkers);
    o.insert(QStringLiteral("reserveDeviceBytes"), reserveDeviceBytes);

    QSaveFile f(configFilePath());
    const QByteArray data = QJsonDocument(o).toJson(QJsonDocument::Indented);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit();
}

} // namespace inkdesk
