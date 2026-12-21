#include "core/library/CalibreWriteQueue.h"

#include <QMetaObject>

namespace inkdesk {

// QRunnable wrapper. `owner` stays valid while a task is in flight: the
// queue's destructor blocks in waitForDone() before the object dies.
class CalibreWriteQueue::Task : public QRunnable {
public:
    Task(CalibreWriteQueue* owner, std::function<void()> fn)
        : m_owner(owner), m_fn(std::move(fn)) {}

    void run() override {
        if (m_owner->m_shuttingDown.load()) {
            notify();
            return;
        }
        if (m_fn) m_fn();
        notify();
    }

private:
    void notify() {
        // Marshal the bookkeeping back to the queue's thread; the busy
        // signal is never emitted from a worker.
        QMetaObject::invokeMethod(m_owner, [owner = m_owner]() {
            owner->onTaskFinished();
        }, Qt::QueuedConnection);
    }

    CalibreWriteQueue* m_owner = nullptr;
    std::function<void()> m_fn;
};

CalibreWriteQueue::CalibreWriteQueue(QObject* parent)
    : QObject(parent) {
    // One exclusive worker => strict FIFO, zero concurrent Calibre writes.
    m_pool.setMaxThreadCount(1);
    m_pool.setObjectName(QStringLiteral("InkDeskCalibreWritePool"));
}

CalibreWriteQueue::~CalibreWriteQueue() {
    m_shuttingDown.store(true);
    m_pool.waitForDone();
}

void CalibreWriteQueue::enqueue(std::function<void()> task) {
    if (m_shuttingDown.load() || !task) return;

    m_pending.fetch_add(1);
    if (!m_busy.exchange(true)) emit busyChanged(true);

    // QThreadPool hands same-priority runnables to its single worker in
    // submission order, guaranteeing FIFO execution.
    m_pool.start(new Task(this, std::move(task)));
}

int CalibreWriteQueue::pendingCount() const {
    return m_pending.load();
}

bool CalibreWriteQueue::isBusy() const {
    return m_pending.load() > 0 || m_busy.load();
}

void CalibreWriteQueue::onTaskFinished() {
    const int left = m_pending.fetch_sub(1) - 1;
    if (left <= 0 && m_busy.exchange(false)) emit busyChanged(false);
}

} // namespace inkdesk
