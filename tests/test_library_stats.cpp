#include "core/library/BookModels.h"
#include "core/library/LibraryStats.h"
#include "core/jobs/JobQueueManager.h"

#include <QDate>
#include <QDateTime>
#include <QTest>

using namespace inkdesk;

// Standalone mock tests for LibraryStats aggregation and trend bucketing.
class TestLibraryStats : public QObject {
    Q_OBJECT

private:
    static BookRecord makeBook(const QStringList& tags,
                               const QVector<BookFormatFile>& formats,
                               const QDateTime& timestamp = QDateTime()) {
        BookRecord book;
        book.tags = tags;
        book.formats = formats;
        book.timestamp = timestamp;
        return book;
    }

    static BookFormatFile makeFormat(const QString& name, qint64 size) {
        BookFormatFile file;
        file.format = name;
        file.sizeBytes = size;
        return file;
    }

    static QDateTime at(int y, int m, int d) {
        return QDateTime(QDate(y, m, d), QTime(12, 0));
    }

    static JobItem makeJob(JobStatus status, int progress) {
        JobItem job;
        job.status = status;
        job.progress = progress;
        return job;
    }

private slots:
    void testEmptyBookStats() {
        const BookStats stats = BookStats::from({});
        QCOMPARE(stats.total, 0);
        QCOMPARE(stats.bytes, qint64(0));
        QVERIFY(stats.categories.isEmpty());
        QVERIFY(stats.formats.isEmpty());
        QVERIFY(stats.additions.isEmpty());
        QCOMPARE(stats.trend(Period::SevenDays, QDate(2024, 3, 10)),
                 QVector<int>(7, 0));
        QCOMPARE(stats.trend(Period::EightWeeks, QDate(2024, 3, 6)),
                 QVector<int>(8, 0));
        QCOMPARE(stats.trend(Period::TwelveMonths, QDate(2024, 3, 15)),
                 QVector<int>(12, 0));
    }

    void testBookAggregationAndPrimaryFields() {
        QVector<BookRecord> books;
        // Multiple formats: all bytes summed, primary format picks EPUB then uppercases.
        books.append(makeBook({QStringLiteral("其他"), QStringLiteral("漫畫")},
                              {makeFormat(QStringLiteral("epub"), 3000000000LL),
                               makeFormat(QStringLiteral("azw3"), 1000000000LL)}));
        // No tags / no formats / no timestamp: defaults to 文字書, 未知, 0 bytes.
        books.append(makeBook({}, {}));
        // 64-bit size beyond 32-bit range and mixed-case format.
        books.append(makeBook({QStringLiteral("輕小說")},
                              {makeFormat(QStringLiteral("Pdf"), 2147483648LL)}));
        books.append(makeBook({QStringLiteral("學習資料")},
                              {makeFormat(QStringLiteral("txt"), 11LL)}));

        const BookStats stats = BookStats::from(books);
        QCOMPARE(stats.total, 4);
        QCOMPARE(stats.bytes, qint64(6147483659LL));
        QCOMPARE(stats.categories.value(QStringLiteral("漫畫")), 1);
        QCOMPARE(stats.categories.value(QStringLiteral("文字書")), 1);
        QCOMPARE(stats.categories.value(QStringLiteral("輕小說")), 1);
        QCOMPARE(stats.categories.value(QStringLiteral("學習資料")), 1);
        QCOMPARE(stats.formats.value(QStringLiteral("EPUB")), 1);
        QCOMPARE(stats.formats.value(QStringLiteral("未知")), 1);
        QCOMPARE(stats.formats.value(QStringLiteral("PDF")), 1);
        QCOMPARE(stats.formats.value(QStringLiteral("TXT")), 1);

        int categorySum = 0;
        for (int n : stats.categories) categorySum += n;
        QCOMPARE(categorySum, stats.total);
        int formatSum = 0;
        for (int n : stats.formats) formatSum += n;
        QCOMPARE(formatSum, stats.total);
    }

    void testDailyTrendAndDateFiltering() {
        QVector<BookRecord> books;
        books.append(makeBook({}, {}, at(2024, 3, 4)));   // oldest bucket
        books.append(makeBook({}, {}, at(2024, 3, 10)));  // today
        books.append(makeBook({}, {}, at(2024, 3, 10)));  // today again
        books.append(makeBook({}, {}, at(2024, 3, 3)));   // before window
        books.append(makeBook({}, {}, at(2024, 3, 11)));  // future
        books.append(makeBook({}, {}, QDateTime()));      // invalid/no date

        const BookStats stats = BookStats::from(books);
        QCOMPARE(stats.total, 6);
        QCOMPARE(stats.trend(Period::SevenDays, QDate(2024, 3, 10)),
                 QVector<int>({1, 0, 0, 0, 0, 0, 2}));
    }

    void testWeeklyTrendMondayBoundaries() {
        QVector<BookRecord> books;
        books.append(makeBook({}, {}, at(2024, 1, 14)));  // Sunday before oldest week
        books.append(makeBook({}, {}, at(2024, 1, 15)));  // Monday, oldest week
        books.append(makeBook({}, {}, at(2024, 1, 21)));  // Sunday, oldest week
        books.append(makeBook({}, {}, at(2024, 1, 22)));  // next Monday
        books.append(makeBook({}, {}, at(2024, 3, 3)));   // Sunday of prior week
        books.append(makeBook({}, {}, at(2024, 3, 4)));   // Monday of current week
        books.append(makeBook({}, {}, at(2024, 3, 6)));   // today (Wednesday)
        books.append(makeBook({}, {}, at(2024, 3, 8)));   // future in current week

        const BookStats stats = BookStats::from(books);
        QCOMPARE(stats.total, 8);
        QCOMPARE(stats.trend(Period::EightWeeks, QDate(2024, 3, 6)),
                 QVector<int>({2, 1, 0, 0, 0, 0, 1, 2}));
    }

    void testMonthlyTrendCrossYearAndLeapDay() {
        QVector<BookRecord> books;
        books.append(makeBook({}, {}, at(2023, 3, 31)));  // before oldest month
        books.append(makeBook({}, {}, at(2023, 4, 1)));   // oldest month
        books.append(makeBook({}, {}, at(2023, 12, 31))); // December across year
        books.append(makeBook({}, {}, at(2024, 1, 1)));   // January new year
        books.append(makeBook({}, {}, at(2024, 2, 29)));  // leap day
        books.append(makeBook({}, {}, at(2024, 3, 1)));   // current month
        books.append(makeBook({}, {}, at(2024, 3, 15)));  // today
        books.append(makeBook({}, {}, at(2024, 3, 20)));  // future in current month
        books.append(makeBook({}, {}, at(2024, 4, 1)));   // future next month

        const BookStats stats = BookStats::from(books);
        QCOMPARE(stats.total, 9);
        QCOMPARE(stats.trend(Period::TwelveMonths, QDate(2024, 3, 15)),
                 QVector<int>({1, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 2}));
    }

    void testMangaStatsSummation() {
        MangaSeriesGroup first;
        first.totalSizeBytes = 5000000000LL;
        first.importedCount = 2;
        for (int i = 0; i < 3; ++i) {
            MangaVolumeItem volume;
            volume.imported = false; // group summary fields must drive the totals
            first.volumes.append(volume);
        }
        MangaSeriesGroup second;
        second.totalSizeBytes = 123456789LL;
        second.importedCount = 1;
        second.volumes.append(MangaVolumeItem());
        second.volumes.append(MangaVolumeItem());

        const MangaStats stats = MangaStats::from({first, second});
        QCOMPARE(stats.series, 2);
        QCOMPARE(stats.volumes, 5);
        QCOMPARE(stats.imported, 3);
        QCOMPARE(stats.bytes, qint64(5123456789LL));

        const MangaStats empty = MangaStats::from({});
        QCOMPARE(empty.series, 0);
        QCOMPARE(empty.volumes, 0);
        QCOMPARE(empty.imported, 0);
        QCOMPARE(empty.bytes, qint64(0));
    }

    void testQueueStatsAllStatusesAndAverageProgress() {
        QVector<JobItem> jobs;
        jobs.append(makeJob(JobStatus::Queued, 90));            // waiting
        jobs.append(makeJob(JobStatus::Converting, 40));        // running
        jobs.append(makeJob(JobStatus::ReadyToTransfer, 80));   // waiting
        jobs.append(makeJob(JobStatus::Transferring, 80));      // running
        jobs.append(makeJob(JobStatus::Completed, 100));        // done
        jobs.append(makeJob(JobStatus::SpaceSkipped, 100));     // failed
        jobs.append(makeJob(JobStatus::Failed, 100));           // failed
        jobs.append(makeJob(JobStatus::Cancelled, 100));        // cancelled

        const QueueStats stats = QueueStats::from(jobs);
        QCOMPARE(stats.waiting, 2);
        QCOMPARE(stats.running, 2);
        QCOMPARE(stats.done, 1);
        QCOMPARE(stats.failed, 2);
        QCOMPARE(stats.cancelled, 1);
        QCOMPARE(stats.runningProgress, 60);

        const QueueStats empty = QueueStats::from({});
        QCOMPARE(empty.waiting, 0);
        QCOMPARE(empty.running, 0);
        QCOMPARE(empty.done, 0);
        QCOMPARE(empty.failed, 0);
        QCOMPARE(empty.cancelled, 0);
        QCOMPARE(empty.runningProgress, 0);
    }

    void testQueueStatsProgressClampingAndNoRunning() {
        QVector<JobItem> clamped;
        clamped.append(makeJob(JobStatus::Converting, -25));
        clamped.append(makeJob(JobStatus::Transferring, 150));
        QCOMPARE(QueueStats::from(clamped).runningProgress, 50);

        QVector<JobItem> over;
        over.append(makeJob(JobStatus::Converting, 130));
        QCOMPARE(QueueStats::from(over).runningProgress, 100);

        QVector<JobItem> under;
        under.append(makeJob(JobStatus::Transferring, -5));
        QCOMPARE(QueueStats::from(under).runningProgress, 0);

        QVector<JobItem> idle;
        idle.append(makeJob(JobStatus::Queued, 50));
        idle.append(makeJob(JobStatus::Completed, 100));
        idle.append(makeJob(JobStatus::Failed, 100));
        QCOMPARE(QueueStats::from(idle).runningProgress, 0);
    }
};

QTEST_GUILESS_MAIN(TestLibraryStats)
#include "test_library_stats.moc"
