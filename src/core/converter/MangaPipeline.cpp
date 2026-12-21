#include "core/converter/MangaPipeline.h"
#include "core/converter/MobiSplitter.h"
#include "core/converter/ZipArchive.h"

#include <QBuffer>
#include <QCollator>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <algorithm>

namespace inkdesk {

namespace {

// Hard wall-clock caps so a hung external tool can never wedge a worker thread forever.
constexpr int kKindlegenTimeoutMs = 300000;
constexpr int kMetaToolTimeoutMs = 180000;
constexpr int kKillGraceMs = 3000;

QString xmlEscape(const QString& s) {
    QString out = s;
    out.replace(QLatin1Char('&'), QStringLiteral("&amp;"));
    out.replace(QLatin1Char('<'), QStringLiteral("&lt;"));
    out.replace(QLatin1Char('>'), QStringLiteral("&gt;"));
    out.replace(QLatin1Char('"'), QStringLiteral("&quot;"));
    return out;
}

QString posixNormJoin(const QString& baseDir, const QString& relHref) {
    QString combined = baseDir.isEmpty() ? relHref : (baseDir + QLatin1Char('/') + relHref);
    combined.replace(QLatin1Char('\\'), QLatin1Char('/'));
    QStringList parts = combined.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QStringList stack;
    for (const QString& p : parts) {
        if (p == QStringLiteral(".")) continue;
        if (p == QStringLiteral("..")) {
            if (!stack.isEmpty()) stack.removeLast();
        } else {
            stack.append(p);
        }
    }
    return stack.join(QLatin1Char('/'));
}

QProcessEnvironment buildCalibreEnv() {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString calTmp = QDir(AppConfig::dataRootDir()).filePath(QStringLiteral("calibre_cli_env"));
    QDir().mkpath(calTmp + QStringLiteral("/cfg"));
    QDir().mkpath(calTmp + QStringLiteral("/cache"));
    QDir().mkpath(calTmp + QStringLiteral("/tmp"));
    if (!env.contains(QStringLiteral("CALIBRE_CONFIG_DIRECTORY"))) {
        env.insert(QStringLiteral("CALIBRE_CONFIG_DIRECTORY"), calTmp + QStringLiteral("/cfg"));
    }
    if (!env.contains(QStringLiteral("CALIBRE_CACHE_DIRECTORY"))) {
        env.insert(QStringLiteral("CALIBRE_CACHE_DIRECTORY"), calTmp + QStringLiteral("/cache"));
    }
    env.insert(QStringLiteral("CALIBRE_TEMP_DIR"), calTmp + QStringLiteral("/tmp"));
    return env;
}

bool extractOrderedPages(const QString& srcPath,
                         QStringList& outPages,
                         QString& outCoverEntry,
                         QString* errOut) {
    ZipArchive zip;
    if (!zip.openRead(srcPath)) {
        if (errOut) *errOut = QStringLiteral("无法打开压缩源书：%1").arg(srcPath);
        return false;
    }

    const QStringList allEntries = zip.entries();
    const QSet<QString> entrySet(allEntries.begin(), allEntries.end());

    QString opfName;
    for (const QString& n : allEntries) {
        if (n.endsWith(QStringLiteral(".opf"), Qt::CaseInsensitive)) {
            opfName = n;
            break;
        }
    }

    QStringList orderedImages;
    QString coverEntry;

    if (!opfName.isEmpty()) {
        const QString opfBase = opfName.contains(QLatin1Char('/'))
                                    ? opfName.left(opfName.lastIndexOf(QLatin1Char('/')))
                                    : QString();
        QHash<QString, QString> manifest;
        QStringList spineRefs;
        QString coverId;
        QString guideCoverHref;

        QXmlStreamReader xml(zip.readFile(opfName));
        while (!xml.atEnd()) {
            xml.readNext();
            if (!xml.isStartElement()) continue;
            const QString tag = xml.name().toString().toLower();
            const auto attrs = xml.attributes();
            if (tag == QStringLiteral("item")) {
                const QString id = attrs.value(QStringLiteral("id")).toString();
                const QString href = attrs.value(QStringLiteral("href")).toString();
                if (!id.isEmpty() && !href.isEmpty()) manifest.insert(id, href);
                if (attrs.value(QStringLiteral("properties")).toString().contains(QStringLiteral("cover-image"))) {
                    coverId = id;
                }
            } else if (tag == QStringLiteral("itemref")) {
                const QString idref = attrs.value(QStringLiteral("idref")).toString();
                if (!idref.isEmpty()) spineRefs.append(idref);
            } else if (tag == QStringLiteral("meta")) {
                if (attrs.value(QStringLiteral("name")).toString() == QStringLiteral("cover")) {
                    coverId = attrs.value(QStringLiteral("content")).toString();
                }
            } else if (tag == QStringLiteral("reference")) {
                if (attrs.value(QStringLiteral("type")).toString() == QStringLiteral("cover")) {
                    guideCoverHref = attrs.value(QStringLiteral("href")).toString();
                }
            }
        }

        if (!coverId.isEmpty() && manifest.contains(coverId)) {
            coverEntry = posixNormJoin(opfBase, manifest.value(coverId));
        } else if (!guideCoverHref.isEmpty()) {
            coverEntry = posixNormJoin(opfBase, guideCoverHref);
        }

        static const QRegularExpression imgSrcRe(QStringLiteral(R"(<img[^>]+src=["']([^"']+)["'])"),
                                                 QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression svgImgRe(QStringLiteral(R"(<image[^>]+(?:xlink:)?href=["']([^"']+)["'])"),
                                                 QRegularExpression::CaseInsensitiveOption);
        QSet<QString> seenPages;
        for (const QString& idref : spineRefs) {
            if (!manifest.contains(idref)) continue;
            const QString htmlEntry = posixNormJoin(opfBase, manifest.value(idref));
            const QString htmlDir = htmlEntry.contains(QLatin1Char('/'))
                                        ? htmlEntry.left(htmlEntry.lastIndexOf(QLatin1Char('/')))
                                        : QString();
            const QString html = QString::fromUtf8(zip.readFile(htmlEntry));
            auto collectMatches = [&](const QRegularExpression& re) {
                auto it = re.globalMatch(html);
                while (it.hasNext()) {
                    const QString imgPath = posixNormJoin(htmlDir, it.next().captured(1));
                    if (entrySet.contains(imgPath) && !seenPages.contains(imgPath)) {
                        seenPages.insert(imgPath);
                        orderedImages.append(imgPath);
                    }
                }
            };
            collectMatches(imgSrcRe);
            collectMatches(svgImgRe);
        }
    }

    QStringList allImages;
    for (const QString& n : allEntries) {
        const QString low = n.toLower();
        if (low.endsWith(QStringLiteral(".jpg")) || low.endsWith(QStringLiteral(".jpeg")) ||
            low.endsWith(QStringLiteral(".png")) || low.endsWith(QStringLiteral(".webp"))) {
            allImages.append(n);
        }
    }

    if (orderedImages.size() < std::max(8, static_cast<int>(allImages.size() * 0.5))) {
        QCollator col;
        col.setNumericMode(true);
        std::sort(allImages.begin(), allImages.end(), [&](const QString& a, const QString& b) {
            return col.compare(a, b) < 0;
        });
        orderedImages = allImages;
    }

    if (orderedImages.isEmpty()) {
        if (errOut) *errOut = QStringLiteral("未在源书中提取到漫画图片页");
        return false;
    }

    if (!entrySet.contains(coverEntry) || !(coverEntry.endsWith(QStringLiteral(".jpg"), Qt::CaseInsensitive) ||
                                            coverEntry.endsWith(QStringLiteral(".jpeg"), Qt::CaseInsensitive) ||
                                            coverEntry.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive) ||
                                            coverEntry.endsWith(QStringLiteral(".webp"), Qt::CaseInsensitive))) {
        coverEntry = orderedImages.first();
    }

    outCoverEntry = coverEntry;
    // Only entry names are retained here: page bytes are streamed one page at a
    // time in convert() so the raw and processed full-book arrays never coexist.
    outPages = orderedImages;
    outPages.removeAll(coverEntry);
    if (outPages.isEmpty() && orderedImages.size() == 1) {
        outPages = orderedImages;
        outCoverEntry.clear();
    }
    return !outPages.isEmpty() || !outCoverEntry.isEmpty();
}

struct FixedLayoutEpub {
    ZipArchive zip;
    QString manifest;
    QString spine;
    int pageCount = 0;
    QString style;
};

bool openFixedLayoutEpub3(FixedLayoutEpub& epub,
                          const QString& outEpubPath,
                          QString* errOut) {
    if (!epub.zip.openWrite(outEpubPath)) {
        if (errOut) *errOut = QStringLiteral("无法创建临时 EPUB3：%1").arg(outEpubPath);
        return false;
    }

    // EPUB 3 spec requires uncompressed mimetype as first entry
    epub.zip.writeFile(QStringLiteral("mimetype"), QByteArray("application/epub+zip"), false);
    epub.zip.writeFile(QStringLiteral("META-INF/container.xml"),
                       QByteArray("<?xml version=\"1.0\"?>"
                                  "<container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
                                  "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" "
                                  "media-type=\"application/oebps-package+xml\"/></rootfiles></container>"));

    epub.style = QStringLiteral(
        "html,body{margin:0;padding:0;width:%1px;height:%2px;overflow:hidden;}"
        "img{display:block;width:%1px;height:%2px;margin:0;padding:0;border:0;}")
                     .arg(MangaPipeline::kScreenW)
                     .arg(MangaPipeline::kScreenH);
    return true;
}

void writeFixedLayoutCover(FixedLayoutEpub& epub, const QByteArray& coverJpeg) {
    if (coverJpeg.isEmpty()) return;
    const int w = MangaPipeline::kScreenW;
    const int h = MangaPipeline::kScreenH;
    epub.zip.writeFile(QStringLiteral("OEBPS/images/cover.jpg"), coverJpeg, false);
    const QString coverHtml = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
        "<html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>cover</title>"
        "<meta name=\"viewport\" content=\"width=%1, height=%2\"/><style>%3</style></head>"
        "<body><img src=\"images/cover.jpg\" alt=\"cover\"/></body></html>")
                                  .arg(w)
                                  .arg(h)
                                  .arg(epub.style);
    epub.zip.writeFile(QStringLiteral("OEBPS/cover.xhtml"), coverHtml.toUtf8());
    epub.manifest += QStringLiteral("<item id=\"coverpage\" href=\"cover.xhtml\" media-type=\"application/xhtml+xml\"/>");
    epub.manifest += QStringLiteral("<item id=\"coverimg\" href=\"images/cover.jpg\" media-type=\"image/jpeg\" properties=\"cover-image\"/>");
    epub.spine += QStringLiteral("<itemref idref=\"coverpage\"/>");
}

// Streams a single processed page into the open EPUB and drops the caller's buffer.
void writeFixedLayoutPage(FixedLayoutEpub& epub, QByteArray& pageJpeg) {
    if (pageJpeg.isEmpty()) return;
    const int w = MangaPipeline::kScreenW;
    const int h = MangaPipeline::kScreenH;
    const int idx = epub.pageCount + 1;
    const QString imgName = QStringLiteral("p%1.jpg").arg(idx, 4, 10, QLatin1Char('0'));
    const QString htmlName = QStringLiteral("p%1.xhtml").arg(idx, 4, 10, QLatin1Char('0'));
    // JPEG is already compressed; storing avoids double-deflate overhead.
    epub.zip.writeFile(QStringLiteral("OEBPS/images/") + imgName, pageJpeg, false);
    pageJpeg = QByteArray(); // release the processed page immediately
    const QString pageHtml = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
        "<html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>page %1</title>"
        "<meta name=\"viewport\" content=\"width=%2, height=%3\"/><style>%4</style></head>"
        "<body><img src=\"images/%5\" alt=\"page %1\"/></body></html>")
                                 .arg(idx)
                                 .arg(w)
                                 .arg(h)
                                 .arg(epub.style, imgName);
    epub.zip.writeFile(QStringLiteral("OEBPS/") + htmlName, pageHtml.toUtf8());
    epub.manifest += QStringLiteral("<item id=\"p%1\" href=\"%2\" media-type=\"application/xhtml+xml\"/>").arg(idx).arg(htmlName);
    epub.manifest += QStringLiteral("<item id=\"img%1\" href=\"images/%2\" media-type=\"image/jpeg\"/>").arg(idx).arg(imgName);
    epub.spine += QStringLiteral("<itemref idref=\"p%1\"/>").arg(idx);
    ++epub.pageCount;
}

void finishFixedLayoutEpub3(FixedLayoutEpub& epub, const ConvertRequest& req) {
    const int w = MangaPipeline::kScreenW;
    const int h = MangaPipeline::kScreenH;

    QString uid = req.title;
    uid.replace(QRegularExpression(QStringLiteral(R"([^\w\-])")), QStringLiteral("_"));
    if (uid.size() > 40) uid = uid.left(40);
    const QString ppd = req.rtl ? QStringLiteral("rtl") : QStringLiteral("ltr");

    const QString opf = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
        "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"uid\" "
        "prefix=\"rendition: http://www.idpf.org/vocab/rendition/#\">\n"
        "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">\n"
        "<dc:title>%1</dc:title><dc:creator>%2</dc:creator><dc:language>ja</dc:language>\n"
        "<dc:identifier id=\"uid\">inkdesk-%3</dc:identifier>\n"
        "<meta property=\"dcterms:modified\">2026-12-01T00:00:00Z</meta>\n"
        "<meta property=\"rendition:layout\">pre-paginated</meta>\n"
        "<meta property=\"rendition:spread\">none</meta>\n"
        "<meta property=\"rendition:orientation\">portrait</meta>\n"
        "<meta name=\"fixed-layout\" content=\"true\"/>\n"
        "<meta name=\"original-resolution\" content=\"%4x%5\"/>\n"
        "<meta name=\"book-type\" content=\"comic\"/>\n"
        "<meta name=\"RegionMagnification\" content=\"true\"/>\n"
        "<meta name=\"cover\" content=\"coverimg\"/>\n"
        "</metadata>\n"
        "<manifest>%6</manifest>\n"
        "<spine page-progression-direction=\"%7\">%8</spine>\n"
        "<guide><reference type=\"cover\" title=\"Cover\" href=\"cover.xhtml\"/></guide>\n"
        "</package>")
                            .arg(xmlEscape(req.title),
                                 xmlEscape(req.author),
                                 xmlEscape(uid))
                            .arg(w)
                            .arg(h)
                            .arg(epub.manifest, ppd, epub.spine);

    epub.zip.writeFile(QStringLiteral("OEBPS/content.opf"), opf.toUtf8());
    epub.zip.close();
}

enum class WaitOutcome {
    Finished,
    Cancelled,
    TimedOut
};

// Total-elapsed polling loop for external tools: never blocks longer than
// timeoutMs, kills the child on cancel/timeout, and reaps it before returning.
WaitOutcome waitForProcess(QProcess& proc,
                           QByteArray* capturedLog,
                           int timeoutMs,
                           const std::atomic<bool>& cancelled) {
    QElapsedTimer timer;
    timer.start();
    while (proc.state() != QProcess::NotRunning) {
        if (cancelled.load()) {
            proc.kill();
            proc.waitForFinished(kKillGraceMs);
            return WaitOutcome::Cancelled;
        }
        const qint64 remaining = static_cast<qint64>(timeoutMs) - timer.elapsed();
        if (remaining <= 0) {
            proc.kill();
            proc.waitForFinished(kKillGraceMs);
            return WaitOutcome::TimedOut;
        }
        const int slice = static_cast<int>(std::min<qint64>(200, remaining));
        if (proc.waitForFinished(slice)) break;
        if (capturedLog) capturedLog->append(proc.readAllStandardOutput());
    }
    if (capturedLog) capturedLog->append(proc.readAllStandardOutput());
    return WaitOutcome::Finished;
}

bool processSucceeded(const QProcess& proc) {
    return proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
}

} // namespace

QImage MangaPipeline::trimWhiteMargins(const QImage& grayImg) {
    if (grayImg.isNull()) return grayImg;
    const QImage gray = (grayImg.format() == QImage::Format_Grayscale8)
                            ? grayImg
                            : grayImg.convertToFormat(QImage::Format_Grayscale8);
    const int w = gray.width();
    const int h = gray.height();
    if (w < 32 || h < 32) return gray;

    const int rowTh = std::max(3, static_cast<int>(w * 0.004));
    const int colTh = std::max(3, static_cast<int>(h * 0.004));

    QVector<int> colCounts(w, 0);
    int y0 = -1, y1 = -1;

    for (int y = 0; y < h; ++y) {
        const uchar* row = gray.constScanLine(y);
        int darkInRow = 0;
        for (int x = 0; x < w; ++x) {
            if (row[x] < 200) {
                ++darkInRow;
                ++colCounts[x];
            }
        }
        if (darkInRow > rowTh) {
            if (y0 < 0) y0 = y;
            y1 = y + 1;
        }
    }

    int x0 = -1, x1 = -1;
    for (int x = 0; x < w; ++x) {
        if (colCounts[x] > colTh) {
            if (x0 < 0) x0 = x;
            x1 = x + 1;
        }
    }

    if (y0 < 0 || x0 < 0 || (y1 - y0) <= 10 || (x1 - x0) <= 10) {
        return gray;
    }

    constexpr int pad = 4;
    x0 = std::max(0, x0 - pad);
    y0 = std::max(0, y0 - pad);
    x1 = std::min(w, x1 + pad);
    y1 = std::min(h, y1 + pad);

    if ((x1 - x0) > w * 0.5 && (y1 - y0) > h * 0.5) {
        return gray.copy(x0, y0, x1 - x0, y1 - y0);
    }
    return gray;
}

QByteArray MangaPipeline::processPageImage(const QByteArray& rawImageData, int jpegQuality) {
    QImage src;
    if (!src.loadFromData(rawImageData)) {
        return {};
    }

    if (src.hasAlphaChannel()) {
        QImage flat(src.size(), QImage::Format_RGB32);
        flat.fill(Qt::white);
        QPainter p(&flat);
        p.drawImage(0, 0, src);
        p.end();
        src = flat;
    }

    QImage gray = src.convertToFormat(QImage::Format_Grayscale8);
    gray = trimWhiteMargins(gray);

    const int w = gray.width();
    const int h = gray.height();
    const double scale = std::min(static_cast<double>(kScreenW) / w, static_cast<double>(kScreenH) / h);
    const int nw = std::max(1, static_cast<int>(std::lround(w * scale)));
    const int nh = std::max(1, static_cast<int>(std::lround(h * scale)));

    if (nw != w || nh != h) {
        gray = gray.scaled(nw, nh, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                   .convertToFormat(QImage::Format_Grayscale8);
    }

    QImage canvas(kScreenW, kScreenH, QImage::Format_Grayscale8);
    canvas.fill(255);
    const int ox = (kScreenW - nw) / 2;
    const int oy = (kScreenH - nh) / 2;
    for (int y = 0; y < nh; ++y) {
        std::memcpy(canvas.scanLine(oy + y) + ox, gray.constScanLine(y), static_cast<size_t>(nw));
    }

    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    canvas.save(&buf, "JPEG", qBound(50, jpegQuality, 95));
    return out;
}

ConvertResult MangaPipeline::convert(const ConvertRequest& req,
                                     const AppConfig& config,
                                     const ConvertProgressFn& onProgress,
                                     const std::atomic<bool>& cancelled) {
    ConvertResult res;
    auto report = [&](int pct, const QString& stage) {
        if (onProgress) onProgress(pct, stage);
    };

    const QString kgExe = AppConfig::resolveKindlegenPath(config.kindlegenPath);
    if (!QFileInfo::exists(kgExe)) {
        res.error = QStringLiteral("未找到 kindlegen.exe，请在工具箱设置路径");
        return res;
    }

    QDir().mkpath(config.cacheDir);
    QTemporaryDir tmpDir(QDir(config.cacheDir).filePath(QStringLiteral("mng_XXXXXX")));
    if (!tmpDir.isValid()) {
        res.error = QStringLiteral("无法创建临时工作目录");
        return res;
    }

    report(5, QStringLiteral("[1/6 拆包] 解包漫画页图"));
    QStringList pageEntries;
    QString coverEntry;
    if (!extractOrderedPages(req.sourcePath, pageEntries, coverEntry, &res.error)) {
        return res;
    }
    if (cancelled.load()) {
        res.error = QStringLiteral("任务已取消");
        return res;
    }

    // Reuse one read handle for cover + every page, so no per-page archive re-open.
    ZipArchive srcZip;
    if (!srcZip.openRead(req.sourcePath)) {
        res.error = QStringLiteral("无法打开压缩源书：%1").arg(req.sourcePath);
        return res;
    }

    // Pages are streamed one by one: only one raw page and one processed page exist
    // in memory at any time, and processed pages are appended directly to the EPUB.
    report(15, QStringLiteral("[2/6 裁边优化] 裁切白边与 1264×1680 排版 (%1 页)").arg(pageEntries.size()));
    const int quality = qBound(60, req.mangaJpegQuality, 95);
    const int totalPages = pageEntries.size();
    const QString epubPath = tmpDir.filePath(QStringLiteral("fxl.epub"));

    report(16, QStringLiteral("[3/6 压图] 封装 EPUB3 容器，逐页压缩写入"));
    QStringList coverHolder = coverEntry.isEmpty() ? QStringList() : QStringList{coverEntry};
    QByteArray coverJpeg;
    if (!coverHolder.isEmpty()) {
        // Cover bytes are read (and released) before the page loop starts.
        const QByteArray rawCover = srcZip.readFile(coverHolder.first());
        coverJpeg = rawCover.isEmpty() ? QByteArray() : processPageImage(rawCover, quality);
        coverHolder.clear();
    }

    FixedLayoutEpub epub;
    if (!openFixedLayoutEpub3(epub, epubPath, &res.error)) {
        return res;
    }

    int writtenPages = 0;
    for (int idx = 0; idx < totalPages; ++idx) {
        if (cancelled.load()) {
            epub.zip.close();
            QFile::remove(epubPath);
            res.error = QStringLiteral("任务已取消");
            return res;
        }
        QByteArray rawPage = srcZip.readFile(pageEntries[idx]);
        QByteArray processed = rawPage.isEmpty() ? QByteArray() : processPageImage(rawPage, quality);
        rawPage = QByteArray(); // release the raw page before decoding the next one
        if (!processed.isEmpty()) {
            if (coverJpeg.isEmpty()) {
                // No dedicated cover entry: reuse the first decodable page as cover.
                coverJpeg = processed;
            }
            writeFixedLayoutPage(epub, processed);
            ++writtenPages;
        }
        const int d = idx + 1;
        if (d % 16 == 0 || d == totalPages) {
            const int pct = 15 + static_cast<int>(45.0 * d / std::max(1, totalPages));
            report(pct, QStringLiteral("[3/6 压图] 裁边优化与压图 %1/%2 页").arg(d).arg(totalPages));
        }
    }
    srcZip.close();
    if (cancelled.load()) {
        epub.zip.close();
        QFile::remove(epubPath);
        res.error = QStringLiteral("任务已取消");
        return res;
    }
    if (writtenPages == 0) {
        epub.zip.close();
        QFile::remove(epubPath);
        res.error = QStringLiteral("所有漫画页均无法解码");
        return res;
    }
    writeFixedLayoutCover(epub, coverJpeg);
    finishFixedLayoutEpub3(epub, req);
    coverJpeg = QByteArray();
    report(62, QStringLiteral("固定版式 EPUB3 封装完成"));
    if (!QFileInfo::exists(epubPath)) {
        res.error = QStringLiteral("封装 EPUB3 失败：%1").arg(epubPath);
        return res;
    }

    report(70, QStringLiteral("[4/6 KindleGen] 生成固定版式容器"));
    const QString mobiPath = tmpDir.filePath(QStringLiteral("out.mobi"));
    {
        QProcess kg;
        kg.setProcessChannelMode(QProcess::MergedChannels);
        kg.setWorkingDirectory(tmpDir.path());
        kg.start(kgExe, {epubPath, QStringLiteral("-c1"), QStringLiteral("-o"), QStringLiteral("out.mobi")});
        if (!kg.waitForStarted(10000)) {
            res.error = QStringLiteral("无法启动 kindlegen.exe：%1").arg(kg.errorString());
            return res;
        }
        kg.closeWriteChannel();
        QByteArray kgLog;
        const WaitOutcome outcome = waitForProcess(kg, &kgLog, kKindlegenTimeoutMs, cancelled);
        if (outcome == WaitOutcome::Cancelled) {
            res.error = QStringLiteral("任务已取消");
            return res;
        }
        if (outcome == WaitOutcome::TimedOut) {
            res.error = QStringLiteral("KindleGen 执行超过 %1 秒，已终止").arg(kKindlegenTimeoutMs / 1000);
            return res;
        }
        if (!processSucceeded(kg)) {
            const QString out = QString::fromLocal8Bit(kgLog);
            res.error = QStringLiteral("KindleGen 生成失败（exitStatus=%1）：%2")
                            .arg(kg.exitStatus() == QProcess::NormalExit ? QStringLiteral("NormalExit")
                                                                         : QStringLiteral("CrashExit"),
                                 out.right(300));
            return res;
        }
        if (!QFileInfo::exists(mobiPath) || QFileInfo(mobiPath).size() < 64 * 1024) {
            const QString out = QString::fromLocal8Bit(kgLog);
            res.error = QStringLiteral("KindleGen 生成失败：%1").arg(out.right(300));
            return res;
        }
    }

    report(86, QStringLiteral("[5/6 EXTH PDOC 补丁] 拆分纯 KF8 (AZW3)"));
    const QString azw3Tmp = tmpDir.filePath(QStringLiteral("out.azw3"));
    if (!MobiSplitter::extractKf8File(mobiPath, azw3Tmp, &res.error)) {
        return res;
    }

    report(92, QStringLiteral("[5/6 EXTH PDOC 补丁] 写入规范元数据与封面"));
    const QString covPath = tmpDir.filePath(QStringLiteral("cover.jpg"));
    if (!coverJpeg.isEmpty()) {
        QFile cf(covPath);
        if (cf.open(QIODevice::WriteOnly)) cf.write(coverJpeg);
    }

    if (QFileInfo::exists(config.ebookMetaExe())) {
        QStringList emArgs = {azw3Tmp, QStringLiteral("--title"), req.title};
        if (!req.author.isEmpty()) emArgs << QStringLiteral("--authors") << req.author;
        if (!req.series.isEmpty()) emArgs << QStringLiteral("--series") << req.series;
        if (req.seriesIndex >= 0) emArgs << QStringLiteral("--index") << QString::number(req.seriesIndex);
        emArgs << QStringLiteral("--tags") << (req.tag.isEmpty() ? QStringLiteral("漫畫") : req.tag);
        if (QFileInfo::exists(covPath)) emArgs << QStringLiteral("--cover") << covPath;

        QProcess em;
        em.setProcessChannelMode(QProcess::MergedChannels);
        em.setProcessEnvironment(buildCalibreEnv());
        em.start(config.ebookMetaExe(), emArgs);
        if (em.waitForStarted(10000)) {
            em.closeWriteChannel();
            QByteArray emLog;
            const WaitOutcome emOutcome = waitForProcess(em, &emLog, kMetaToolTimeoutMs, cancelled);
            if (emOutcome == WaitOutcome::Cancelled) {
                res.error = QStringLiteral("任务已取消");
                return res;
            }
            if (emOutcome == WaitOutcome::TimedOut) {
                res.note = QStringLiteral("ebook-meta 超时已跳过元数据写入");
            } else if (!processSucceeded(em)) {
                res.note = QStringLiteral("ebook-meta 返回异常，已保留 KindleGen 原始元数据");
            }
        }
    }

    report(96, QStringLiteral("[5/6 EXTH PDOC 补丁] 打入 PDOC 封面补丁并校验"));
    if (!ExthPatcher::patchPdoc(azw3Tmp, &res.error)) {
        return res;
    }
    const ExthInfo info = ExthPatcher::inspectFile(azw3Tmp);
    if (info.cdetype != QStringLiteral("PDOC")) {
        res.error = QStringLiteral("PDOC 校验未通过，当前 cdetype=%1").arg(info.cdetype);
        return res;
    }

    QFileInfo outFi(req.outputPath);
    QDir().mkpath(outFi.absolutePath());
    QFile::remove(req.outputPath);
    if (!QFile::rename(azw3Tmp, req.outputPath)) {
        if (!QFile::copy(azw3Tmp, req.outputPath)) {
            res.error = QStringLiteral("移动成品文件失败：%1").arg(req.outputPath);
            return res;
        }
    }

    res.ok = true;
    res.outputPath = req.outputPath;
    res.outputSizeBytes = QFileInfo(req.outputPath).size();
    res.pageCount = writtenPages;
    res.exth = info;
    report(100, QStringLiteral("漫画转换与校验完成"));
    return res;
}

} // namespace inkdesk
