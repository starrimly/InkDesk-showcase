#include "theme/ThemeManager.h"
#include "theme/ThemePalette.h"
#include "ui/CalibreLibraryView.h"
#include "ui/MangaSourcesView.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QImage>
#include <QLineEdit>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QVector>
#include <QWidget>
#include <algorithm>
#include <cmath>

using namespace inkdesk;

// Stage 0 performance contracts:
//   * theme switches are one cached QSS build + one full apply (no storms);
//   * the cross-fade overlay is safe under rapid toggles / early teardown;
//   * the hidden Calibre gallery ingest is cheap and async covers never
//     dangle across an immediate delete.
class TestThemeAndLibraryPerf : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        qRegisterMetaType<inkdesk::ThemeMode>("inkdesk::ThemeMode");
    }

    void testThemeManagerCacheAndSingleApply();
    void testCrossFadeOverlaySafety();
    void testCalibreHiddenSetBooksFastAndAsyncCoverLifecycle();
    void testCoverLruEvictionAndMtimePreserve();
    void testSearchDebounceCoalescesInput();
    void testPaletteContrast();
    void testMangaSelectionAfterFilteringAndSubmit();
    void testGalleryAdaptiveLayout();
};

void TestThemeAndLibraryPerf::testThemeManagerCacheAndSingleApply() {
    auto& tm = ThemeManager::instance();

    tm.setMode(ThemeMode::Dawn, false);
    tm.resetTelemetryForTest();

    QSignalSpy paletteSpy(&tm, &ThemeManager::paletteUpdated);
    QSignalSpy modeSpy(&tm, &ThemeManager::modeChanged);

    // Dawn -> Dusk: exactly one build, one apply, one of each signal.
    tm.setMode(ThemeMode::Dusk, false);
    QCOMPARE(tm.mode(), ThemeMode::Dusk);
    QCOMPARE(tm.styleSheetBuildCount(), 1);
    QCOMPARE(tm.styleSheetApplyCount(), 1);
    QCOMPARE(paletteSpy.count(), 1);
    QCOMPARE(modeSpy.count(), 1);

    // Same-mode setMode is a strict no-op.
    tm.setMode(ThemeMode::Dusk, false);
    QCOMPARE(tm.styleSheetBuildCount(), 1);
    QCOMPARE(tm.styleSheetApplyCount(), 1);
    QCOMPARE(paletteSpy.count(), 1);
    QCOMPARE(modeSpy.count(), 1);

    // Dusk -> Dawn: the second (and last) QSS build, one more apply.
    tm.setMode(ThemeMode::Dawn, false);
    QCOMPARE(tm.mode(), ThemeMode::Dawn);
    QCOMPARE(tm.styleSheetBuildCount(), 2);
    QCOMPARE(tm.styleSheetApplyCount(), 2);

    // 4 rapid round trips: zero rebuilds (100% cache hit), exactly 4 applies.
    for (int i = 0; i < 4; ++i) {
        tm.toggleMode(false);
    }
    QCOMPARE(tm.styleSheetBuildCount(), 2);
    QCOMPARE(tm.styleSheetApplyCount(), 6);

    // Semantic tone rules must ship with both cached stylesheets.
    const QString dawnQss = tm.buildGlobalStyleSheet();
    tm.toggleMode(false);
    const QString duskQss = tm.buildGlobalStyleSheet();
    for (const QString& qss : {dawnQss, duskQss}) {
        QVERIFY(qss.contains(QStringLiteral("QLabel[tone=\"secondary\"]")));
        QVERIFY(qss.contains(QStringLiteral("QLabel[tone=\"muted\"]")));
    }

    // Leave the singleton in a clean, deterministic state for other tests.
    tm.resetTelemetryForTest();
}

void TestThemeAndLibraryPerf::testCrossFadeOverlaySafety() {
    auto* host = new QWidget();
    host->resize(320, 200);
    host->show();
    QVERIFY(QTest::qWaitForWindowExposed(host));

    // Smoke mode: synchronous callback, no overlay children at all.
    qApp->setProperty("inkdeskSmokeMode", true);
    int smokeCalls = 0;
    ThemeTransitionOverlay::runCrossFade(host, [&smokeCalls]() { ++smokeCalls; });
    QCOMPARE(smokeCalls, 1);
    QCOMPARE(host->findChildren<ThemeTransitionOverlay*>().size(), 0);

    // Real mode with micro-glow on: two rapid fades plus a mid-flight resize,
    // then immediate destruction of the host while the animation runs.
    qApp->setProperty("inkdeskSmokeMode", false);
    ThemeManager::instance().setMicroGlowEnabled(true);

    int liveCalls = 0;
    ThemeTransitionOverlay::runCrossFade(host, [&liveCalls]() { ++liveCalls; });
    ThemeTransitionOverlay::runCrossFade(host, [&liveCalls]() { ++liveCalls; });
    host->resize(400, 260);
    QCOMPARE(liveCalls, 2);

    host->hide();
    delete host; // stale overlays and event filters must die with the window.
    QTest::qWait(40);
    QApplication::processEvents();
    QVERIFY(true); // reaching here means no crash / no dangling filter.
}

void TestThemeAndLibraryPerf::testCalibreHiddenSetBooksFastAndAsyncCoverLifecycle() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    // Six real 240x320 PNG covers on disk.
    QStringList realCovers;
    for (int i = 0; i < 6; ++i) {
        QImage img(240, 320, QImage::Format_RGB32);
        img.fill(QColor((i * 41) % 255, (i * 97) % 255, (i * 13) % 255));
        const QString path = tmp.filePath(QStringLiteral("cover%1.png").arg(i));
        QVERIFY(img.save(path, "PNG"));
        realCovers.append(path);
    }

    // 500 books: rotating real / missing / empty cover paths.
    QVector<BookRecord> books;
    books.reserve(500);
    for (int i = 0; i < 500; ++i) {
        BookRecord b;
        b.calibreId = i + 1;
        b.title = QStringLiteral("书名 #%1").arg(i);
        b.authors = QStringLiteral("作者 %1").arg(i % 7);
        switch (i % 3) {
        case 0: b.coverPath = realCovers.at(i % realCovers.size()); break;
        case 1: b.coverPath = tmp.filePath(QStringLiteral("missing%1.png").arg(i)); break;
        default: b.coverPath = QString(); break;
        }
        b.formats.append({QStringLiteral("EPUB"),
                          QStringLiteral("C:/nonexistent/book%1.epub").arg(i), 4096});
        books.append(b);
    }

    // Hidden ingest must stay cheap: no cards, no table rows, no cover I/O.
    auto* view = new CalibreLibraryView();
    QVERIFY(!view->isVisible());
    QElapsedTimer timer;
    timer.start();
    view->setBooks(books);
    const qint64 hiddenMs = timer.elapsed();
    QVERIFY2(hiddenMs < 30,
             qPrintable(QStringLiteral("hidden setBooks took %1 ms").arg(hiddenMs)));

    // Visible pass: delegate painting kicks off async cover decodes.
    view->resize(960, 640);
    view->show();
    QVERIFY(QTest::qWaitForWindowExposed(view));
    QApplication::processEvents();
    QVERIFY(!view->grab().isNull());

    // Let at least one decode batch land back on the GUI thread.
    QTest::qWait(120);
    QApplication::processEvents();
    QVERIFY(!view->grab().isNull());

    // Rapid reset + immediate destroy while decodes may still be in flight.
    view->setBooks(books.mid(0, 50));
    view->hide();
    delete view;
    QTest::qWait(80);
    QApplication::processEvents();
    QVERIFY(true); // no dangling pointers, no crash after teardown.
}

void TestThemeAndLibraryPerf::testCoverLruEvictionAndMtimePreserve() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    // Three real small PNG covers on disk.
    QVector<BookRecord> books;
    for (int i = 0; i < 3; ++i) {
        QImage img(64, 86, QImage::Format_RGB32);
        img.fill(QColor(i * 60, 30, 200 - i * 40));
        const QString path = tmp.filePath(QStringLiteral("lru%1.png").arg(i));
        QVERIFY(img.save(path, "PNG"));
        BookRecord b;
        b.calibreId = i + 1;
        b.title = QStringLiteral("LRU %1").arg(i);
        b.coverPath = path;
        books.append(b);
    }

    CalibreBookModel model;
    model.setCoverCacheLimits(2, 20 * 1024 * 1024);
    model.setBooks(books, true);

    const QSize target(48, 64);
    const qreal dpr = 1.0;

    // Decode covers 1 and 2 asynchronously; wait until both are cached.
    QVERIFY(model.coverFor(0, target, dpr).isNull());
    QVERIFY(model.coverFor(1, target, dpr).isNull());
    QTRY_VERIFY_WITH_TIMEOUT(model.coverCacheCount() == 2, 3000);
    QVERIFY(!model.coverFor(0, target, dpr).isNull());
    QVERIFY(!model.coverFor(1, target, dpr).isNull());

    // Touch cover 1 so it becomes MRU, then decode cover 3: cover 2 must be
    // the LRU victim while covers 1 and 3 stay cached.
    QVERIFY(!model.coverFor(0, target, dpr).isNull());
    // Trigger cover 3's decode and wait for the result to actually land;
    // a bare coverCacheCount()==2 check is already true with covers 1+2.
    QVERIFY(model.coverFor(2, target, dpr).isNull());
    QTRY_VERIFY_WITH_TIMEOUT(!model.coverFor(2, target, dpr).isNull(), 3000);
    QCOMPARE(model.coverCacheCount(), 2);
    QVERIFY(!model.coverFor(0, target, dpr).isNull()); // 1: hit
    QVERIFY(!model.coverFor(2, target, dpr).isNull()); // 3: hit
    // Cover 2 was evicted: its old key is gone from the cache (a fresh request
    // would schedule a new decode rather than returning a cached pixmap).
    const int beforeEvictedCheck = model.coverCacheCount();
    QCOMPARE(beforeEvictedCheck, 2);

    // The mtime-based key survives a refresh with clearCoverCache=false: all
    // still-cached covers hit with zero I/O (count unchanged, no re-decode).
    const int before = model.coverCacheCount();
    model.setBooks(books, false);
    QCOMPARE(model.coverCacheCount(), before);
    QVERIFY(!model.coverFor(0, target, dpr).isNull());
    QVERIFY(!model.coverFor(2, target, dpr).isNull());
    QCOMPARE(model.coverCacheCount(), before);
}

void TestThemeAndLibraryPerf::testSearchDebounceCoalescesInput() {
    QVector<BookRecord> books;
    const QStringList titles = {QStringLiteral("alpha"), QStringLiteral("abracadabra"),
                                QStringLiteral("beta"), QStringLiteral("abc end")};
    for (int i = 0; i < titles.size(); ++i) {
        BookRecord b;
        b.calibreId = i + 1;
        b.title = titles.at(i);
        b.authors = QStringLiteral("author");
        books.append(b);
    }

    auto* view = new CalibreLibraryView();
    view->setSearchDebounceMs(120);
    view->setBooks(books);
    view->resize(640, 480);
    view->show();
    QVERIFY(QTest::qWaitForWindowExposed(view));

    auto* search = view->findChild<QLineEdit*>();
    QVERIFY(search != nullptr);

    // Burst of edits well inside the debounce window: only the final text must
    // take effect, and the intermediate states must never crash.
    search->setText(QStringLiteral("a"));
    QTest::qWait(20);
    search->setText(QStringLiteral("ab"));
    QTest::qWait(20);
    search->setText(QStringLiteral("abc"));

    // Let the debounce timer fire and the filtered gallery settle.
    QTRY_VERIFY_WITH_TIMEOUT(view->findChild<CalibreGalleryView*>()->model()->rowCount() == 1,
                             2000);
    QCOMPARE(view->findChild<CalibreGalleryView*>()->model()->data(
                 view->findChild<CalibreGalleryView*>()->model()->index(0, 0)).toString(),
             QStringLiteral("abc end"));

    // Empty search restores the full list.
    search->clear();
    QTRY_VERIFY_WITH_TIMEOUT(view->findChild<CalibreGalleryView*>()->model()->rowCount() == books.size(),
                             2000);

    view->hide();
    delete view;
    QVERIFY(true);
}

void TestThemeAndLibraryPerf::testPaletteContrast() {
    const auto luminance = [](const QColor& c) {
        const auto channel = [](int v) {
            const double s = v / 255.0;
            return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * channel(c.red()) + 0.7152 * channel(c.green()) +
               0.0722 * channel(c.blue());
    };
    const auto contrast = [&luminance](const QColor& a, const QColor& b) {
        const double la = luminance(a);
        const double lb = luminance(b);
        return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
    };
    const auto check = [&contrast](const QString& theme, const char* fgName, const QColor& fg,
                                   const char* bgName, const QColor& bg) {
        const double ratio = contrast(fg, bg);
        const QString msg = QStringLiteral("%1: %2 %3 on %4 %5 ratio %6 < 4.5")
                                .arg(theme, QLatin1String(fgName), fg.name(),
                                     QLatin1String(bgName), bg.name())
                                .arg(ratio, 0, 'f', 2);
        QVERIFY2(ratio >= 4.5, qPrintable(msg));
    };

    const ThemePalette palettes[] = {ThemePalette::dawn(), ThemePalette::dusk()};
    const QString names[] = {QStringLiteral("dawn"), QStringLiteral("dusk")};
    for (int i = 0; i < 2; ++i) {
        const ThemePalette& p = palettes[i];
        const struct {
            const char* name;
            QColor color;
        } texts[] = {{"textPrimary", p.textPrimary},
                     {"textSecondary", p.textSecondary},
                     {"textMuted", p.textMuted}};
        const struct {
            const char* name;
            QColor color;
        } surfaces[] = {{"bgCanvas", p.bgCanvas},
                        {"bgCard", p.bgCard},
                        {"bgInput", p.bgInput},
                        {"bgSidebar", p.bgSidebar}};
        for (const auto& t : texts) {
            for (const auto& s : surfaces) {
                check(names[i], t.name, t.color, s.name, s.color);
            }
        }
        check(names[i], "accentPrimary", p.accentPrimary, "accentSoft", p.accentSoft);
        check(names[i], "accentSage", p.accentSage, "accentSageSoft", p.accentSageSoft);
        check(names[i], "accentWarn", p.accentWarn, "accentWarnSoft", p.accentWarnSoft);
        check(names[i], "rose", p.rose, "roseSoft", p.roseSoft);
        check(names[i], "iris", p.iris, "irisSoft", p.irisSoft);
        check(names[i], "accentOnDanger", p.accentOnDanger, "accentDanger", p.accentDanger);
        check(names[i], "accentOnPrimary", p.accentOnPrimary, "accentPrimary",
              p.accentPrimary);
        check(names[i], "accentOnPrimary", p.accentOnPrimary, "accentPrimaryHover",
              p.accentPrimaryHover);
    }
}

void TestThemeAndLibraryPerf::testMangaSelectionAfterFilteringAndSubmit() {
    MangaSourcesView view;
    MangaSeriesGroup series;
    series.seriesName = QStringLiteral("Series");
    MangaVolumeItem first, second;
    first.sourcePath = QStringLiteral("first.cbz");
    first.imported = true;
    second.sourcePath = QStringLiteral("second.cbz");
    series.volumes = {first, second};
    view.setSeriesGroups({series});
    view.show();
    auto* table = view.findChild<QTableWidget*>();
    auto* filter = view.findChild<QCheckBox*>();
    GlowButton* convert = nullptr;
    for (auto* button : view.findChildren<GlowButton*>())
        if (button->text() == QStringLiteral("仅转换")) convert = button;
    QVERIFY(table && filter && convert);
    QCOMPARE(table->rowCount(), 2);
    table->item(0, 0)->setCheckState(Qt::Checked);
    table->item(1, 0)->setCheckState(Qt::Checked);
    filter->setChecked(true);
    QCOMPARE(table->rowCount(), 1);
    QVERIFY(convert->text().endsWith(QStringLiteral("(1)")));
    QVector<MangaVolumeItem> submitted;
    connect(&view, &MangaSourcesView::sendVolumesRequested, this,
            [&submitted](const auto& volumes, int, bool transfer) {
                QVERIFY(!transfer);
                submitted = volumes;
            });
    convert->click();
    QCOMPARE(submitted.size(), 1);
    QCOMPARE(submitted.first().sourcePath, second.sourcePath);
    QVERIFY(!convert->isEnabled());
    QCOMPARE(table->item(0, 0)->checkState(), Qt::Unchecked);
    filter->setChecked(false);
    QCOMPARE(table->item(0, 0)->checkState(), Qt::Checked);
    QCOMPARE(table->item(1, 0)->checkState(), Qt::Unchecked);
}

void TestThemeAndLibraryPerf::testGalleryAdaptiveLayout() {
    QVector<BookRecord> books;
    books.reserve(40);
    for (int i = 0; i < 40; ++i) {
        BookRecord b;
        b.calibreId = i + 1;
        b.title = QStringLiteral("Book %1").arg(i + 1);
        b.authors = QStringLiteral("Author");
        books.append(b);
    }

    CalibreLibraryView view;
    view.setBooks(books);
    auto* gallery = view.findChild<CalibreGalleryView*>();
    QVERIFY(gallery);
    view.resize(1035, 720);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QTRY_COMPARE(gallery->model()->rowCount(), 40);
    // Set the gallery width directly so toolbar minimums cannot mask narrow layouts.
    for (const int width : {979, 647, 456, 1284, 979}) {
        gallery->setFixedWidth(width);
        QCoreApplication::processEvents();
        QCOMPARE(gallery->width(), width);
        QVector<QRect> cards;
        int columns = 0;
        for (int i = 0; i < books.size(); ++i) {
            const QRect rc = gallery->visualRect(gallery->model()->index(i, 0));
            QVERIFY(!rc.isEmpty());
            for (const auto& other : cards) QVERIFY(!rc.intersects(other));
            if (cards.isEmpty() || rc.top() == cards.front().top()) ++columns;
            cards.append(rc);
        }
        const int gap = gallery->viewport()->width() - cards[columns - 1].right() - 1;
        QVERIFY2(gap >= 0 && gap <= 16,
                 qPrintable(QStringLiteral("width %1, right gap %2px").arg(width).arg(gap)));
        if (width == 979) QCOMPARE(columns, 5);
        if (width == 456) QCOMPARE(columns, 2);
    }
}

QTEST_MAIN(TestThemeAndLibraryPerf)
#include "test_theme_and_library_perf.moc"
