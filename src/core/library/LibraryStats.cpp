#include "core/library/LibraryStats.h"
#include <algorithm>

namespace inkdesk {

BookStats BookStats::from(const QVector<BookRecord>& books) {
    BookStats result;
    result.total = books.size();
    for (const auto& book : books) {
        ++result.categories[book.primaryCategoryTag()];
        const auto format = book.primaryFormat().trimmed().toUpper();
        ++result.formats[format.isEmpty() ? QStringLiteral("未知") : format];
        for (const auto& file : book.formats) result.bytes += std::max<qint64>(0, file.sizeBytes);
        if (book.timestamp.isValid()) ++result.additions[book.timestamp.toLocalTime().date()];
    }
    return result;
}

QVector<int> BookStats::trend(Period period, QDate today) const {
    const bool weekly = period == Period::EightWeeks;
    const bool monthly = period == Period::TwelveMonths;
    QVector<int> bins(monthly ? 12 : weekly ? 8 : 7);
    const QDate start = monthly ? QDate(today.year(), today.month(), 1).addMonths(-11)
                        : weekly ? today.addDays(1 - today.dayOfWeek() - 49)
                                 : today.addDays(-6);
    for (auto it = additions.lowerBound(start); it != additions.end() && it.key() <= today; ++it) {
        const auto date = it.key();
        const int slot = monthly ? (date.year() - start.year()) * 12 + date.month() - start.month()
                                 : int(start.daysTo(date)) / (weekly ? 7 : 1);
        bins[slot] += it.value();
    }
    return bins;
}

MangaStats MangaStats::from(const QVector<MangaSeriesGroup>& groups) {
    MangaStats result;
    result.series = groups.size();
    for (const auto& group : groups) {
        const int count = group.volumes.size();
        result.volumes += count;
        result.imported += std::clamp(group.importedCount, 0, count);
        result.bytes += std::max<qint64>(0, group.totalSizeBytes);
    }
    return result;
}

QueueStats QueueStats::from(const QVector<JobItem>& jobs) {
    QueueStats result;
    qint64 progress = 0;
    for (const auto& job : jobs) {
        switch (job.status) {
        case JobStatus::Queued:
        case JobStatus::ReadyToTransfer:
            ++result.waiting;
            break;
        case JobStatus::Converting:
        case JobStatus::Transferring:
            ++result.running;
            progress += std::clamp(job.progress, 0, 100);
            break;
        case JobStatus::Completed: ++result.done; break;
        case JobStatus::Failed:
        case JobStatus::SpaceSkipped: ++result.failed; break;
        case JobStatus::Cancelled: ++result.cancelled; break;
        }
    }
    if (result.running) result.runningProgress = int(progress / result.running);
    return result;
}

} // namespace inkdesk
