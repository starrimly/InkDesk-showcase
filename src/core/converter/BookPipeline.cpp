#include "core/converter/BookPipeline.h"
#include "core/converter/ZipArchive.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <algorithm>
#include <functional>

namespace inkdesk {

namespace {

// Hard wall-clock caps so a hung external tool can never wedge a worker thread forever.
constexpr int kCalibreTimeoutMs = 600000;
constexpr int kMetaToolTimeoutMs = 180000;
constexpr int kKillGraceMs = 3000;

QProcessEnvironment buildCalibreEnv() {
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
    return env;
}

enum class WaitOutcome {
    Finished,
    Cancelled,
    TimedOut
};

// Total-elapsed polling loop for external tools: never blocks longer than
// timeoutMs, kills the child on cancel/timeout, and reaps it before returning.
WaitOutcome waitForProcess(QProcess& proc,
                           QByteArray* capturedLog,
                           int timeoutMs,
                           const std::atomic<bool>& cancelled,
                           const std::function<void()>& onTick = {}) {
    QElapsedTimer timer;
    timer.start();
    while (proc.state() != QProcess::NotRunning) {
        if (cancelled.load()) {
            proc.kill();
            proc.waitForFinished(kKillGraceMs);
            return WaitOutcome::Cancelled;
        }
        const qint64 remaining = static_cast<qint64>(timeoutMs) - timer.elapsed();
        if (remaining <= 0) {
            proc.kill();
            proc.waitForFinished(kKillGraceMs);
            return WaitOutcome::TimedOut;
        }
        const int slice = static_cast<int>(std::min<qint64>(200, remaining));
        if (proc.waitForFinished(slice)) break;
        if (capturedLog) capturedLog->append(proc.readAllStandardOutput());
        if (onTick) onTick();
    }
    if (capturedLog) capturedLog->append(proc.readAllStandardOutput());
    return WaitOutcome::Finished;
}

bool processSucceeded(const QProcess& proc) {
    return proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
}

} // namespace

bool BookPipeline::detectVerticalEpub(const QString& epubPath) {
    if (!epubPath.endsWith(QStringLiteral(".epub"), Qt::CaseInsensitive)) return false;
    ZipArchive zip;
    if (!zip.openRead(epubPath)) return false;
    for (const QString& entry : zip.entries()) {
        const QString low = entry.toLower();
        if (low.endsWith(QStringLiteral(".opf")) || low.endsWith(QStringLiteral(".css"))) {
            const QByteArray content = zip.readFile(entry);
            if (content.contains("vertical-rl") || content.contains("page-progression-direction=\"rtl\"")) {
                return true;
            }
        }
    }
    return false;
}

bool BookPipeline::injectVerticalWritingMode(const QString& srcEpubPath,
                                             const QString& dstEpubPath,
                                             QString* errorOut) {
    ZipArchive reader;
    if (!reader.openRead(srcEpubPath)) {
        if (errorOut) *errorOut = QStringLiteral("无法读取源 EPUB：%1").arg(srcEpubPath);
        return false;
    }
    ZipArchive writer;
    if (!writer.openWrite(dstEpubPath)) {
        if (errorOut) *errorOut = QStringLiteral("无法写入竖排临时 EPUB：%1").arg(dstEpubPath);
        return false;
    }

    const QStringList entries = reader.entries();
    // Ensure mimetype is written uncompressed first if present
    if (entries.contains(QStringLiteral("mimetype"))) {
        writer.writeFile(QStringLiteral("mimetype"), reader.readFile(QStringLiteral("mimetype")), false);
    }

    for (const QString& entry : entries) {
        if (entry == QStringLiteral("mimetype")) continue;
        QByteArray data = reader.readFile(entry);
        if (entry.endsWith(QStringLiteral(".opf"), Qt::CaseInsensitive)) {
            QString opf = QString::fromUtf8(data);
            if (!opf.contains(QStringLiteral("primary-writing-mode"))) {
                static const QRegularExpression endMetaRe(QStringLiteral("</metadata>"),
                                                          QRegularExpression::CaseInsensitiveOption);
                opf.replace(endMetaRe,
                            QStringLiteral("<meta name=\"primary-writing-mode\" content=\"vertical-rl\"/></metadata>"));
                data = opf.toUtf8();
            }
        }
        writer.writeFile(entry, data, true);
    }
    writer.close();
    return QFileInfo::exists(dstEpubPath);
}

ConvertResult BookPipeline::convert(const ConvertRequest& req,
                                    const AppConfig& config,
                                    const ConvertProgressFn& onProgress,
                                    const std::atomic<bool>& cancelled) {
    ConvertResult res;
    auto report = [&](int pct, const QString& stage) {
        if (onProgress) onProgress(pct, stage);
    };

    const QString ext = QFileInfo(req.sourcePath).suffix().toLower();
    QDir().mkpath(config.cacheDir);
    QTemporaryDir tmpDir(QDir(config.cacheDir).filePath(QStringLiteral("bk_XXXXXX")));
    if (!tmpDir.isValid()) {
        res.error = QStringLiteral("无法创建临时工作目录");
        return res;
    }

    const QString azw3Tmp = tmpDir.filePath(QStringLiteral("out.azw3"));
    const QProcessEnvironment env = buildCalibreEnv();

    if (ext == QStringLiteral("azw3")) {
        report(35, QStringLiteral("复用 AZW3 正文"));
        if (!QFile::copy(req.sourcePath, azw3Tmp)) {
            res.error = QStringLiteral("复制 AZW3 失败");
            return res;
        }
    } else {
        if (!QFileInfo::exists(config.ebookConvertExe())) {
            res.error = QStringLiteral("未找到 Calibre ebook-convert.exe");
            return res;
        }

        QString inputPath = req.sourcePath;
        const bool needVertical = req.verticalLayout || (ext == QStringLiteral("epub") && detectVerticalEpub(req.sourcePath));
        if (needVertical && ext == QStringLiteral("epub")) {
            report(15, QStringLiteral("注入竖排 vertical-rl 元数据"));
            const QString vertEpub = tmpDir.filePath(QStringLiteral("vertical_in.epub"));
            if (!injectVerticalWritingMode(req.sourcePath, vertEpub, &res.error)) {
                return res;
            }
            inputPath = vertEpub;
            res.note = QStringLiteral("已注入竖排 vertical-rl");
        }

        report(28, QStringLiteral("Calibre 转换为精排 AZW3"));
        QStringList args = {
            inputPath,
            azw3Tmp,
            QStringLiteral("--output-profile"), QStringLiteral("ipad3"),
            QStringLiteral("--margin-top"), QStringLiteral("0"),
            QStringLiteral("--margin-bottom"), QStringLiteral("0"),
            QStringLiteral("--margin-left"), QStringLiteral("0"),
            QStringLiteral("--margin-right"), QStringLiteral("0"),
            QStringLiteral("--minimum-line-height"), QStringLiteral("0"),
            QStringLiteral("--change-justification"), QStringLiteral("original")
        };

        QProcess ec;
        ec.setProcessChannelMode(QProcess::MergedChannels);
        ec.setProcessEnvironment(env);
        ec.start(config.ebookConvertExe(), args);
        if (!ec.waitForStarted(10000)) {
            res.error = QStringLiteral("无法启动 ebook-convert.exe：%1").arg(ec.errorString());
            return res;
        }
        ec.closeWriteChannel();
        QByteArray ecLog;
        int tick = 28;
        const WaitOutcome outcome = waitForProcess(ec, &ecLog, kCalibreTimeoutMs, cancelled, [&]() {
            if (tick < 76) {
                tick += 2;
                report(tick, QStringLiteral("Calibre 正在重排与封装 AZW3..."));
            }
        });
        if (outcome == WaitOutcome::Cancelled) {
            res.error = QStringLiteral("任务已取消");
            return res;
        }
        if (outcome == WaitOutcome::TimedOut) {
            res.error = QStringLiteral("ebook-convert 执行超过 %1 秒，已终止").arg(kCalibreTimeoutMs / 1000);
            return res;
        }
        if (!processSucceeded(ec) || !QFileInfo::exists(azw3Tmp)) {
            const QString err = QString::fromUtf8(ecLog);
            if (ec.exitStatus() != QProcess::NormalExit) {
                res.error = QStringLiteral("ebook-convert 异常崩溃（CrashExit）：%1").arg(err.right(400));
            } else {
                res.error = QStringLiteral("ebook-convert 失败：%1").arg(err.right(400));
            }
            return res;
        }
    }

    report(82, QStringLiteral("写入规范元数据"));
    if (QFileInfo::exists(config.ebookMetaExe())) {
        QStringList emArgs = {azw3Tmp, QStringLiteral("--title"), req.title};
        if (!req.author.isEmpty()) emArgs << QStringLiteral("--authors") << req.author;
        if (!req.series.isEmpty()) emArgs << QStringLiteral("--series") << req.series;
        if (req.seriesIndex >= 0) emArgs << QStringLiteral("--index") << QString::number(req.seriesIndex);
        const QString tag = !req.tag.isEmpty()
                                ? req.tag
                                : (req.series.isEmpty() ? QStringLiteral("文字書") : QStringLiteral("輕小說"));
        emArgs << QStringLiteral("--tags") << tag;

        QProcess em;
        em.setProcessChannelMode(QProcess::MergedChannels);
        em.setProcessEnvironment(env);
        em.start(config.ebookMetaExe(), emArgs);
        if (em.waitForStarted(10000)) {
            em.closeWriteChannel();
            QByteArray emLog;
            const WaitOutcome emOutcome = waitForProcess(em, &emLog, kMetaToolTimeoutMs, cancelled);
            if (emOutcome == WaitOutcome::Cancelled) {
                res.error = QStringLiteral("任务已取消");
                return res;
            }
            if (emOutcome == WaitOutcome::TimedOut) {
                res.note = QStringLiteral("ebook-meta 超时已跳过元数据写入");
            } else if (!processSucceeded(em)) {
                res.note = QStringLiteral("ebook-meta 返回异常，已保留原元数据");
            }
        }
    }

    report(93, QStringLiteral("打入 PDOC 封面补丁并校验"));
    if (!ExthPatcher::patchPdoc(azw3Tmp, &res.error)) {
        return res;
    }
    const ExthInfo info = ExthPatcher::inspectFile(azw3Tmp);
    if (info.cdetype != QStringLiteral("PDOC")) {
        res.error = QStringLiteral("PDOC 校验未通过，当前 cdetype=%1").arg(info.cdetype);
        return res;
    }

    QFileInfo outFi(req.outputPath);
    QDir().mkpath(outFi.absolutePath());
    QFile::remove(req.outputPath);
    if (!QFile::rename(azw3Tmp, req.outputPath)) {
        if (!QFile::copy(azw3Tmp, req.outputPath)) {
            res.error = QStringLiteral("写入成品文件失败：%1").arg(req.outputPath);
            return res;
        }
    }

    res.ok = true;
    res.outputPath = req.outputPath;
    res.outputSizeBytes = QFileInfo(req.outputPath).size();
    res.exth = info;
    report(100, QStringLiteral("文字书转换与校验完成"));
    return res;
}

} // namespace inkdesk
