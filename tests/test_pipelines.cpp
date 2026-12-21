#include "core/AppConfig.h"
#include "core/converter/BookPipeline.h"
#include "core/converter/ExthPatcher.h"
#include "core/converter/MangaPipeline.h"
#include "core/converter/PdfOptimizer.h"
#include "core/converter/ZipArchive.h"

#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

using namespace inkdesk;

class TestPipelines : public QObject {
    Q_OBJECT
private slots:
    void testMangaImageTrimAndFit() {
        // Create an 800x1200 image with large white borders around a dark manga panel
        QImage raw(800, 1200, QImage::Format_RGB32);
        raw.fill(Qt::white);
        QPainter p(&raw);
        p.fillRect(120, 160, 560, 880, QColor(30, 30, 30));
        p.end();

        QByteArray pngBytes;
        QBuffer buf(&pngBytes);
        buf.open(QIODevice::WriteOnly);
        raw.save(&buf, "PNG");

        const QByteArray outJpeg = MangaPipeline::processPageImage(pngBytes, 80);
        QVERIFY(!outJpeg.isEmpty());

        QImage outImg;
        QVERIFY(outImg.loadFromData(outJpeg));
        QCOMPARE(outImg.width(), MangaPipeline::kScreenW);
        QCOMPARE(outImg.height(), MangaPipeline::kScreenH);
    }

    void testEndToEndMangaKindleGenAndSplit() {
        AppConfig cfg = AppConfig::load();
        const QString kg = AppConfig::resolveKindlegenPath(cfg.kindlegenPath);
        if (!QFileInfo::exists(kg)) {
            QSKIP("kindlegen.exe not present");
        }

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        cfg.cacheDir = dir.filePath(QStringLiteral("cache"));

        // Build a lightweight 4-page synthetic CBZ manga
        const QString cbz = dir.filePath(QStringLiteral("test_manga.cbz"));
        {
            ZipArchive z;
            QVERIFY(z.openWrite(cbz));
            for (int i = 1; i <= 4; ++i) {
                QImage page(900, 1300, QImage::Format_RGB32);
                page.fill(Qt::white);
                QPainter pt(&page);
                pt.fillRect(80, 100, 740, 1100, QColor(40 + i * 15, 40 + i * 15, 40 + i * 15));
                pt.setPen(Qt::white);
                pt.drawText(page.rect(), Qt::AlignCenter, QStringLiteral("Page %1").arg(i));
                pt.end();
                QByteArray jpg;
                QBuffer b(&jpg);
                b.open(QIODevice::WriteOnly);
                page.save(&b, "JPEG", 85);
                z.writeFile(QStringLiteral("p%1.jpg").arg(i, 3, 10, QLatin1Char('0')), jpg, false);
            }
            z.close();
        }

        ConvertRequest req;
        req.sourcePath = cbz;
        req.outputPath = dir.filePath(QStringLiteral("out_manga.azw3"));
        req.title = QStringLiteral("測試漫畫 001");
        req.author = QStringLiteral("測試作者");
        req.series = QStringLiteral("測試漫畫");
        req.seriesIndex = 1;
        req.tag = QStringLiteral("漫畫");
        req.mangaJpegQuality = 80;

        std::atomic<bool> cancel{false};
        const auto res = MangaPipeline::convert(req, cfg, nullptr, cancel);
        QVERIFY2(res.ok, qPrintable(res.error));
        QCOMPARE(res.exth.cdetype, QStringLiteral("PDOC"));
        QVERIFY(res.outputSizeBytes > 50 * 1024);
        QVERIFY(res.exth.coverOffset >= 0);
    }

    void testVerticalEpubBookPipeline() {
        AppConfig cfg = AppConfig::load();
        if (!QFileInfo::exists(cfg.ebookConvertExe())) {
            QSKIP("Calibre ebook-convert not present");
        }

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        cfg.cacheDir = dir.filePath(QStringLiteral("cache"));

        const QString epub = dir.filePath(QStringLiteral("vert.epub"));
        {
            ZipArchive z;
            QVERIFY(z.openWrite(epub));
            z.writeFile(QStringLiteral("mimetype"), QByteArray("application/epub+zip"), false);
            z.writeFile(QStringLiteral("META-INF/container.xml"),
                        QByteArray("<?xml version=\"1.0\"?><container version=\"1.0\" "
                                   "xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
                                   "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" "
                                   "media-type=\"application/oebps-package+xml\"/></rootfiles></container>"));
            z.writeFile(QStringLiteral("OEBPS/ch1.xhtml"),
                        QByteArray("<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                                   "<html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>第一章</title></head>"
                                   "<body><h1>第一章</h1><p>這是豎排輕小說測試正文。</p></body></html>"));
            z.writeFile(QStringLiteral("OEBPS/content.opf"),
                        QByteArray("<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                                   "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\" unique-identifier=\"u\">"
                                   "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">"
                                   "<dc:title>涼宮春日測試 01</dc:title><dc:language>zh-TW</dc:language>"
                                   "<dc:identifier id=\"u\">test-vert-1</dc:identifier></metadata>"
                                   "<manifest><item id=\"c1\" href=\"ch1.xhtml\" media-type=\"application/xhtml+xml\"/></manifest>"
                                   "<spine><itemref idref=\"c1\"/></spine></package>"));
            z.close();
        }

        ConvertRequest req;
        req.sourcePath = epub;
        req.outputPath = dir.filePath(QStringLiteral("vert.azw3"));
        req.title = QStringLiteral("涼宮春日測試 01");
        req.author = QStringLiteral("谷川流");
        req.series = QStringLiteral("涼宮春日系列");
        req.seriesIndex = 1;
        req.verticalLayout = true;

        std::atomic<bool> cancel{false};
        const auto res = BookPipeline::convert(req, cfg, nullptr, cancel);
        QVERIFY2(res.ok, qPrintable(res.error));
        QCOMPARE(res.exth.cdetype, QStringLiteral("PDOC"));
        QCOMPARE(res.exth.writingMode, QStringLiteral("vertical-rl"));
    }
};

QTEST_MAIN(TestPipelines)
#include "test_pipelines.moc"
