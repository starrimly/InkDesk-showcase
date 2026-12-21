#pragma once

#include "core/AppConfig.h"
#include "core/converter/MangaPipeline.h"
#include "core/device/IKindleTransport.h"
#include "core/library/ImportIndex.h"

#include <QDateTime>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QThreadPool>
#include <QVector>
#include <atomic>
#include <memory>

namespace inkdesk {

enum class JobRoute {
    MangaFixedLayout,
    BookReflowable,
    PdfDocument,
    FontDeploy
};

enum class JobStatus {
    Queued,
    Converting,
    ReadyToTransfer,
    Transferring,
    Completed,
    SpaceSkipped,
    Failed,
    Cancelled
};

struct JobItem {
    QString id;
    QString title;
    QString sourcePath;
    QString sourceKey; // key for ImportIndex
    QString outputFileName;
    QString cachedOutputPath;
    JobRoute route = JobRoute::BookReflowable;
    ConvertRequest convertReq;
    bool transferToKindle = true;

    JobStatus status = JobStatus::Queued;
    int progress = 0; // 0..100
    QString stageText;
    QString detailNote;
    QString errorText;
    qint64 outputBytes = 0;
    double speedMBps = 0.0;
    QDateTime createdAt;
    QDateTime updatedAt;
};

class JobQueueManager : public QObject {
    Q_OBJECT
public:
    explicit JobQueueManager(const AppConfig& config,
                             ImportIndex* importIndex,
                             QObject* parent = nullptr);
    ~JobQueueManager() override;

    void updateConfig(const AppConfig& config);
    QString enqueueJob(JobItem item);
    void enqueueBatch(const QVector<JobItem>& items);

    void setPaused(bool paused);
    bool isPaused() const { return m_paused.load(); }
    void cancelJob(const QString& jobId);
    void retryJob(const QString& jobId);
    int retryAllFailed();
    int retryReadyTransfers();
    void clearCompleted();

    QVector<JobItem> snapshot() const;
    int activeCount() const;
    qint64 cacheSizeBytes() const;
    static qint64 cacheSizeBytes(const QString& cacheDir);
    bool purgeCache();

signals:
    void pausedChanged(bool paused);
    void cacheChanged();
    void jobAdded(const JobItem& item);
    void jobUpdated(const JobItem& item);
    void queueStatsChanged(int active, int completed, int failed);
    void logMessage(const QString& line);

private:
    void scheduleNext();
    void runConvertWorker(const QString& jobId);
    void runTransferWorker(const QString& jobId);
    void enforceCachePolicy(const QString& justTransferredFile);
    void emitStats();

    mutable QMutex m_mutex;
    QThreadPool m_pool; // owned by this manager so shutdown can wait unbounded
    AppConfig m_config;
    ImportIndex* m_importIndex = nullptr;
    QVector<JobItem> m_jobs;
    QHash<QString, std::shared_ptr<std::atomic<bool>>> m_cancelFlags;

    std::atomic<bool> m_paused{false};
    std::atomic<bool> m_shuttingDown{false};
    int m_runningConverts = 0;
    bool m_transferRunning = false;
};

} // namespace inkdesk
