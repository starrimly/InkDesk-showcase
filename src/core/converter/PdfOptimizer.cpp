#include "core/converter/PdfOptimizer.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <algorithm>

namespace inkdesk {

namespace {

constexpr int kPdfCropTimeoutMs = 180000;
constexpr int kKillGraceMs = 3000;

} // namespace

ConvertResult PdfOptimizer::process(const ConvertRequest& req,
                                    const AppConfig& config,
                                    const ConvertProgressFn& onProgress,
                                    const std::atomic<bool>& cancelled) {
    ConvertResult res;
    auto report = [&](int pct, const QString& stage) {
        if (onProgress) onProgress(pct, stage);
    };

    if (!QFileInfo::exists(req.sourcePath)) {
        res.error = QStringLiteral("源 PDF 文件不存在：%1").arg(req.sourcePath);
        return res;
    }

    QFileInfo outFi(req.outputPath);
    QDir().mkpath(outFi.absolutePath());
    QFile::remove(req.outputPath);

    if (req.pdfMode == PdfImportMode::VectorCrop) {
        const QString script = AppConfig::resolvePdfCropScript();
        if (!script.isEmpty()) {
            report(25, QStringLiteral("执行无损矢量切白边 (CropBox)"));
            QProcess py;
            py.setProcessChannelMode(QProcess::MergedChannels);
            py.start(config.pythonExe.isEmpty() ? QStringLiteral("python") : config.pythonExe,
                     {script, req.sourcePath, req.outputPath});
            QByteArray pyLog;
            QElapsedTimer pyTimer;
            if (py.waitForStarted(10000)) {
                pyTimer.start();
                py.closeWriteChannel();
                int pct = 25;
                while (py.state() != QProcess::NotRunning) {
                    if (cancelled.load()) {
                        py.kill();
                        py.waitForFinished(kKillGraceMs); // reap before the QProcess leaves scope
                        QFile::remove(req.outputPath);
                        res.error = QStringLiteral("任务已取消");
                        return res;
                    }
                    if (pyTimer.elapsed() >= kPdfCropTimeoutMs) {
                        py.kill();
                        py.waitForFinished(kKillGraceMs);
                        break;
                    }
                    const qint64 remaining = kPdfCropTimeoutMs - pyTimer.elapsed();
                    const int slice = static_cast<int>(std::min<qint64>(200, std::max<qint64>(1, remaining)));
                    if (py.waitForFinished(slice)) break;
                    pyLog.append(py.readAllStandardOutput());
                    if (pct < 85) {
                        pct += 5;
                        report(pct, QStringLiteral("检测页面墨迹包围盒并重设 CropBox..."));
                    }
                }
                if (py.state() != QProcess::NotRunning) {
                    py.kill();
                    py.waitForFinished(kKillGraceMs);
                }
                pyLog.append(py.readAllStandardOutput());
            }
            const bool pyOk = py.exitStatus() == QProcess::NormalExit && py.exitCode() == 0;
            if (pyOk && QFileInfo::exists(req.outputPath) && QFileInfo(req.outputPath).size() > 1024) {
                res.ok = true;
                res.outputPath = req.outputPath;
                res.outputSizeBytes = QFileInfo(req.outputPath).size();
                res.note = QStringLiteral("已完成无损矢量切白边 (%1)")
                               .arg(QString::fromUtf8(pyLog).trimmed());
                report(100, QStringLiteral("PDF 切白边完成"));
                return res;
            }
            // Fallback gracefully for encrypted PDF or missing PyMuPDF
            QFile::remove(req.outputPath);
            res.note = QStringLiteral("矢量切边未适用（可能加密或缺少 PyMuPDF），已安全降级为原样直传");
        }
    }

    report(60, QStringLiteral("原样直传准备中"));
    if (!QFile::copy(req.sourcePath, req.outputPath)) {
        res.error = QStringLiteral("复制 PDF 失败：%1").arg(req.outputPath);
        return res;
    }

    res.ok = true;
    res.outputPath = req.outputPath;
    res.outputSizeBytes = QFileInfo(req.outputPath).size();
    if (res.note.isEmpty()) res.note = QStringLiteral("原样保留矢量 PDF");
    report(100, QStringLiteral("PDF 就绪"));
    return res;
}

} // namespace inkdesk
