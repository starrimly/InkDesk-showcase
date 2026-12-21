#include "core/library/KindleClippingsParser.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStringConverter>
#include <QTextStream>

namespace inkdesk {

namespace {

// Strip BOM / NUL / zero-width and NBSP noise, normalize line endings.
QString normalizeRaw(const QString& raw) {
    QString out;
    out.reserve(raw.size());
    for (const QChar ch : raw) {
        const ushort u = ch.unicode();
        if (u == 0x0000 || u == 0xFEFF || u == 0x200B || u == 0x200E ||
            u == 0x200F || u == 0x2060) {
            continue;
        }
        if (u == 0x00A0) {
            out += QLatin1Char(' ');
            continue;
        }
        out += ch;
    }
    out.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    out.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    return out;
}

// Split title line of the form "Book (Author)" with ASCII or full-width parens.
void splitTitleAuthor(const QString& line, QString& title, QString& author) {
    static const QRegularExpression re(
        QStringLiteral("^(.*?)[ \\t]*[（(]([^（()）]*)[)）][ \\t]*$"));
    const auto m = re.match(line.trimmed());
    if (m.hasMatch()) {
        title = m.captured(1).trimmed();
        author = m.captured(2).trimmed();
        return;
    }
    title = line.trimmed();
    author.clear();
}

bool looksLikeBookmark(const QString& metaLine) {
    return metaLine.contains(QStringLiteral("书签"), Qt::CaseInsensitive) ||
           metaLine.contains(QStringLiteral("Bookmark"), Qt::CaseInsensitive);
}

bool hasLocationInfo(const QString& metaLine) {
    static const QRegularExpression re(
        QStringLiteral("位置|location|loc\\.|第.*页|page"),
        QRegularExpression::CaseInsensitiveOption);
    return re.match(metaLine).hasMatch();
}

bool hasTimeInfo(const QString& metaLine) {
    return metaLine.contains(QStringLiteral("添加于"), Qt::CaseInsensitive) ||
           metaLine.contains(QStringLiteral("added"), Qt::CaseInsensitive);
}

bool isNoteLine(const QString& metaLine) {
    return metaLine.contains(QStringLiteral("笔记")) ||
           metaLine.contains(QStringLiteral("Note"), Qt::CaseInsensitive);
}

QString extractAfterKeyword(const QString& metaLine, const QString& keyword) {
    const int idx = metaLine.indexOf(keyword, 0, Qt::CaseInsensitive);
    if (idx < 0) return {};
    return metaLine.mid(idx + keyword.length()).trimmed();
}

// Extract a "位置 123-456" / "Location 345-346" / "第 3 页" style label from metadata.
QString extractLocationLabel(const QString& metaLine) {
    static const QRegularExpression locRe(
        QStringLiteral("((?:位置|Location|Loc\\.|Loc)\\s*#?\\s*[0-9]+(?:\\s*[-~–]\\s*[0-9]+)?)"),
        QRegularExpression::CaseInsensitiveOption);
    if (const auto m = locRe.match(metaLine); m.hasMatch()) {
        return m.captured(1).trimmed();
    }
    static const QRegularExpression pageRe(
        QStringLiteral("(第\\s*[0-9]+\\s*页|page\\s*[0-9]+(?:\\s*[-~–]\\s*[0-9]+)?)"),
        QRegularExpression::CaseInsensitiveOption);
    if (const auto m = pageRe.match(metaLine); m.hasMatch()) {
        return m.captured(1).trimmed();
    }
    const int bar = metaLine.indexOf(QLatin1Char('|'));
    if (bar > 0) return metaLine.left(bar).trimmed();
    return {};
}

QString extractAddedAt(const QString& metaLine) {
    static const QRegularExpression re(
        QStringLiteral("(添加于\\s*.*|added\\s+on\\s*.*|added\\s*.*)$"),
        QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(metaLine.trimmed());
    if (m.hasMatch()) return m.captured(1).trimmed();
    const int bar = metaLine.lastIndexOf(QLatin1Char('|'));
    if (bar >= 0 && bar + 1 < metaLine.length()) return metaLine.mid(bar + 1).trimmed();
    return {};
}

bool isDelimiterLine(const QString& line) {
    const QString t = line.trimmed();
    if (t.size() < 5) return false;
    for (const QChar ch : t) {
        if (ch != QLatin1Char('=')) return false;
    }
    return true;
}

QString firstMetaLine(const QStringList& lines, int from) {
    for (int i = from; i < lines.size(); ++i) {
        const QString t = lines[i].trimmed();
        if (!t.isEmpty()) return t;
    }
    return {};
}

} // namespace

QString KindleClippingsParser::contentHash(const QString& content) {
    static const QRegularExpression ws(QStringLiteral("\\s+"));
    const QString folded = QString(content).replace(ws, QStringLiteral(" ")).trimmed();
    const QByteArray digest = QCryptographicHash::hash(
        folded.toUtf8(), QCryptographicHash::Sha256);
    return QString::fromLatin1(digest.toHex());
}

void KindleClippingsParser::deduplicate(QVector<KindleClipping>& items) {
    QSet<QString> seen;
    QVector<KindleClipping> unique;
    unique.reserve(items.size());
    for (const auto& item : items) {
        const QString hash = item.contentHash.isEmpty() ? contentHash(item.content) : item.contentHash;
        const QString key = item.bookTitle + QLatin1Char('|') + hash;
        if (!seen.contains(key)) {
            seen.insert(key);
            unique.append(item);
        }
    }
    items = std::move(unique);
}

QVector<KindleClipping> KindleClippingsParser::parseText(const QString& rawText) {
    QVector<KindleClipping> result;
    const QString text = normalizeRaw(rawText);
    if (text.trimmed().isEmpty()) return result;

    QStringList blocks;
    QStringList currentLines;
    for (const QString& line : text.split(QLatin1Char('\n'))) {
        if (isDelimiterLine(line)) {
            if (!currentLines.isEmpty()) {
                blocks.append(currentLines.join(QLatin1Char('\n')));
                currentLines.clear();
            }
        } else {
            currentLines.append(line);
        }
    }
    if (!currentLines.isEmpty()) {
        blocks.append(currentLines.join(QLatin1Char('\n')));
    }

    for (const QString& rawBlock : blocks) {
        const QString block = rawBlock.trimmed();
        if (block.isEmpty()) continue;
        const QStringList lines = block.split(QLatin1Char('\n'));
        if (lines.isEmpty()) continue;

        KindleClipping clip;
        splitTitleAuthor(lines.front(), clip.bookTitle, clip.author);

        const QString meta = firstMetaLine(lines, 1);
        if (meta.isEmpty() || !hasLocationInfo(meta) || !hasTimeInfo(meta)) {
            continue; // malformed fragment without a valid metadata line
        }
        if (looksLikeBookmark(meta)) continue;
        if (meta.contains(QStringLiteral("已删除"))) continue;

        clip.isNote = isNoteLine(meta);
        clip.locationLabel = extractLocationLabel(meta);
        clip.addedAt = extractAddedAt(meta);

        // Body: all lines after the metadata line.
        QString body;
        bool metaSeen = false;
        for (int i = 1; i < lines.size(); ++i) {
            const QString t = lines[i].trimmed();
            if (!metaSeen) {
                if (t.isEmpty()) continue;
                if (t == meta) {
                    metaSeen = true;
                    continue;
                }
                // Should not happen: treat as body start defensively.
                metaSeen = true;
                body = t;
                continue;
            }
            if (body.isEmpty() && t.isEmpty()) continue;
            if (!body.isEmpty()) body += QLatin1Char('\n');
            body += lines[i];
        }
        clip.content = body.trimmed();
        if (clip.content.isEmpty()) continue;
        clip.contentHash = contentHash(clip.content);
        if (!clip.isValid()) continue;
        result.append(std::move(clip));
    }

    deduplicate(result);
    return result;
}

QVector<KindleClipping> KindleClippingsParser::parseFile(const QString& filePath, QString* errorOut) {
    if (errorOut) errorOut->clear();
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QStringLiteral("无法读取文件：%1").arg(filePath);
        return {};
    }
    QTextStream in(&file);
    in.setEncoding(QStringConverter::Utf8);
    in.setAutoDetectUnicode(true);
    const QString raw = in.readAll();
    if (raw.trimmed().isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("文件内容为空：%1").arg(filePath);
        return {};
    }
    return parseText(raw);
}

QVector<ClippingsBookGroup> KindleClippingsParser::groupByBook(const QVector<KindleClipping>& items) {
    QVector<ClippingsBookGroup> groups;
    QHash<QString, int> indexByTitle;
    for (const auto& clip : items) {
        const QString key = clip.bookTitle;
        const auto it = indexByTitle.constFind(key);
        if (it != indexByTitle.constEnd()) {
            auto& g = groups[it.value()];
            if (g.author.isEmpty() && !clip.author.isEmpty()) g.author = clip.author;
            g.items.append(clip);
        } else {
            ClippingsBookGroup g;
            g.bookTitle = clip.bookTitle;
            g.author = clip.author;
            g.items.append(clip);
            indexByTitle.insert(key, groups.size());
            groups.append(std::move(g));
        }
    }
    return groups;
}

QString KindleClippingsParser::exportMarkdown(const QVector<ClippingsBookGroup>& groups,
                                              const QString& onlyBookTitle) {
    QString md = QStringLiteral("# Kindle 书摘整理\n\n");
    bool wroteAny = false;

    for (const auto& g : groups) {
        if (!onlyBookTitle.isEmpty() && g.bookTitle != onlyBookTitle) continue;
        if (g.items.isEmpty()) continue;
        wroteAny = true;
        md += QStringLiteral("## %1\n\n").arg(g.bookTitle);
        if (!g.author.isEmpty()) {
            md += QStringLiteral("作者：%1\n\n").arg(g.author);
        }
        for (const auto& clip : g.items) {
            const QString noteTag = clip.isNote ? QStringLiteral(" [笔记]") : QString();
            md += QStringLiteral("> %1%2\n").arg(clip.content, noteTag);
            QStringList metaBits;
            if (!clip.locationLabel.isEmpty()) metaBits << clip.locationLabel;
            if (!clip.addedAt.isEmpty()) metaBits << clip.addedAt;
            if (!metaBits.isEmpty()) {
                md += QStringLiteral("> \n> —— %1\n").arg(metaBits.join(QStringLiteral(" / ")));
            }
            md += QLatin1Char('\n');
        }
    }

    if (!wroteAny) md += QStringLiteral("（暂无书摘）\n");
    return md;
}

QStringList KindleClippingsParser::findMountedClippingsFiles() {
    QStringList found;
    const QFileInfoList drives = QDir::drives();
    for (const QFileInfo& drive : drives) {
        const QString candidate = drive.absolutePath() + QStringLiteral("/documents/My Clippings.txt");
        const QFileInfo fi(candidate);
        if (fi.exists() && fi.isFile()) {
            found << QDir::toNativeSeparators(fi.absoluteFilePath());
        }
    }
    return found;
}

} // namespace inkdesk
