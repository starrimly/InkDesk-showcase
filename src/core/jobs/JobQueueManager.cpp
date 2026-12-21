#include "core/jobs/JobQueueManager.h"
#include "core/converter/BookPipeline.h"
#include "core/converter/MangaPipeline.h"
#include "core/converter/PdfOptimizer.h"
#include "core/device/ShellMtpTransport.h"
#include "core/device/WpdTransport.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QMutexLocker>
#include <QSet>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QUuid>
#include <algorithm>

namespace inkdesk {

namespace {

// The configured directory can contain personal files. Only a completed
// conversion with its own matching receipt belongs to InkDesk.
const QString receiptName = QStringLiteral(".inkdesk-output");

QString stagingRoot(const QString& base) {
    if (!QDir::isAbsolutePath(base) || QDir(base).isRoot()) return {};
    const QFileInfo stage(QDir(base).filePath(QStringLiteral("staging")));
    if (stage.isSymLink() || stage.isJunction()) return {};
    return stage.absoluteFilePath();
}

bool validLeaf(const QString& name) {
    return !name.isEmpty() && name != QStringLiteral(".") && name != QStringLiteral("..") &&
           name != receiptName && !name.contains(QLatin1Char(':')) &&
           QFileInfo(name).fileName() == name;
}

bool canResume(const JobItem& job) {
    if (!job.transferToKindle || job.cachedOutputPath.isEmpty()) return false;
    const QFileInfo file(job.cachedOutputPath);
    return file.isFile() && file.size() > 0 && (job.outputBytes <= 0 || file.size() == job.outputBytes);
}

QFileInfo managedFile(const QFileInfo& folder) {
    if (!folder.isDir() || folder.isSymLink() || folder.isJunction() ||
        !folder.fileName().startsWith(QStringLiteral("inkdesk-"))) return {};
    const QDir dir(folder.absoluteFilePath());
    QFile receipt(dir.filePath(receiptName));
    if (QFileInfo(receipt).isSymLink() || !receipt.open(QIODevice::ReadOnly) ||
        receipt.size() > 1024) return {};
    const QString leaf = QString::fromUtf8(receipt.readAll());
    if (!validLeaf(leaf)) return {};
    const QFileInfo file(dir.filePath(leaf));
    return file.isFile() && !file.isSymLink() ? file : QFileInfo();
}

QFileInfoList cachedFiles(const QString& base) {
    const QString root = stagingRoot(base);
    if (root.isEmpty()) return {};
    QFileInfoList files;
    const auto folders = QDir(root).entryInfoList({QStringLiteral("inkdesk-*")},
                                                   QDir::Dirs | QDir::NoSymLinks | QDir::NoDotAndDotDot);
    for (const auto& folder : folders) {
        const auto file = managedFile(folder);
        if (!file.filePath().isEmpty()) files.push_back(file);
    }
    return files;
}

bool removeCachedFile(const QFileInfo& file) {
    if (!QFile::remove(file.absoluteFilePath())) return false;
    QDir dir = file.absoluteDir();
    QFile::remove(dir.filePath(receiptName));
    dir.rmdir(dir.absolutePath()); // Only if empty. Never recurse into a user directory.
    return true;
}

} // namespace

JobQueueManager::JobQueueManager(const AppConfig& config,
                                 ImportIndex* importIndex,
                                 QObject* parent)
    : QObject(parent), m_config(config), m_importIndex(importIndex) {
    // One extra slot so the single transfer worker is never starved by conversions.
    m_pool.setMaxThreadCount(qBound(2, qBound(1, m_config.maxConvertWorkers, 6) + 1, 8));
}

JobQueueManager::~JobQueueManager() {
    m_shuttingDown.store(true);
    {
        QMutexLocker lock(&m_mutex);
        for (auto& flag : m_cancelFlags) {
            if (flag) flag->store(true);
        }
    }
    // Drop queued-but-not-started work, then wait without timeout for every
    // running worker so runConvertWorker / runTransferWorker can never touch
    // this object after destruction.
    m_pool.clear();
    m_pool.waitForDone();
}

void JobQueueManager::updateConfig(const AppConfig& config) {
    QMutexLocker lock(&m_mutex);
    m_config = config;
    m_pool.setMaxThreadCount(qBound(2, qBound(1, m_config.maxConvertWorkers, 6) + 1, 8));
}

QString JobQueueManager::enqueueJob(JobItem item) {
    if (item.id.isEmpty()) {
        item.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    item.createdAt = QDateTime::currentDateTime();
    item.updatedAt = item.createdAt;
    if (item.stageText.isEmpty()) {
        item.stageText = QStringLiteral("等待调度");
    }

    {
        QMutexLocker lock(&m_mutex);
        m_jobs.prepend(item);
        m_cancelFlags.insert(item.id, std::make_shared<std::atomic<bool>>(false));
    }
    emit jobAdded(item);
    emitStats();
    scheduleNext();
    return item.id;
}

void JobQueueManager::enqueueBatch(const QVector<JobItem>& items) {
    for (const auto& it : items) {
        enqueueJob(it);
    }
}

void JobQueueManager::setPaused(bool paused) {
    const bool changed = m_paused.exchange(paused) != paused;
    if (!paused) scheduleNext();
    if (changed) emit pausedChanged(paused);
}

void JobQueueManager::cancelJob(const QString& jobId) {
    JobItem updated;
    bool found = false;
    {
        QMutexLocker lock(&m_mutex);
        if (auto flag = m_cancelFlags.value(jobId)) {
            flag->store(true);
        }
        for (auto& j : m_jobs) {
            if (j.id == jobId) {
                if (j.status == JobStatus::Queued || j.status == JobStatus::ReadyToTransfer) {
                    j.status = JobStatus::Cancelled;
                    j.stageText = QStringLiteral("已取消");
                    j.updatedAt = QDateTime::currentDateTime();
                }
                updated = j;
                found = true;
                break;
            }
        }
    }
    if (found) {
        emit jobUpdated(updated);
        emitStats();
    }
}

void JobQueueManager::retryJob(const QString& jobId) {
    JobItem updated;
    bool found = false;
    {
        QMutexLocker lock(&m_mutex);
        for (auto& j : m_jobs) {
            if (j.id == jobId) {
                if (j.status != JobStatus::Failed && j.status != JobStatus::SpaceSkipped &&
                    j.status != JobStatus::Cancelled) return;
                m_cancelFlags.insert(jobId, std::make_shared<std::atomic<bool>>(false));
                j.errorText.clear();
                if (canResume(j)) {
                    j.status = JobStatus::ReadyToTransfer;
                    j.progress = 75;
                    j.stageText = QStringLiteral("复用缓存成品，等待传机");
                } else {
                    j.status = JobStatus::Queued;
                    j.progress = 0;
                    j.stageText = QStringLiteral("重新排队");
                }
                j.updatedAt = QDateTime::currentDateTime();
                updated = j;
                found = true;
                break;
            }
        }
    }
    if (found) {
        emit jobUpdated(updated);
        emitStats();
        scheduleNext();
    }
}

int JobQueueManager::retryReadyTransfers() {
    QVector<JobItem> changed;
    {
        QMutexLocker lock(&m_mutex);
        for (auto& j : m_jobs) {
            if ((j.status == JobStatus::SpaceSkipped || j.status == JobStatus::Failed) && canResume(j)) {
                m_cancelFlags.insert(j.id, std::make_shared<std::atomic<bool>>(false));
                j.status = JobStatus::ReadyToTransfer;
                j.errorText.clear();
                j.stageText = QStringLiteral("等待续传至 KPW6");
                j.updatedAt = QDateTime::currentDateTime();
                changed.append(j);
            }
        }
    }
    for (const auto& j : changed) emit jobUpdated(j);
    emitStats();
    scheduleNext();
    return changed.size();
}

int JobQueueManager::retryAllFailed() {
    QVector<JobItem> changed;
    {
        QMutexLocker lock(&m_mutex);
        for (auto& j : m_jobs) {
            if (j.status == JobStatus::Failed || j.status == JobStatus::SpaceSkipped ||
                j.status == JobStatus::Cancelled) {
                m_cancelFlags.insert(j.id, std::make_shared<std::atomic<bool>>(false));
                j.errorText.clear();
                if (canResume(j)) {
                    j.status = JobStatus::ReadyToTransfer;
                    j.progress = 75;
                    j.stageText = QStringLiteral("复用缓存成品，等待传机");
                } else {
                    j.status = JobStatus::Queued;
                    j.progress = 0;
                    j.stageText = QStringLiteral("重新排队");
                }
                j.updatedAt = QDateTime::currentDateTime();
                changed.append(j);
            }
        }
    }
    for (const auto& j : changed) emit jobUpdated(j);
    if (!changed.isEmpty()) {
        emitStats();
        scheduleNext();
    }
    return changed.size();
}

void JobQueueManager::clearCompleted() {
    {
        QMutexLocker lock(&m_mutex);
        m_jobs.erase(std::remove_if(m_jobs.begin(), m_jobs.end(), [this](const JobItem& j) {
                         if (j.status != JobStatus::Completed && j.status != JobStatus::Cancelled) return false;
                         m_cancelFlags.remove(j.id);
                         return true;
                     }),
                     m_jobs.end());
    }
    emitStats();
}

QVector<JobItem> JobQueueManager::snapshot() const {
    QMutexLocker lock(&m_mutex);
    return m_jobs;
}

int JobQueueManager::activeCount() const {
    QMutexLocker lock(&m_mutex);
    int c = 0;
    for (const auto& j : m_jobs) {
        if (j.status == JobStatus::Queued || j.status == JobStatus::Converting ||
            j.status == JobStatus::ReadyToTransfer || j.status == JobStatus::Transferring) {
            ++c;
        }
    }
    return c;
}

qint64 JobQueueManager::cacheSizeBytes() const {
    QString dir;
    {
        QMutexLocker lock(&m_mutex);
        dir = m_config.cacheDir;
    }
    return cacheSizeBytes(dir);
}

qint64 JobQueueManager::cacheSizeBytes(const QString& dir) {
    qint64 total = 0;
    for (const auto& file : cachedFiles(dir)) total += file.size();
    return total;
}

bool JobQueueManager::purgeCache() {
    if (activeCount() != 0) return false;
    QString dir;
    {
        QMutexLocker lock(&m_mutex);
        dir = m_config.cacheDir;
    }
    if (stagingRoot(dir).isEmpty()) return false;
    int removed = 0, failed = 0;
    for (const auto& file : cachedFiles(dir)) {
        if (removeCachedFile(file)) ++removed;
        else ++failed;
    }
    emit logMessage(QStringLiteral("缓存清理完成，已删除 %1 项，失败 %2 项").arg(removed).arg(failed));
    emit cacheChanged();
    return failed == 0;
}

void JobQueueManager::scheduleNext() {
    if (m_paused.load() || m_shuttingDown.load()) return;

    QStringList convertsToStart;
    QString transferToStart;

    {
        QMutexLocker lock(&m_mutex);
        const int maxWorkers = qBound(1, m_config.maxConvertWorkers, 6);

        // Scan from oldest (back) to newest (front) for FIFO execution
        for (int i = m_jobs.size() - 1; i >= 0; --i) {
            auto& j = m_jobs[i];
            if (j.status == JobStatus::Queued && m_runningConverts < maxWorkers) {
                if (j.route == JobRoute::FontDeploy) {
                    j.cachedOutputPath = j.sourcePath;
                    j.status = JobStatus::ReadyToTransfer;
                    j.stageText = QStringLiteral("等待部署字体");
                } else {
                    j.status = JobStatus::Converting;
                    j.stageText = QStringLiteral("准备转换");
                    ++m_runningConverts;
                    convertsToStart.append(j.id);
                }
            }
        }

        if (!m_transferRunning) {
            for (int i = m_jobs.size() - 1; i >= 0; --i) {
                auto& j = m_jobs[i];
                if (j.status == JobStatus::ReadyToTransfer) {
                    j.status = JobStatus::Transferring;
                    j.stageText = QStringLiteral("连接 KPW6 准备传输");
                    m_transferRunning = true;
                    transferToStart = j.id;
                    break;
                }
            }
        }
    }

    for (const QString& id : convertsToStart) {
        m_pool.start([this, id]() { runConvertWorker(id); });
    }
    if (!transferToStart.isEmpty()) {
        m_pool.start([this, transferToStart]() { runTransferWorker(transferToStart); });
    }
}

void JobQueueManager::runConvertWorker(const QString& jobId) {
    JobItem job;
    AppConfig cfg;
    std::shared_ptr<std::atomic<bool>> cancelFlag;
    {
        QMutexLocker lock(&m_mutex);
        cfg = m_config;
        cancelFlag = m_cancelFlags.value(jobId);
        for (const auto& j : m_jobs) {
            if (j.id == jobId) {
                job = j;
                break;
            }
        }
    }
    if (!cancelFlag) cancelFlag = std::make_shared<std::atomic<bool>>(false);

    // Shell MTP uses the local basename. Keep it, but isolate same-title jobs.
    ConvertRequest req = job.convertReq;
    std::unique_ptr<QTemporaryDir> output;
    if (req.outputPath.isEmpty()) {
        const QString root = stagingRoot(cfg.cacheDir);
        if (!root.isEmpty() && validLeaf(job.outputFileName) && QDir().mkpath(root)) {
            output = std::make_unique<QTemporaryDir>(QDir(root).filePath(QStringLiteral("inkdesk-XXXXXX")));
            if (output->isValid()) req.outputPath = output->filePath(job.outputFileName);
        }
    }

    auto onProg = [this, jobId](int pct, const QString& stage) {
        JobItem snap;
        {
            QMutexLocker lock(&m_mutex);
            for (auto& j : m_jobs) {
                if (j.id == jobId) {
                    j.progress = qBound(0, static_cast<int>(pct * 0.75), 75);
                    j.stageText = stage;
                    j.updatedAt = QDateTime::currentDateTime();
                    snap = j;
                    break;
                }
            }
        }
        QMetaObject::invokeMethod(this, [this, snap]() { emit jobUpdated(snap); }, Qt::QueuedConnection);
    };

    ConvertResult res;
    if (req.outputPath.isEmpty()) {
        res.error = QStringLiteral("无法创建缓存文件，请检查缓存目录和输出文件名");
    } else if (QFileInfo(req.sourcePath) == QFileInfo(req.outputPath)) {
        res.error = QStringLiteral("输出文件与原书相同，已停止转换");
    } else if (job.route == JobRoute::MangaFixedLayout) {
        res = MangaPipeline::convert(req, cfg, onProg, *cancelFlag);
    } else if (job.route == JobRoute::PdfDocument) {
        res = PdfOptimizer::process(req, cfg, onProg, *cancelFlag);
    } else {
        res = BookPipeline::convert(req, cfg, onProg, *cancelFlag);
    }

    if (output && res.ok && !cancelFlag->load()) {
        QFile receipt(output->filePath(receiptName));
        const QByteArray name = job.outputFileName.toUtf8();
        if (receipt.open(QIODevice::WriteOnly | QIODevice::NewOnly) &&
            receipt.write(name) == name.size() && receipt.flush()) {
            output->setAutoRemove(false);
        } else {
            res.ok = false;
            res.error = QStringLiteral("无法保存缓存记录，请检查磁盘空间");
        }
    }

    JobItem finalSnap;
    {
        QMutexLocker lock(&m_mutex);
        m_runningConverts = std::max(0, m_runningConverts - 1);
        for (auto& j : m_jobs) {
            if (j.id == jobId) {
                if (cancelFlag->load()) {
                    j.status = JobStatus::Cancelled;
                    j.stageText = QStringLiteral("已取消");
                } else if (res.ok) {
                    j.cachedOutputPath = res.outputPath;
                    j.outputBytes = res.outputSizeBytes;
                    j.detailNote = res.note;
                    if (j.transferToKindle) {
                        j.status = JobStatus::ReadyToTransfer;
                        j.progress = 75;
                        j.stageText = QStringLiteral("转换校验通过，等待传机");
                    } else {
                        j.status = JobStatus::Completed;
                        j.progress = 100;
                        j.stageText = QStringLiteral("仅转换完成（已保存缓存）");
                    }
                } else {
                    j.status = JobStatus::Failed;
                    j.errorText = res.error;
                    j.stageText = QStringLiteral("转换失败");
                }
                j.updatedAt = QDateTime::currentDateTime();
                finalSnap = j;
                break;
            }
        }
    }

    QMetaObject::invokeMethod(this, [this, finalSnap]() {
        emit jobUpdated(finalSnap);
        emit logMessage(QStringLiteral("[%1] %2%3")
                            .arg(finalSnap.title,
                                 finalSnap.stageText,
                                 finalSnap.errorText.isEmpty() ? QString() : (QStringLiteral(" — ") + finalSnap.errorText)));
        emitStats();
        scheduleNext();
    }, Qt::QueuedConnection);
}

void JobQueueManager::runTransferWorker(const QString& jobId) {
    JobItem job;
    AppConfig cfg;
    std::shared_ptr<std::atomic<bool>> cancelFlag;
    {
        QMutexLocker lock(&m_mutex);
        cfg = m_config;
        cancelFlag = m_cancelFlags.value(jobId);
        for (const auto& j : m_jobs) {
            if (j.id == jobId) {
                job = j;
                break;
            }
        }
    }
    if (!cancelFlag) cancelFlag = std::make_shared<std::atomic<bool>>(false);

    WpdTransport wpd;
    ShellMtpTransport shellFallback;
    DeviceInfo dev = wpd.probeDevice();
    IKindleTransport* transport = &wpd;
    if (!dev.connected) {
        DeviceInfo fb = shellFallback.probeDevice();
        if (fb.connected) {
            dev = fb;
            transport = &shellFallback;
        }
    }

    const qint64 fileSize = QFileInfo(job.cachedOutputPath).size();
    bool ok = false;
    bool spaceSkip = false;
    QString err;

    if (!canResume(job)) {
        err = QStringLiteral("待传文件已丢失或大小已变化，请重试");
    } else if (!dev.connected) {
        err = QStringLiteral("未检测到 KPW6（连接解锁后点击「续传」即可）");
    } else if (dev.freeBytes > 0 && fileSize > 0 && dev.freeBytes < (fileSize + cfg.reserveDeviceBytes)) {
        spaceSkip = true;
        err = QStringLiteral("设备剩余空间不足（剩余 %1 GB，需保留 1.5 GB 索引安全空间）")
                  .arg(dev.freeBytes / 1073741824.0, 0, 'f', 2);
    } else {
        QElapsedTimer timer;
        timer.start();
        const TargetFolder targetFolder =
            (job.route == JobRoute::FontDeploy) ? TargetFolder::Fonts : TargetFolder::Documents;
        ok = transport->uploadFile(
            job.cachedOutputPath,
            job.outputFileName,
            targetFolder,
            [&](qint64 sent, qint64 total) {
                const double sec = std::max(0.05, timer.elapsed() / 1000.0);
                const double mbps = (sent / 1048576.0) / sec;
                const int pct = 75 + static_cast<int>(25.0 * sent / std::max<qint64>(1, total));
                JobItem snap;
                {
                    QMutexLocker lock(&m_mutex);
                    for (auto& j : m_jobs) {
                        if (j.id == jobId) {
                            j.progress = qBound(75, pct, 99);
                            j.speedMBps = mbps;
                            j.stageText = QStringLiteral("[6/6 WPD 传机] WPD 传书中 (%1 MB/s)").arg(mbps, 0, 'f', 1);
                            j.updatedAt = QDateTime::currentDateTime();
                            snap = j;
                            break;
                        }
                    }
                }
                QMetaObject::invokeMethod(this, [this, snap]() { emit jobUpdated(snap); }, Qt::QueuedConnection);
            },
            *cancelFlag,
            &err);
    }

    if (ok) {
        if (m_importIndex && job.route != JobRoute::FontDeploy) {
            m_importIndex->markImported(job.sourceKey.isEmpty() ? job.sourcePath : job.sourceKey,
                                        job.outputFileName,
                                        fileSize);
            if (!m_importIndex->save()) emit logMessage(QStringLiteral("传输成功，但导入记录未能保存"));
        }
        if (job.route != JobRoute::FontDeploy) {
            enforceCachePolicy(job.cachedOutputPath);
        }
    }

    JobItem finalSnap;
    {
        QMutexLocker lock(&m_mutex);
        m_transferRunning = false;
        for (auto& j : m_jobs) {
            if (j.id == jobId) {
                if (!ok && cancelFlag->load()) {
                    j.status = JobStatus::Cancelled;
                    j.stageText = QStringLiteral("已取消");
                } else if (ok) {
                    j.status = JobStatus::Completed;
                    j.progress = 100;
                    j.stageText = (j.route == JobRoute::FontDeploy)
                                      ? QStringLiteral("字体已部署至 KPW6")
                                      : QStringLiteral("已导入 KPW6（缓存已按策略处理）");
                    j.outputBytes = fileSize;
                } else if (spaceSkip) {
                    j.status = JobStatus::SpaceSkipped;
                    j.stageText = QStringLiteral("空间预警跳过");
                    j.errorText = err;
                } else {
                    j.status = JobStatus::Failed;
                    j.stageText = QStringLiteral("传输未完成");
                    j.errorText = err;
                }
                j.updatedAt = QDateTime::currentDateTime();
                finalSnap = j;
                break;
            }
        }
    }

    QMetaObject::invokeMethod(this, [this, finalSnap]() {
        emit jobUpdated(finalSnap);
        emit logMessage(QStringLiteral("[%1] %2%3")
                            .arg(finalSnap.title,
                                 finalSnap.stageText,
                                 finalSnap.errorText.isEmpty() ? QString() : (QStringLiteral(" — ") + finalSnap.errorText)));
        emitStats();
        scheduleNext();
    }, Qt::QueuedConnection);
}

void JobQueueManager::enforceCachePolicy(const QString& justTransferredFile) {
    AppConfig cfg;
    {
        QMutexLocker lock(&m_mutex);
        cfg = m_config;
    }
    const QString root = stagingRoot(cfg.cacheDir);
    if (root.isEmpty()) return;
    if (cfg.cachePolicy == CachePolicy::AutoCleanAfterTransfer) {
        const QFileInfo file(justTransferredFile);
        const QFileInfo folder(file.absolutePath());
        if (folder.absoluteDir() == QDir(root) && managedFile(folder) == file) {
            removeCachedFile(file);
        }
        return;
    }

    const qint64 limit = (cfg.cachePolicy == CachePolicy::KeepLru2GB)
                             ? (2LL * 1024 * 1024 * 1024)
                             : (5LL * 1024 * 1024 * 1024);
    auto files = cachedFiles(cfg.cacheDir);
    qint64 total = 0;
    for (const auto& fi : files) total += fi.size();
    if (total <= limit) return;

    // Take the snapshot *after* enumeration. A converter may publish its
    // receipt before its final status, so defer eviction while one is busy.
    QSet<QString> reserved;
    {
        QMutexLocker lock(&m_mutex);
        if (m_runningConverts > 0) return;
        for (const auto& job : m_jobs) {
            if (job.status != JobStatus::Completed && !job.cachedOutputPath.isEmpty() &&
                job.cachedOutputPath != justTransferredFile)
                reserved.insert(job.cachedOutputPath);
        }
    }
    std::sort(files.begin(), files.end(), [](const QFileInfo& a, const QFileInfo& b) {
        return a.lastModified() < b.lastModified();
    });
    for (const auto& fi : files) {
        if (total <= limit) break;
        if (!reserved.contains(fi.absoluteFilePath()) && removeCachedFile(fi)) {
            total -= fi.size();
        }
    }
}

void JobQueueManager::emitStats() {
    int active = 0, completed = 0, failed = 0;
    {
        QMutexLocker lock(&m_mutex);
        for (const auto& j : m_jobs) {
            if (j.status == JobStatus::Completed) ++completed;
            else if (j.status == JobStatus::Failed || j.status == JobStatus::SpaceSkipped) ++failed;
            else if (j.status != JobStatus::Cancelled) ++active;
        }
    }
    emit queueStatsChanged(active, completed, failed);
}

} // namespace inkdesk
