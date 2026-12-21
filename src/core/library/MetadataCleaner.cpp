#include "core/library/MetadataCleaner.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

namespace inkdesk {

QString MetadataCleaner::sanitizeFileName(const QString& input) {
    QString s = input;
    s.replace(QRegularExpression(QStringLiteral(R"([\\/:*?"<>|])")), QStringLiteral("_"));
    s.replace(QRegularExpression(QStringLiteral(R"(\s+)")), QStringLiteral(" "));
    s = s.trimmed();
    while (s.endsWith(QLatin1Char('.'))) {
        s.chop(1);
    }
    return s;
}

QString MetadataCleaner::cleanBookTitle(const QString& rawTitle, QString* extractedAuthor) {
    QString s = rawTitle.trimmed();

    // Extract leading [Author] prefix such as "[暁 なつめ]为美好的世界献上祝福！01（台）"
    static const QRegularExpression leadingAuthorRe(QStringLiteral(R"(^\[([^\[\]\d]{1,30})\]\s*(.+)$)"));
    const QRegularExpressionMatch am = leadingAuthorRe.match(s);
    if (am.hasMatch()) {
        if (extractedAuthor && extractedAuthor->trimmed().isEmpty()) {
            *extractedAuthor = am.captured(1).trimmed();
        }
        s = am.captured(2).trimmed();
    }

    // Remove z-library / 1lib / z-lib watermarks
    static const QRegularExpression zlibRe1(QStringLiteral(R"(\s*\([^)]*(?:z-library|z-lib|1lib)[^)]*\))"),
                                            QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression zlibRe2(QStringLiteral(R"(\s*（[^）]*(?:z-library|z-lib|1lib)[^）]*）)"),
                                            QRegularExpression::CaseInsensitiveOption);
    s.remove(zlibRe1);
    s.remove(zlibRe2);

    // Remove trailing fan-translation tags like （台～天使） / （日翻） / （台~深夜） / (台版)
    static const QRegularExpression transTagRe(
        QStringLiteral(R"(\s*[（(]\s*(?:台版?|日翻|台[～~][^）)]+|轻国|天使|深夜)\s*[）)]\s*$)"));
    s.remove(transTagRe);

    // Remove bloated marketing copy in Chinese 【...】 if title before it is already meaningful
    static const QRegularExpression promoRe(QStringLiteral(R"(^(.{4,40}?)\s*【[^】]{20,}】.*$)"));
    const QRegularExpressionMatch pm = promoRe.match(s);
    if (pm.hasMatch()) {
        s = pm.captured(1).trimmed();
    }

    // Normalize whitespace & stray underscore separators
    s.replace(QRegularExpression(QStringLiteral(R"(\s{2,})")), QStringLiteral(" "));
    s = s.trimmed();
    return s;
}

static QString mapSeriesDisplayName(const QString& raw) {
    QString s = raw.trimmed();
    while (s.startsWith(QLatin1Char('[')) || s.startsWith(QLatin1Char(']'))) s.remove(0, 1);
    while (s.endsWith(QLatin1Char('[')) || s.endsWith(QLatin1Char(']'))) s.chop(1);
    s = s.trimmed();

    static const QHash<QString, QString> aliases = {
        {QStringLiteral("龍珠"), QStringLiteral("龍珠完全版")},
        {QStringLiteral("龙珠"), QStringLiteral("龍珠完全版")},
        {QStringLiteral("乱马"), QStringLiteral("亂馬")},
        {QStringLiteral("咒术回战"), QStringLiteral("咒術廻戰")},
        {QStringLiteral("GRANDBLUE碧藍之海"), QStringLiteral("GRAND BLUE 碧藍之海")},
        {QStringLiteral("相聚一刻(典藏版)"), QStringLiteral("相聚一刻")},
    };
    return aliases.value(s, s);
}

ParsedVolumeInfo MetadataCleaner::parseVolumeInfo(const QString& opfTitle,
                                                  const QString& fileName,
                                                  const QString& parentFolder) {
    ParsedVolumeInfo out;
    const QString title = opfTitle.trimmed();

    // Pattern 1: "系列 - 卷01" or "系列 - 卷 12.5"
    static const QRegularExpression reVol(QStringLiteral(R"(^(.*?)\s*[-–—]\s*[卷集]\s*([0-9]+(?:\.[0-9]+)?)\s*$)"));
    if (const auto m = reVol.match(title); m.hasMatch()) {
        out.series = mapSeriesDisplayName(m.captured(1));
        out.volumeIndex = static_cast<int>(m.captured(2).toDouble());
        out.isMangaPattern = true;
    }

    // Pattern 2: "系列 - 話107-110" or "系列 - 话 65"
    static const QRegularExpression reChap(QStringLiteral(R"(^(.*?)\s*[-–—]\s*[話话]\s*(\d+)(?:\s*[-–—]\s*(\d+))?\s*$)"));
    if (!out.isMangaPattern) {
        if (const auto m = reChap.match(title); m.hasMatch()) {
            out.series = mapSeriesDisplayName(m.captured(1));
            out.volumeIndex = m.captured(2).toInt();
            if (!m.captured(3).isEmpty()) {
                out.subRange = QStringLiteral("-%1").arg(m.captured(3).toInt(), 3, 10, QLatin1Char('0'));
            }
            out.isMangaPattern = true;
        }
    }

    // Pattern 3: Filename "[Kmoe][系列]卷01.epub" or "[系列]話05.epub"
    static const QRegularExpression reFileBracket(QStringLiteral(R"(\[([^\[\]]+)\]\s*[卷話话]\s*(\d+)(?:\s*[-–—]\s*(\d+))?)"));
    if (!out.isMangaPattern) {
        if (const auto m = reFileBracket.match(fileName); m.hasMatch()) {
            out.series = mapSeriesDisplayName(m.captured(1));
            out.volumeIndex = m.captured(2).toInt();
            if (!m.captured(3).isEmpty()) {
                out.subRange = QStringLiteral("-%1").arg(m.captured(3).toInt(), 3, 10, QLatin1Char('0'));
            }
            out.isMangaPattern = true;
        }
    }

    // Pattern 4: Parent folder + volume number in filename/title (e.g., "Vol.01", "卷05", "012")
    if (!out.isMangaPattern) {
        out.series = mapSeriesDisplayName(parentFolder);
        static const QRegularExpression reNum(QStringLiteral(R"((?:[卷話话]|Vol\.?\s*)(\d+)(?:\s*[-–—]\s*(\d+))?)"),
                                              QRegularExpression::CaseInsensitiveOption);
        auto m = reNum.match(title);
        if (!m.hasMatch()) m = reNum.match(fileName);
        if (m.hasMatch()) {
            out.volumeIndex = m.captured(1).toInt();
            if (!m.captured(2).isEmpty()) {
                out.subRange = QStringLiteral("-%1").arg(m.captured(2).toInt(), 3, 10, QLatin1Char('0'));
            }
            out.isMangaPattern = true;
        } else {
            static const QRegularExpression reTrailingNum(QStringLiteral(R"((\d{1,3})\s*(?:\.[^.]+)?$)"));
            if (const auto m2 = reTrailingNum.match(fileName); m2.hasMatch() && !out.series.isEmpty()) {
                out.volumeIndex = m2.captured(1).toInt();
            }
        }
    }

    if (!out.series.isEmpty() && out.volumeIndex >= 0) {
        const QString idxStr = QStringLiteral("%1%2")
                                   .arg(out.volumeIndex, 3, 10, QLatin1Char('0'))
                                   .arg(out.subRange);
        out.normalizedTitle = QStringLiteral("%1 %2").arg(out.series, idxStr);
    } else if (!title.isEmpty()) {
        out.normalizedTitle = cleanBookTitle(title);
    } else {
        QString base = fileName;
        const int dot = base.lastIndexOf(QLatin1Char('.'));
        if (dot > 0) base = base.left(dot);
        out.normalizedTitle = cleanBookTitle(base);
    }
    return out;
}

bool MetadataCleaner::isLikelyLightNovelSeries(const QString& series, const QString& title) {
    static const QStringList knownLnKeywords = {
        QStringLiteral("安达与岛村"),
        QStringLiteral("安達與島村"),
        QStringLiteral("狼与香辛料"),
        QStringLiteral("狼與辛香料"),
        QStringLiteral("果然我的青春恋爱喜剧搞错了"),
        QStringLiteral("為美好的世界獻上祝福"),
        QStringLiteral("为美好的世界献上祝福"),
        QStringLiteral("为好的世界献上祝福"),
        QStringLiteral("为美好的世界献上爆焰"),
        QStringLiteral("涼宮春日"),
        QStringLiteral("凉宫春日"),
        QStringLiteral("空之境界"),
        QStringLiteral("十二国记"),
        QStringLiteral("KONOSUBA"),
    };
    const QString hay = series + QLatin1Char(' ') + title;
    for (const QString& kw : knownLnKeywords) {
        if (hay.contains(kw, Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

bool MetadataCleaner::isLikelyVerticalTitle(const QString& title, const QString& series) {
    const QString hay = series + QLatin1Char(' ') + title;
    return hay.contains(QStringLiteral("涼宮春日")) || hay.contains(QStringLiteral("凉宫春日"));
}

QString MetadataCleaner::normalizeMainTag(const BookRecord& book) {
    if (isLikelyLightNovelSeries(book.series, book.title)) {
        return QStringLiteral("輕小說");
    }
    for (const QString& t : book.tags) {
        if (t.contains(QStringLiteral("學習")) || t.contains(QStringLiteral("学习"))) {
            return QStringLiteral("學習資料");
        }
    }
    const QString tLow = book.title.toLower();
    if (book.primaryFormat() == QStringLiteral("PDF") ||
        tLow.contains(QStringLiteral("linux")) ||
        tLow.contains(QStringLiteral("ros")) ||
        tLow.contains(QStringLiteral("高数")) ||
        tLow.contains(QStringLiteral("日语")) ||
        tLow.contains(QStringLiteral("日本语")) ||
        tLow.contains(QStringLiteral("心理学")) ||
        tLow.contains(QStringLiteral("摄影")) ||
        tLow.contains(QStringLiteral("word power"))) {
        return QStringLiteral("學習資料");
    }
    for (const QString& t : book.tags) {
        if (t == QStringLiteral("漫畫")) {
            return QStringLiteral("漫畫");
        }
        if (t == QStringLiteral("輕小說")) {
            return QStringLiteral("輕小說");
        }
    }
    return QStringLiteral("文字書");
}

AuditReport MetadataCleaner::auditLibrary(const QVector<BookRecord>& books) {
    AuditReport rep;
    rep.totalBooks = books.size();

    QHash<QString, qint64> seenNormalizedTitles;

    for (const BookRecord& b : books) {
        // 1. Mis-tagged light novels marked as 漫畫
        if (b.tags.contains(QStringLiteral("漫畫")) && isLikelyLightNovelSeries(b.series, b.title)) {
            rep.misTaggedLightNovels++;
            rep.issues.append({b.calibreId, QStringLiteral("mis_tagged_ln"), b.title,
                               QStringLiteral("轻小说误标为「漫畫」，建议改为「輕小說」")});
        }

        // 2. Broken / bracket series name (e.g. "[2421")
        if (b.series.startsWith(QLatin1Char('[')) || b.title.startsWith(QStringLiteral("[2421"))) {
            rep.brokenSeries++;
            rep.issues.append({b.calibreId, QStringLiteral("broken_series"), b.title,
                               QStringLiteral("系列或标题含乱码前缀，需从 EPUB 内部元数据修正")});
        }

        // 3. Dirty title
        const QString cleaned = cleanBookTitle(b.title);
        if (cleaned != b.title.trimmed()) {
            rep.dirtyTitles++;
            rep.issues.append({b.calibreId, QStringLiteral("dirty_title"), b.title,
                               QStringLiteral("建议清洗为：%1").arg(cleaned)});
        }

        // 4. Loose DOCX short stories
        if (b.primaryFormat().compare(QStringLiteral("DOCX"), Qt::CaseInsensitive) == 0) {
            rep.looseDocx++;
            rep.issues.append({b.calibreId, QStringLiteral("loose_docx"), b.title,
                               QStringLiteral("零散 DOCX 短篇，建议合并打包为规范 EPUB 短篇集")});
        }

        // 5. Possible duplicates (by cleaned title)
        const QString key = cleaned.toLower();
        if (!key.isEmpty()) {
            if (seenNormalizedTitles.contains(key)) {
                rep.possibleDuplicates++;
                rep.issues.append({b.calibreId, QStringLiteral("duplicate"), b.title,
                                   QStringLiteral("与书目 #%1 标题重复，建议保留精校版").arg(seenNormalizedTitles.value(key))});
            } else {
                seenNormalizedTitles.insert(key, b.calibreId);
            }
        }
    }

    return rep;
}

} // namespace inkdesk
