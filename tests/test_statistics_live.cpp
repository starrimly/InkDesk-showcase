#include "core/library/LibraryWatch.h"
#include "core/library/MangaSourceScanner.h"
#include "theme/GlowWidgets.h"
#include "ui/StatisticsView.h"

#include <QDir>
#include <QFile>
#include <QLabel>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace inkdesk;

class TestStatisticsLive : public QObject {
    Q_OBJECT
private:
    static bool writeFile(const QString& name, const QByteArray& data) {
        QFile file(name);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    }

private slots:
    void queueAndViewUpdates() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        AppConfig cfg;
        cfg.cacheDir = dir.path();
        ImportIndex index(dir.filePath(QStringLiteral("index.json")));
        JobQueueManager queue(cfg, &index);
        queue.setPaused(true);
        StatisticsView view(&queue);
        view.resize(819, 660);
        view.show();
        auto* waiting = view.findChild<QLabel*>(QStringLiteral("等待"));
        auto* cancelled = view.findChild<QLabel*>(QStringLiteral("取消"));
        auto* state = view.findChild<QLabel*>(QStringLiteral("runningProgress"));
        auto* imported = view.findChild<QLabel*>(QStringLiteral("importedPercent"));
        auto* updated = view.findChild<QLabel*>(QStringLiteral("updated"));
        QVERIFY(waiting && cancelled && state && imported && updated);
        QCOMPARE(state->text(), QStringLiteral("已暂停"));
        JobItem task;
        task.transferToKindle = false;
        const auto id = queue.enqueueJob(task);
        QTRY_VERIFY(waiting->text().endsWith(QLatin1Char('1')));
        queue.cancelJob(id);
        QTRY_VERIFY(cancelled->text().endsWith(QLatin1Char('1')));
        QVERIFY(waiting->text().endsWith(QLatin1Char('0')));
        view.hide();
        queue.clearCompleted();
        queue.setPaused(false);
        view.show();
        QCOMPARE(state->text(), QStringLiteral("空闲"));
        QVERIFY(cancelled->text().endsWith(QLatin1Char('0')));

        view.setManga({1, 4, 3, 400});
        QCOMPARE(imported->text(), QStringLiteral("75.0%"));
        view.setManga({1, 4, 4, 400});
        QCOMPARE(imported->text(), QStringLiteral("100.0%"));
        view.setManga({}, false);
        QCOMPARE(imported->text(), QStringLiteral("进度未知"));
        view.setBooks({}, QStringLiteral("unavailable"));
        QVERIFY(updated->text().contains(QStringLiteral("失败")));
        view.setBooks({});
        QVERIFY(updated->text().contains(QStringLiteral("更新于")));
        QSignalSpy refresh(&view, &StatisticsView::refreshRequested);
        QSignalSpy navigation(&view, &StatisticsView::navigateToPage);
        for (auto* button : view.findChildren<GlowButton*>()) {
            button->click();
            if (button->isCheckable()) QVERIFY(button->isChecked());
        }
        QCOMPARE(refresh.size(), 1);
        QCOMPARE(navigation.size(), 2);
        QCOMPARE(navigation[0][0].toInt(), 2);
        QCOMPARE(navigation[1][0].toInt(), 3);
    }

    void databaseAndNestedMangaChanges() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto db = tmp.filePath(QStringLiteral("metadata.db"));
        const auto root = tmp.filePath(QStringLiteral("manga"));
        const auto folder = root + QStringLiteral("/series/volumes");
        QVERIFY(QDir().mkpath(folder));
        QVERIFY(writeFile(db, "data"));
        QStringList folders;
        QVERIFY(MangaSourceScanner::scanDirectories({root}, nullptr, {}, &folders).isEmpty());
        QVERIFY(folders.contains(folder));
        LibraryWatch watch;
        QSignalSpy books(&watch, &LibraryWatch::booksChanged);
        QSignalSpy manga(&watch, &LibraryWatch::mangaChanged);
        watch.start(tmp.path(), folders);
        QVERIFY(writeFile(db, "data changed"));
        const auto book = folder + QStringLiteral("/test.pdf");
        QVERIFY(writeFile(book, "first"));
        QVERIFY(writeFile(folder + QStringLiteral("/test2.pdf"), "second"));
        QTRY_COMPARE_WITH_TIMEOUT(books.size(), 1, 4000);
        QTRY_COMPARE_WITH_TIMEOUT(manga.size(), 1, 4000);
        const auto groups = MangaSourceScanner::scanDirectories({root});
        QCOMPARE(MangaStats::from(groups).volumes, 2);
        QCOMPARE(MangaStats::from(groups).bytes, 11);
        QVERIFY(QFile::remove(book));
        QTRY_COMPARE_WITH_TIMEOUT(manga.size(), 2, 4000);
        watch.stop();
        QVERIFY(writeFile(db, "no new signals"));
        QTest::qWait(800);
        QCOMPARE(books.size(), 1);
        QCOMPARE(manga.size(), 2);
    }
};

QTEST_MAIN(TestStatisticsLive)
#include "test_statistics_live.moc"
