#pragma once

#include <QMutex>
#include <QObject>
#include <QThreadPool>

#include <atomic>
#include <functional>

namespace inkdesk {

// Dedicated FIFO write queue for every Calibre mutating operation
// (save metadata / add book / batch clean). Backed by a private
// QThreadPool with maxThreadCount == 1 so all tasks execute strictly
// serially — two calibredb.exe processes can never overlap and fight
// over the library's SQLite lock, and the GUI thread never blocks.
class CalibreWriteQueue : public QObject {
    Q_OBJECT
public:
    explicit CalibreWriteQueue(QObject* parent = nullptr);
    ~CalibreWriteQueue() override;

    // Queues a task for serial background execution. Must be called from
    // the queue's (GUI) thread; the task itself runs on the worker.
    // No-op once shutdown has begun.
    void enqueue(std::function<void()> task);

    // Number of tasks enqueued but not yet finished (GUI-thread bookkeeping).
    int pendingCount() const;
    // True while at least one task is enqueued or executing.
    bool isBusy() const;

signals:
    // Emitted on the queue's thread when busy <-> idle transitions.
    void busyChanged(bool busy);

private:
    void onTaskFinished();  // runs on this object's thread (queued)

    class Task;

    QThreadPool m_pool;
    std::atomic<int> m_pending{0};
    std::atomic<bool> m_busy{false};
    std::atomic<bool> m_shuttingDown{false};
};

} // namespace inkdesk
