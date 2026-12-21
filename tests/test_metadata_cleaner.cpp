#include "core/library/MetadataCleaner.h"

#include <QtTest>

using namespace inkdesk;

class TestMetadataCleaner : public QObject {
    Q_OBJECT
private slots:
    void testSanitizeFileName() {
        const QString cleaned = MetadataCleaner::sanitizeFileName(QStringLiteral("Book: A/B*C?\"<test>|name "));
        QVERIFY(!cleaned.contains(QLatin1Char(':')));
        QVERIFY(!cleaned.contains(QLatin1Char('/')));
        QVERIFY(!cleaned.contains(QLatin1Char('*')));
        QVERIFY(!cleaned.contains(QLatin1Char('?')));
        QVERIFY(!cleaned.isEmpty());
    }

    void testCleanBookTitleAndAuthor() {
        QString author;
        const QString title = MetadataCleaner::cleanBookTitle(QStringLiteral("[作者测试] 示例书名 (精校版)"), &author);
        QVERIFY(!title.isEmpty());
    }

    void testParseVolumeInfo() {
        const auto info = MetadataCleaner::parseVolumeInfo(
            QStringLiteral("葬送的芙莉莲 第01卷"),
            QStringLiteral("葬送的芙莉莲_Vol.01.epub"),
            QStringLiteral("葬送的芙莉莲"));
        QVERIFY(!info.series.isEmpty());
        QCOMPARE(info.volumeIndex, 1);
    }

    void testAuditLibrary() {
        BookRecord b1;
        b1.calibreId = 1;
        b1.title = QStringLiteral("测试书籍");
        b1.authors = QStringLiteral("作者A");
        BookFormatFile f1;
        f1.format = QStringLiteral("EPUB");
        f1.filePath = QStringLiteral("test.epub");
        f1.sizeBytes = 1024;
        b1.formats.append(f1);

        const auto report = MetadataCleaner::auditLibrary({b1});
        QCOMPARE(report.totalBooks, 1);
    }
};

QTEST_MAIN(TestMetadataCleaner)
#include "test_metadata_cleaner.moc"
