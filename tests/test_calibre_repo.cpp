#include "core/library/CalibreRepository.h"
#include "core/library/CalibreWriteQueue.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>
#include <atomic>

using namespace inkdesk;

class TestCalibreRepo : public QObject {
    Q_OBJECT
private slots:
    void testLoadBooksFromSqlite() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString dbPath = dir.filePath(QStringLiteral("metadata.db"));
        const QString bookRelDir = QStringLiteral("AuthorA/SampleBook (1)");
        QVERIFY(QDir(dir.path()).mkpath(bookRelDir));

        const QString epubPath = QDir(dir.filePath(bookRelDir)).filePath(QStringLiteral("SampleBook.epub"));
        {
            QFile f(epubPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("dummy epub payload");
        }

        const QString connName = QStringLiteral("test_calibre_setup_") + QUuid::createUuid().toString(QUuid::Id128);
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connName);
            db.setDatabaseName(dbPath);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec(QStringLiteral("CREATE TABLE books (id INTEGER PRIMARY KEY, title TEXT, series_index REAL, path TEXT, has_cover INTEGER, timestamp TEXT)")));
            QVERIFY(q.exec(QStringLiteral("CREATE TABLE authors (id INTEGER PRIMARY KEY, name TEXT)")));
            QVERIFY(q.exec(QStringLiteral("CREATE TABLE books_authors_link (id INTEGER PRIMARY KEY, book INTEGER, author INTEGER)")));
            QVERIFY(q.exec(QStringLiteral("CREATE TABLE tags (id INTEGER PRIMARY KEY, name TEXT)")));
            QVERIFY(q.exec(QStringLiteral("CREATE TABLE books_tags_link (id INTEGER PRIMARY KEY, book INTEGER, tag INTEGER)")));
            QVERIFY(q.exec(QStringLiteral("CREATE TABLE series (id INTEGER PRIMARY KEY, name TEXT)")));
            QVERIFY(q.exec(QStringLiteral("CREATE TABLE books_series_link (id INTEGER PRIMARY KEY, book INTEGER, series INTEGER)")));
            QVERIFY(q.exec(QStringLiteral("CREATE TABLE data (id INTEGER PRIMARY KEY, book INTEGER, format TEXT, uncompressed_size INTEGER, name TEXT)")));

            QVERIFY(q.exec(QStringLiteral("INSERT INTO books VALUES (1, 'Sample Book', 1.0, 'AuthorA/SampleBook (1)', 0, '2026-12-01 17:27:10.718400+00:00')")));
            QVERIFY(q.exec(QStringLiteral("INSERT INTO authors VALUES (1, 'AuthorA')")));
            QVERIFY(q.exec(QStringLiteral("INSERT INTO books_authors_link VALUES (1, 1, 1)")));
            QVERIFY(q.exec(QStringLiteral("INSERT INTO tags VALUES (1, '轻小说')")));
            QVERIFY(q.exec(QStringLiteral("INSERT INTO books_tags_link VALUES (1, 1, 1)")));
            QVERIFY(q.exec(QStringLiteral("INSERT INTO series VALUES (1, 'TestSeries')")));
            QVERIFY(q.exec(QStringLiteral("INSERT INTO books_series_link VALUES (1, 1, 1)")));
            QVERIFY(q.exec(QStringLiteral("INSERT INTO data VALUES (1, 1, 'EPUB', 18, 'SampleBook')")));
            db.close();
        }
        QSqlDatabase::removeDatabase(connName);

        AppConfig cfg;
        cfg.calibreLibraryPath = dir.path();
        CalibreRepository repo(cfg);
        QString err;
        const auto books = repo.loadBooks(&err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(books.size(), 1);
        QCOMPARE(books[0].title, QStringLiteral("Sample Book"));
        QCOMPARE(books[0].timestamp.toUTC(), QDateTime(QDate(2026, 12, 1), QTime(17, 27, 10, 718), Qt::UTC));
        QCOMPARE(books[0].authors, QStringLiteral("AuthorA"));
        QCOMPARE(books[0].series, QStringLiteral("TestSeries"));
        QCOMPARE(books[0].tags, QStringList{QStringLiteral("轻小说")});
        QCOMPARE(books[0].formats.size(), 1);
        QCOMPARE(books[0].formats[0].format, QStringLiteral("EPUB"));
    }

    void testCalibreWriteQueueFifoAndSerial() {
        CalibreWriteQueue queue;
        QSignalSpy busySpy(&queue, &CalibreWriteQueue::busyChanged);

        std::atomic<int> running{0};
        std::atomic<int> maxRunning{0};
        std::atomic<int> executed{0};
        QVector<int> order;
        QMutex orderMutex;

        const int kTasks = 24;
        for (int i = 0; i < kTasks; ++i) {
            queue.enqueue([&running, &maxRunning, &executed, &order, &orderMutex, i]() {
                const int cur = ++running;
                int prev = maxRunning.load();
                while (cur > prev && !maxRunning.compare_exchange_weak(prev, cur)) {}
                QTest::qSleep(2); // widen the window for (forbidden) overlap
                {
                    QMutexLocker lock(&orderMutex);
                    order.append(i);
                }
                --running;
                ++executed;
            });
        }

        QVERIFY(queue.isBusy());
        QVERIFY(queue.pendingCount() >= 1);
        // Draining happens on the queue thread via queued notifications, so
        // an event-loop-aware wait is required.
        QTRY_COMPARE_WITH_TIMEOUT(queue.pendingCount(), 0, 30000);
        QTRY_VERIFY_WITH_TIMEOUT(!queue.isBusy(), 30000);
        QCOMPARE(executed.load(), kTasks);

        // Strict FIFO: tasks ran exactly in submission order.
        QCOMPARE(order.size(), kTasks);
        for (int i = 0; i < kTasks; ++i) QCOMPARE(order.at(i), i);

        // Max simultaneous executions must be exactly 1.
        QCOMPARE(maxRunning.load(), 1);

        // busyChanged: went busy once, and accurately returned to idle.
        QVERIFY(busySpy.count() >= 2);
        QCOMPARE(busySpy.at(0).at(0).toBool(), true);
        QCOMPARE(busySpy.at(busySpy.count() - 1).at(0).toBool(), false);
        QVERIFY(!queue.isBusy());
        QCOMPARE(queue.pendingCount(), 0);
    }
};

QTEST_MAIN(TestCalibreRepo)
#include "test_calibre_repo.moc"
