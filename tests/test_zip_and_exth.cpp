#include "core/converter/ExthPatcher.h"
#include "core/converter/ZipArchive.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

using namespace inkdesk;

class TestZipAndExth : public QObject {
    Q_OBJECT
private slots:
    void testZipRoundTrip() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString zipPath = dir.filePath(QStringLiteral("sample.epub"));

        {
            ZipArchive w;
            QVERIFY(w.openWrite(zipPath));
            QVERIFY(w.writeFile(QStringLiteral("mimetype"), QByteArray("application/epub+zip"), false));
            QVERIFY(w.writeFile(QStringLiteral("OEBPS/hello.txt"), QByteArray("hello inkdesk"), true));
            w.close();
        }
        {
            ZipArchive r;
            QVERIFY(r.openRead(zipPath));
            QVERIFY(r.contains(QStringLiteral("mimetype")));
            QVERIFY(r.contains(QStringLiteral("OEBPS/hello.txt")));
            QCOMPARE(r.readFile(QStringLiteral("mimetype")), QByteArray("application/epub+zip"));
            QCOMPARE(r.readFile(QStringLiteral("OEBPS/hello.txt")), QByteArray("hello inkdesk"));
        }
    }

    void testExthInspectAndPatchPdoc() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString fakeAzw = dir.filePath(QStringLiteral("fake.azw3"));

        auto appendU32 = [](QByteArray& b, uint32_t v) {
            uchar tmp[4];
            qToBigEndian<uint32_t>(v, tmp);
            b.append(reinterpret_cast<const char*>(tmp), 4);
        };

        QByteArray blob(128, '\0');
        blob.append("EXTH");
        appendU32(blob, 48); // header len
        appendU32(blob, 2);  // 2 records
        // Record 1: 501 = EBOK
        appendU32(blob, 501);
        appendU32(blob, 12);
        blob.append("EBOK");
        // Record 2: 503 = Title
        const QByteArray ttl = QByteArray("InkDeskTest");
        appendU32(blob, 503);
        appendU32(blob, static_cast<uint32_t>(8 + ttl.size()));
        blob.append(ttl);

        {
            QFile f(fakeAzw);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(blob);
        }

        const auto before = ExthPatcher::inspectFile(fakeAzw);
        QVERIFY(before.valid);
        QCOMPARE(before.cdetype, QStringLiteral("EBOK"));
        QCOMPARE(before.title, QStringLiteral("InkDeskTest"));

        QString err;
        QVERIFY2(ExthPatcher::patchPdoc(fakeAzw, &err), qPrintable(err));

        const auto after = ExthPatcher::inspectFile(fakeAzw);
        QCOMPARE(after.cdetype, QStringLiteral("PDOC"));
    }
};

QTEST_MAIN(TestZipAndExth)
#include "test_zip_and_exth.moc"
