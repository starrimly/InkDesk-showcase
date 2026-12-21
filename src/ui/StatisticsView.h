#pragma once

#include "core/library/LibraryStats.h"
#include <QPointer>
#include <QTimer>
#include <QWidget>

class QLabel;

namespace inkdesk {

class DistributionChart;
class TrendChart;
class LuminousProgressBar;

class StatisticsView : public QWidget {
    Q_OBJECT
public:
    explicit StatisticsView(JobQueueManager* queue, QWidget* parent = nullptr);
    void setBooks(const BookStats& books, const QString& error = {});
    void setManga(const MangaStats& manga, bool indexAvailable = true);
    void setStorage(const DeviceInfo& device, qint64 cacheBytes);

signals:
    void refreshRequested();
    void navigateToPage(int index);

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void updateQueue();
    void markUpdated();

    QPointer<JobQueueManager> m_queue;
    QTimer m_queueTimer;
    QTimer m_dateTimer;
    QLabel *m_updated, *m_bookSize, *m_mangaSize, *m_cacheSize, *m_device;
    DistributionChart* m_share;
    TrendChart* m_trend;
    QLabel *m_mangaTotal, *m_mangaPercent, *m_mangaDone, *m_mangaLeft;
    QLabel *m_queueState, *m_queuePercent;
    QVector<QLabel*> m_jobCounts;
    LuminousProgressBar *m_importBar, *m_jobBar;
    QString m_libraryError;
};

} // namespace inkdesk
