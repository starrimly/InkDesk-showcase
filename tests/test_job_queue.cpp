#include "core/AppConfig.h"
#include "core/jobs/JobQueueManager.h"
#include "core/library/ImportIndex.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTest>
#include <QTemporaryDir>

using namespace inkdesk;

// JobQueueManager control-plane tests: paused queues, cancel/retry transitions
// and safe bulk operations / teardown. Only local PDF copy jobs run workers.
class TestJobQueue : public QObject {
    Q_OBJECT

private:
    static JobItem makeJob(const QString& id) {
        JobItem item;
        item.id = id;
        item.title = QStringLiteral("job ") + id;
        item.sourcePath = QStringLiteral("C:/nonexistent/source.epub");
        item.cachedOutputPath.clear();
        item.transferToKindle = false; // never dispatch a transport worker
        return item;
    }

    static bool writeFile(const QString& path, const QByteArray& data) {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    }

    static QByteArray readFile(const QString& path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

private slots:
    void testPausedQueueDoesNotExecuteJobs() {
        AppConfig config;
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        config.cacheDir = tmp.path();
        ImportIndex index;

        JobQueueManager queue(config, &index);
        queue.setPaused(true);

        const QString id = queue.enqueueJob(makeJob(QStringLiteral("paused")));
        const QVector<JobItem> snap = queue.snapshot();
        QCOMPARE(snap.size(), 1);
        QCOMPARE(snap.first().status, JobStatus::Queued);
        QCOMPARE(snap.first().id, id);
        QCOMPARE(queue.activeCount(), 1);

        // Even after the event loop spins, a paused queue must not start work.
        QTest::qWait(60);
        QCOMPARE(queue.snapshot().first().status, JobStatus::Queued);
    }

    void testCancelAndRetryTransitions() {
        AppConfig config;
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        config.cacheDir = tmp.path();
        ImportIndex index;

        JobQueueManager queue(config, &index);
        queue.setPaused(true);

        const QString id = queue.enqueueJob(makeJob(QStringLiteral("cancel-retry")));
        QCOMPARE(queue.snapshot().first().status, JobStatus::Queued);

        queue.cancelJob(id);
        QCOMPARE(queue.snapshot().first().status, JobStatus::Cancelled);
        QCOMPARE(queue.activeCount(), 0);

        queue.retryJob(id);
        // No cached output exists, so retry re-queues for conversion.
        QCOMPARE(queue.snapshot().first().status, JobStatus::Queued);
        QCOMPARE(queue.activeCount(), 1);

        // Unknown ids are harmless no-ops.
        queue.cancelJob(QStringLiteral("missing"));
        queue.retryJob(QStringLiteral("missing"));
        QCOMPARE(queue.snapshot().size(), 1);
    }

    void testBulkOperationsAndDestructionSafety() {
        AppConfig config;
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        config.cacheDir = tmp.path();

        // Nested scope so destructor (thread pool shutdown) is exercised.
        {
            ImportIndex index;
            JobQueueManager queue(config, &index);
            queue.setPaused(true);

            // Empty queue: both bulk helpers are safe no-ops.
            queue.retryReadyTransfers();
            queue.clearCompleted();
            QCOMPARE(queue.snapshot().size(), 0);

            queue.enqueueBatch({makeJob(QStringLiteral("a")),
                                makeJob(QStringLiteral("b")),
                                makeJob(QStringLiteral("c"))});
            QCOMPARE(queue.snapshot().size(), 3);

            // No failed / space-skipped entries with cached outputs exist, so
            // retryReadyTransfers() must leave the queue untouched.
            queue.retryReadyTransfers();
            QCOMPARE(queue.snapshot().size(), 3);

            // Cancelled jobs are purged by clearCompleted().
            queue.cancelJob(QStringLiteral("a"));
            queue.clearCompleted();
            const QVector<JobItem> after = queue.snapshot();
            QCOMPARE(after.size(), 2);
            for (const auto& j : after) {
                QVERIFY(j.id != QStringLiteral("a"));
                QCOMPARE(j.status, JobStatus::Queued);
            }
        }

        // A paused manager with an in-flight-looking job still tears down
        // cleanly (cancel flags set, pool cleared, waitForDone returns).
        ImportIndex index;
        auto* heapQueue = new JobQueueManager(config, &index);
        heapQueue->setPaused(true);
        heapQueue->enqueueJob(makeJob(QStringLiteral("teardown")));
        delete heapQueue;
        QVERIFY(true);
    }

    void testRetryAllFailed() {
        AppConfig config;
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        config.cacheDir = tmp.path();
        ImportIndex index;

        JobQueueManager queue(config, &index);
        queue.setPaused(true);

        const QString id1 = queue.enqueueJob(makeJob(QStringLiteral("r1")));
        const QString id2 = queue.enqueueJob(makeJob(QStringLiteral("r2")));
        const QString id3 = queue.enqueueJob(makeJob(QStringLiteral("r3")));

        queue.cancelJob(id1);
        queue.cancelJob(id2);
        QCOMPARE(queue.activeCount(), 1);

        const int retried = queue.retryAllFailed();
        QCOMPARE(retried, 2);
        QCOMPARE(queue.activeCount(), 3);
        for (const auto& j : queue.snapshot()) {
            QCOMPARE(j.status, JobStatus::Queued);
            QVERIFY(j.id == id1 || j.id == id2 || j.id == id3);
        }
        QCOMPARE(queue.retryAllFailed(), 0);
    }

    void testPurgeCachePreservesForeignFiles() {
        AppConfig config;
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        config.cacheDir = tmp.path();
        ImportIndex index;
        JobQueueManager queue(config, &index);

        const QStringList protectedFiles = {
            QDir(tmp.path()).filePath(QStringLiteral("keep-root.txt")),
            QDir(tmp.path()).filePath(QStringLiteral("keep-root.pdf")),
            QDir(tmp.path()).filePath(QStringLiteral("nested/keep-deep.txt")),
            QDir(tmp.path()).filePath(QStringLiteral("nested/keep-deep.pdf")),
            QDir(tmp.path()).filePath(QStringLiteral("staging/keep-staging.txt")),
            QDir(tmp.path()).filePath(QStringLiteral("staging/keep-staging.pdf")),
            QDir(tmp.path()).filePath(QStringLiteral("staging/nested/keep-nested.txt")),
            QDir(tmp.path()).filePath(QStringLiteral("staging/nested/keep-nested.pdf")),
        };
        for (const QString& path : protectedFiles) {
            QVERIFY(writeFile(path, QByteArrayLiteral("keep me")));
        }

        QCOMPARE(queue.cacheSizeBytes(), 0);
        QVERIFY(queue.purgeCache());

        for (const QString& path : protectedFiles) {
            QVERIFY2(QFileInfo::exists(path), qPrintable(path));
        }
    }

    void testDualPdfSameOutputNameRemainIsolated() {
        AppConfig config;
        QTemporaryDir cacheTmp;
        QTemporaryDir sourceTmp;
        QVERIFY(cacheTmp.isValid() && sourceTmp.isValid());
        config.cacheDir = cacheTmp.path();
        ImportIndex index;
        JobQueueManager queue(config, &index);
        queue.setPaused(true);

        const QByteArray payloadA("pdf source A");
        const QByteArray payloadB("pdf source B with other bytes");
        const QString sourceA = QDir(sourceTmp.path()).filePath(QStringLiteral("source-a.pdf"));
        const QString sourceB = QDir(sourceTmp.path()).filePath(QStringLiteral("source-b.pdf"));
        QVERIFY(writeFile(sourceA, payloadA));
        QVERIFY(writeFile(sourceB, payloadB));

        auto makePdfJob = [](const QString& id, const QString& source) {
            JobItem item;
            item.id = id;
            item.title = id;
            item.sourcePath = source;
            item.outputFileName = QStringLiteral("same-name.pdf");
            item.route = JobRoute::PdfDocument;
            item.convertReq.sourcePath = source;
            item.convertReq.pdfMode = PdfImportMode::PassThrough;
            item.transferToKindle = false;
            return item;
        };
        queue.enqueueBatch({makePdfJob(QStringLiteral("pdf-a"), sourceA),
                            makePdfJob(QStringLiteral("pdf-b"), sourceB)});
        queue.setPaused(false);

        auto byId = [&queue](const QString& id) {
            for (const JobItem& item : queue.snapshot()) {
                if (item.id == id) return item;
            }
            return JobItem{};
        };
        QTRY_VERIFY_WITH_TIMEOUT(byId(QStringLiteral("pdf-a")).status == JobStatus::Completed &&
                                     byId(QStringLiteral("pdf-b")).status == JobStatus::Completed,
                                 5000);

        const JobItem jobA = byId(QStringLiteral("pdf-a"));
        const JobItem jobB = byId(QStringLiteral("pdf-b"));
        QVERIFY(!jobA.cachedOutputPath.isEmpty());
        QVERIFY(!jobB.cachedOutputPath.isEmpty());
        const QString outA = QFileInfo(jobA.cachedOutputPath).absoluteFilePath();
        const QString outB = QFileInfo(jobB.cachedOutputPath).absoluteFilePath();
        QVERIFY(outA != outB);
        QCOMPARE(readFile(outA), payloadA);
        QCOMPARE(readFile(outB), payloadB);

        QCOMPARE(queue.cacheSizeBytes(), payloadA.size() + payloadB.size());
        queue.setPaused(true);
        queue.enqueueJob(makeJob(QStringLiteral("waiting")));
        QVERIFY(!queue.purgeCache());
        QCOMPARE(readFile(outA), payloadA);
        queue.cancelJob(QStringLiteral("waiting"));
        QVERIFY(queue.purgeCache());
        QCOMPARE(queue.cacheSizeBytes(), 0);
        QVERIFY(!QFileInfo::exists(jobA.cachedOutputPath));
        QVERIFY(!QFileInfo::exists(jobB.cachedOutputPath));
        QVERIFY(QFileInfo::exists(sourceA));
        QVERIFY(QFileInfo::exists(sourceB));
        QCOMPARE(readFile(sourceA), payloadA);
        QCOMPARE(readFile(sourceB), payloadB);
    }

    void testRetryGuardsLoadedJobStates() {
        AppConfig config;
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        config.cacheDir = tmp.path();
        ImportIndex index;
        JobQueueManager queue(config, &index);
        queue.setPaused(true);

        const QString cached = QDir(tmp.path()).filePath(QStringLiteral("staging/cached.pdf"));
        QVERIFY(writeFile(cached, QByteArrayLiteral("cached output")));

        auto stateJob = [](const QString& id, JobStatus status, const QString& cachedOutput) {
            JobItem item;
            item.id = id;
            item.title = id;
            item.sourcePath = QStringLiteral("C:/nonexistent/source.epub");
            item.cachedOutputPath = cachedOutput;
            item.transferToKindle = false;
            item.status = status;
            return item;
        };
        queue.enqueueJob(stateJob(QStringLiteral("completed"), JobStatus::Completed, QString()));
        queue.enqueueJob(stateJob(QStringLiteral("converting"), JobStatus::Converting, QString()));
        queue.enqueueJob(stateJob(QStringLiteral("failed-no-transfer"), JobStatus::Failed, cached));

        queue.retryJob(QStringLiteral("completed"));
        queue.retryJob(QStringLiteral("converting"));
        queue.retryReadyTransfers();

        auto statusOf = [&queue](const QString& id) {
            for (const JobItem& item : queue.snapshot()) {
                if (item.id == id) return item.status;
            }
            return JobStatus::Cancelled;
        };
        QCOMPARE(statusOf(QStringLiteral("completed")), JobStatus::Completed);
        QCOMPARE(statusOf(QStringLiteral("converting")), JobStatus::Converting);
        QCOMPARE(statusOf(QStringLiteral("failed-no-transfer")), JobStatus::Failed);
        auto changed = stateJob(QStringLiteral("changed"), JobStatus::Failed, cached);
        changed.transferToKindle = true;
        changed.outputBytes = 1234;
        queue.enqueueJob(changed);
        QCOMPARE(queue.retryReadyTransfers(), 0);
        queue.retryJob(changed.id);
        QCOMPARE(statusOf(changed.id), JobStatus::Queued);
    }
};

QTEST_MAIN(TestJobQueue)
#include "test_job_queue.moc"
