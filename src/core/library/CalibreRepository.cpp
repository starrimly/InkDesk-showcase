#include "core/library/CalibreRepository.h"
#include "core/library/MetadataCleaner.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <algorithm>

#ifdef Q_OS_WIN
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace inkdesk {

CalibreRepository::CalibreRepository(AppConfig config)
    : m_config(std::move(config)) {}

void CalibreRepository::setConfig(const AppConfig& config) {
    m_config = config;
}

bool CalibreRepository::isCalibreGuiRunning() {
#ifdef Q_OS_WIN
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    bool running = false;
    if (Process32FirstW(snap, &pe)) {
        do {
            const QString exe = QString::fromWCharArray(pe.szExeFile);
            if (exe.compare(QStringLiteral("calibre.exe"), Qt::CaseInsensitive) == 0) {
                running = true;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return running;
#else
    return false;
#endif
}

QVector<BookRecord> CalibreRepository::loadBooks(QString* errorOut) const {
    QVector<BookRecord> result;
    const QString dbPath = QDir(m_config.calibreLibraryPath).filePath(QStringLiteral("metadata.db"));
    if (!QFileInfo::exists(dbPath)) {
        if (errorOut) *errorOut = QStringLiteral("未找到 Calibre 数据库：%1").arg(dbPath);
        return result;
    }

    const QString connName = QStringLiteral("inkdesk_calibre_") + QUuid::createUuid().toString(QUuid::Id128);
    {
        // Scoped so the QSqlDatabase handle (and any QSqlQuery derived from it) is
        // destroyed before removeDatabase(connName), which otherwise warns
        // "connection is still in use".
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connName);
        db.setDatabaseName(dbPath);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (!db.open()) {
            if (errorOut) *errorOut = db.lastError().text();
        } else {
            // Load tags per book
            QHash<qint64, QStringList> tagsMap;
            {
                QSqlQuery q(db);
                if (q.exec(QStringLiteral(
                        "SELECT l.book, t.name FROM books_tags_link l JOIN tags t ON t.id = l.tag"))) {
                    while (q.next()) {
                        tagsMap[q.value(0).toLongLong()].append(q.value(1).toString());
                    }
                }
            }

            // Load authors per book
            QHash<qint64, QStringList> authorsMap;
            {
                QSqlQuery q(db);
                if (q.exec(QStringLiteral(
                        "SELECT l.book, a.name FROM books_authors_link l JOIN authors a ON a.id = l.author ORDER BY l.id"))) {
                    while (q.next()) {
                        authorsMap[q.value(0).toLongLong()].append(q.value(1).toString());
                    }
                }
            }

            // Load series per book
            QHash<qint64, QString> seriesMap;
            {
                QSqlQuery q(db);
                if (q.exec(QStringLiteral(
                        "SELECT l.book, s.name FROM books_series_link l JOIN series s ON s.id = l.series"))) {
                    while (q.next()) {
                        seriesMap.insert(q.value(0).toLongLong(), q.value(1).toString());
                    }
                }
            }

            // Load data files per book
            QHash<qint64, QVector<BookFormatFile>> filesMap;
            {
                QSqlQuery q(db);
                if (q.exec(QStringLiteral("SELECT book, format, name, uncompressed_size FROM data"))) {
                    while (q.next()) {
                        BookFormatFile f;
                        f.format = q.value(1).toString().toUpper();
                        f.filePath = q.value(2).toString(); // store base name first, resolve below
                        f.sizeBytes = q.value(3).toLongLong();
                        filesMap[q.value(0).toLongLong()].append(f);
                    }
                }
            }

            // Load books table
            {
                QSqlQuery q(db);
                if (!q.exec(QStringLiteral(
                        "SELECT id, title, series_index, path, has_cover, timestamp FROM books ORDER BY title COLLATE NOCASE"))) {
                    if (errorOut) *errorOut = q.lastError().text();
                } else {
                    const QDir libRoot(m_config.calibreLibraryPath);
                    while (q.next()) {
                        BookRecord b;
                        b.calibreId = q.value(0).toLongLong();
                        b.title = q.value(1).toString();
                        b.seriesIndex = q.value(2).toDouble();
                        b.relativeDir = q.value(3).toString();
                        const bool hasCover = q.value(4).toInt() != 0;
                        // Calibre stores fractional seconds and an offset. Keep the
                        // offset so late UTC additions land on the right local day.
                        QString stamp = q.value(5).toString().trimmed();
                        if (stamp.size() > 10 && stamp.at(10) == QLatin1Char(' '))
                            stamp[10] = QLatin1Char('T');
                        b.timestamp = QDateTime::fromString(stamp, Qt::ISODate);
                        b.authors = authorsMap.value(b.calibreId).join(QStringLiteral(" & "));
                        b.series = seriesMap.value(b.calibreId);
                        b.tags = tagsMap.value(b.calibreId);
                        b.verticalLayout = MetadataCleaner::isLikelyVerticalTitle(b.title, b.series);

                        const QDir bookDir(libRoot.filePath(b.relativeDir));
                        if (hasCover) {
                            const QString cp = bookDir.filePath(QStringLiteral("cover.jpg"));
                            if (QFileInfo::exists(cp)) b.coverPath = cp;
                        }

                        auto flist = filesMap.value(b.calibreId);
                        for (auto& f : flist) {
                            f.filePath = bookDir.filePath(f.filePath + QLatin1Char('.') + f.format.toLower());
                            if (f.sizeBytes <= 0 && QFileInfo::exists(f.filePath)) {
                                f.sizeBytes = QFileInfo(f.filePath).size();
                            }
                        }
                        b.formats = std::move(flist);
                        result.append(std::move(b));
                    }
                }
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connName);
    return result;
}

CalibreOpResult CalibreRepository::runCalibreDb(const QStringList& args) const {
    if (isCalibreGuiRunning()) {
        return {false, QStringLiteral("检测到 Calibre 主程序正在运行，为防止数据库锁冲突，请先关闭 Calibre 后再执行写入操作。"), -1};
    }
    const QString exe = m_config.calibredbExe();
    if (!QFileInfo::exists(exe)) {
        return {false, QStringLiteral("未找到 calibredb.exe：%1").arg(exe), -1};
    }

    QProcess proc;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString calTmp = QDir(AppConfig::dataRootDir()).filePath(QStringLiteral("calibre_cli_env"));
    QDir().mkpath(calTmp + QStringLiteral("/cfg"));
    QDir().mkpath(calTmp + QStringLiteral("/cache"));
    QDir().mkpath(calTmp + QStringLiteral("/tmp"));
    if (!env.contains(QStringLiteral("CALIBRE_CONFIG_DIRECTORY"))) {
        env.insert(QStringLiteral("CALIBRE_CONFIG_DIRECTORY"), calTmp + QStringLiteral("/cfg"));
    }
    if (!env.contains(QStringLiteral("CALIBRE_CACHE_DIRECTORY"))) {
        env.insert(QStringLiteral("CALIBRE_CACHE_DIRECTORY"), calTmp + QStringLiteral("/cache"));
    }
    env.insert(QStringLiteral("CALIBRE_TEMP_DIR"), calTmp + QStringLiteral("/tmp"));
    proc.setProcessEnvironment(env);

    QStringList fullArgs = {QStringLiteral("--with-library"), m_config.calibreLibraryPath};
    fullArgs.append(args);

    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.start(exe, fullArgs);
    if (!proc.waitForStarted(10000)) {
        return {false, QStringLiteral("无法启动 calibredb.exe：%1").arg(proc.errorString()), -1};
    }
    proc.closeWriteChannel();
    QByteArray outBuf;
    QElapsedTimer timer;
    timer.start();
    constexpr int kCalibredbTimeoutMs = 180000;
    constexpr int kKillGraceMs = 3000;
    while (proc.state() != QProcess::NotRunning) {
        if (timer.elapsed() >= kCalibredbTimeoutMs) {
            proc.kill();
            proc.waitForFinished(kKillGraceMs);
            outBuf.append(proc.readAllStandardOutput());
            return {false, QStringLiteral("calibredb 执行超时"), -1};
        }
        const qint64 remaining = kCalibredbTimeoutMs - timer.elapsed();
        const int slice = static_cast<int>(std::min<qint64>(200, std::max<qint64>(1, remaining)));
        if (proc.waitForFinished(slice)) break;
        outBuf.append(proc.readAllStandardOutput());
    }
    outBuf.append(proc.readAllStandardOutput());
    const QString out = QString::fromUtf8(outBuf);
    if (proc.exitStatus() != QProcess::NormalExit) {
        return {false, QStringLiteral("calibredb 异常崩溃（CrashExit）：%1").arg(out.trimmed()), -1};
    }
    if (proc.exitCode() != 0) {
        return {false, out.trimmed(), -1};
    }

    qint64 addedId = -1;
    static const QRegularExpression idRe(QStringLiteral(R"(Added book ids:\s*(\d+))"));
    if (const auto m = idRe.match(out); m.hasMatch()) {
        addedId = m.captured(1).toLongLong();
    }
    return {true, out.trimmed(), addedId};
}

CalibreOpResult CalibreRepository::addBook(const QString& filePath,
                                           const QString& title,
                                           const QString& authors,
                                           const QString& series,
                                           double seriesIndex,
                                           const QStringList& tags) const {
    QStringList args = {QStringLiteral("add"), QStringLiteral("--duplicates")};
    if (!title.isEmpty()) args << QStringLiteral("--title") << title;
    if (!authors.isEmpty()) args << QStringLiteral("--authors") << authors;
    if (!series.isEmpty()) args << QStringLiteral("--series") << series;
    if (seriesIndex >= 0.0) args << QStringLiteral("--series-index") << QString::number(seriesIndex);
    if (!tags.isEmpty()) args << QStringLiteral("--tags") << tags.join(QLatin1Char(','));
    args << filePath;
    return runCalibreDb(args);
}

CalibreOpResult CalibreRepository::updateMetadata(qint64 calibreId,
                                                  const QString& title,
                                                  const QString& authors,
                                                  const QString& series,
                                                  double seriesIndex,
                                                  const QStringList& tags) const {
    QStringList args = {QStringLiteral("set_metadata"), QString::number(calibreId)};
    args << QStringLiteral("-f") << QStringLiteral("title:%1").arg(title);
    args << QStringLiteral("-f") << QStringLiteral("authors:%1").arg(authors);
    args << QStringLiteral("-f") << QStringLiteral("series:%1").arg(series);
    if (!series.isEmpty() && seriesIndex >= 0.0) {
        args << QStringLiteral("-f") << QStringLiteral("series_index:%1").arg(seriesIndex);
    }
    args << QStringLiteral("-f") << QStringLiteral("tags:%1").arg(tags.join(QLatin1Char(',')));
    return runCalibreDb(args);
}

CalibreOpResult CalibreRepository::removeBooks(const QVector<qint64>& calibreIds) const {
    if (calibreIds.isEmpty()) return {true, {}, -1};
    QStringList ids;
    ids.reserve(calibreIds.size());
    for (qint64 id : calibreIds) ids.append(QString::number(id));
    return runCalibreDb({QStringLiteral("remove"), ids.join(QLatin1Char(','))});
}

} // namespace inkdesk
