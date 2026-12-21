#include "core/library/KindleClippingsParser.h"

#include <QFile>
#include <QStringConverter>
#include <QTemporaryDir>
#include <QTextStream>
#include <QtTest>

using namespace inkdesk;

static const char* kChineseSample =
    "书名甲（作者A）\n"
    "- 您在位置 123-124 的标注 | 添加于 2023年5月1日星期一 上午08:00:00\n"
    "\n"
    "被标注的第一段正文内容。\n"
    "==========\n"
    "书名甲（作者A）\n"
    "- 您在位置 130 的笔记 | 添加于 2023年5月2日\n"
    "\n"
    "这是我的读书笔记。\n"
    "==========\n"
    "书名甲（作者A）\n"
    "- 您在位置 123-124 的标注 | 添加于 2023年5月1日星期一 上午08:00:00\n"
    "\n"
    "被标注的第一段正文内容。\n"
    "==========\n"
    "书名乙 (作者B)\n"
    "- 您在位置 55 的书签 | 添加于 2023年5月3日\n"
    "\n"
    "书签不应被保留。\n"
    "==========\n"
    "书名乙 (作者B)\n"
    "- 您在位置 77 的标注 | 添加于 2023年5月4日\n"
    "\n"
    "\n"
    "==========\n"
    "残缺片段没有元数据\n"
    "只有一行正文。\n";

static const char* kEnglishSample =
    "Book Bee (Author Bee)\n"
    "- Your Highlight on page 12 | location 345-346 | Added on Tuesday, May 2, 2023 9:15:03 PM\n"
    "\n"
    "Highlighted english sentence.\n"
    "==========\n"
    "Book Bee (Author Bee)\n"
    "- Your Note on location 350 | Added on Wednesday, May 3, 2023\n"
    "\n"
    "Personal note in english.\n";

class TestClippingsParser : public QObject {
    Q_OBJECT
private slots:
    void testNormalizationAndBom() {
        QString dirty = QString::fromUtf8("\uFEFF\u200B\u2060\u200E")
                        + QString::fromUtf8(kChineseSample)
                              .replace(QStringLiteral("\n"), QStringLiteral("\r\n"))
                              .replace(QStringLiteral("第一段"), QStringLiteral("第\u00A0一\u00A0段"));
        const auto items = KindleClippingsParser::parseText(dirty);
        QCOMPARE(items.size(), 2);
        QCOMPARE(items[0].content, QStringLiteral("被标注的第 一 段正文内容。"));
        QVERIFY(items[0].isValid());
    }

    void testChineseHighlightsAndNote() {
        const auto items = KindleClippingsParser::parseText(QString::fromUtf8(kChineseSample));
        QCOMPARE(items.size(), 2);
        QCOMPARE(items[0].bookTitle, QStringLiteral("书名甲"));
        QCOMPARE(items[0].author, QStringLiteral("作者A"));
        QVERIFY(!items[0].isNote);
        QCOMPARE(items[0].content, QStringLiteral("被标注的第一段正文内容。"));
        QVERIFY(items[0].locationLabel.contains(QStringLiteral("位置")));
        QVERIFY(items[0].addedAt.contains(QStringLiteral("2023年5月1日")));
        QCOMPARE(items[1].isNote, true);
        QCOMPARE(items[1].content, QStringLiteral("这是我的读书笔记。"));
        // Bookmark and empty-body entries in the same sample are dropped.
    }

    void testEnglishHighlightAndNote() {
        const auto items = KindleClippingsParser::parseText(QString::fromUtf8(kEnglishSample));
        QCOMPARE(items.size(), 2);
        QCOMPARE(items[0].bookTitle, QStringLiteral("Book Bee"));
        QCOMPARE(items[0].author, QStringLiteral("Author Bee"));
        QVERIFY(!items[0].isNote);
        QCOMPARE(items[0].content, QStringLiteral("Highlighted english sentence."));
        QVERIFY(items[0].locationLabel.contains(QStringLiteral("345-346")));
        QVERIFY(items[0].addedAt.contains(QStringLiteral("Tuesday")));
        QVERIFY(items[1].isNote);
    }

    void testContentHashFoldsWhitespace() {
        const QString h1 = KindleClippingsParser::contentHash(QStringLiteral("hello   world"));
        const QString h2 = KindleClippingsParser::contentHash(QStringLiteral("hello\nworld"));
        QCOMPARE(h1, h2);
        QCOMPARE(h1.size(), 64);
        QVERIFY(!h1.contains(QStringLiteral("hello")));
    }

    void testDeduplicateKeepsFirstOrder() {
        QVector<KindleClipping> items;
        KindleClipping a;
        a.bookTitle = QStringLiteral("T");
        a.content = QStringLiteral("dup body");
        a.contentHash = KindleClippingsParser::contentHash(a.content);
        KindleClipping b = a;
        b.content = QStringLiteral("unique body");
        b.contentHash = KindleClippingsParser::contentHash(b.content);
        items << a << b << a;
        KindleClippingsParser::deduplicate(items);
        QCOMPARE(items.size(), 2);
        QCOMPARE(items[0].content, QStringLiteral("dup body"));
        QCOMPARE(items[1].content, QStringLiteral("unique body"));
    }

    void testMalformedFragmentsTolerated() {
        QString raw = QStringLiteral(
            "标题一（某人）\n"
            "完全没有元数据的一行\n"
            "\n"
            "正文。\n"
            "==========\n"
            "标题二（某人）\n"
            "- 只有位置没有时间 123\n"
            "\n"
            "正文二。\n"
            "==========\n"
            "已删除书籍（某人）\n"
            "- 您在位置 9 的标注 已删除 | 添加于 2023年1月1日\n"
            "\n"
            "已删除内容不应保留。\n");
        const auto items = KindleClippingsParser::parseText(raw);
        QCOMPARE(items.size(), 0);
    }

    void testGroupByBook() {
        const auto items = KindleClippingsParser::parseText(QString::fromUtf8(kChineseSample));
        const auto groups = KindleClippingsParser::groupByBook(items);
        QCOMPARE(groups.size(), 1);
        QCOMPARE(groups[0].bookTitle, QStringLiteral("书名甲"));
        QCOMPARE(groups[0].items.size(), 2);
    }

    void testExportMarkdown() {
        const auto items = KindleClippingsParser::parseText(
            QString::fromUtf8(kChineseSample) + QStringLiteral("==========\n") +
            QString::fromUtf8(kEnglishSample));
        const auto groups = KindleClippingsParser::groupByBook(items);
        const QString md = KindleClippingsParser::exportMarkdown(groups);
        QVERIFY(md.startsWith(QStringLiteral("# Kindle 书摘整理")));
        QVERIFY(md.contains(QStringLiteral("## 书名甲")));
        QVERIFY(md.contains(QStringLiteral("作者：作者A")));
        QVERIFY(md.contains(QStringLiteral("> 被标注的第一段正文内容。")));
        QVERIFY(md.contains(QStringLiteral("这是我的读书笔记。 [笔记]")));
        QVERIFY(md.contains(QStringLiteral("## Book Bee")));
        QVERIFY(!md.contains(QStringLiteral("书名乙")));

        const QString onlyOne = KindleClippingsParser::exportMarkdown(
            groups, QStringLiteral("Book Bee"));
        QVERIFY(onlyOne.contains(QStringLiteral("## Book Bee")));
        QVERIFY(!onlyOne.contains(QStringLiteral("## 书名甲")));
    }

    void testParseFile() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("My Clippings.txt"));
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            QTextStream out(&f);
            out.setEncoding(QStringConverter::Utf8);
            out.setGenerateByteOrderMark(true);
            out << QString::fromUtf8(kChineseSample);
        }
        QString err;
        const auto items = KindleClippingsParser::parseFile(path, &err);
        QVERIFY(err.isEmpty());
        QCOMPARE(items.size(), 2);
        QCOMPARE(items[0].bookTitle, QStringLiteral("书名甲"));

        QString missingErr;
        const auto none = KindleClippingsParser::parseFile(
            dir.filePath(QStringLiteral("no_such.txt")), &missingErr);
        QVERIFY(none.isEmpty());
        QVERIFY(!missingErr.isEmpty());
    }

    void testFindMountedClippingsFilesSafe() {
        const QStringList found = KindleClippingsParser::findMountedClippingsFiles();
        for (const QString& p : found) {
            QVERIFY(QFile::exists(p));
        }
    }
};

QTEST_MAIN(TestClippingsParser)
#include "test_clippings_parser.moc"
