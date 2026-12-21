#pragma once

#include "core/jobs/JobQueueManager.h"
#include <QMap>

namespace inkdesk {

enum class Period { SevenDays, EightWeeks, TwelveMonths };

struct BookStats {
    int total = 0;
    qint64 bytes = 0;
    QMap<QString, int> categories, formats;
    QMap<QDate, int> additions;

    static BookStats from(const QVector<BookRecord>& books);
    // Oldest first, including the current day, Monday-based week or month.
    QVector<int> trend(Period period, QDate today) const;
};

struct MangaStats {
    int series = 0, volumes = 0, imported = 0;
    qint64 bytes = 0;
    static MangaStats from(const QVector<MangaSeriesGroup>& groups);
};

struct QueueStats {
    int waiting = 0, running = 0, done = 0, failed = 0, cancelled = 0;
    int runningProgress = 0;
    static QueueStats from(const QVector<JobItem>& jobs);
};

} // namespace inkdesk
