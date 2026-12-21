#include "ui/StatisticsView.h"

#include "theme/GlowWidgets.h"
#include "theme/ThemeManager.h"
#include <QButtonGroup>
#include <QGridLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>
#include <algorithm>
#include <numeric>

namespace inkdesk {

namespace {
QString sizeText(qint64 bytes) {
    if (!bytes) return QStringLiteral("0 MB");
    return QLocale::c().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

QLabel* label(const QString& text, int px, bool muted = false) {
    auto* out = new QLabel(text);
    out->setFont(ThemeManager::uiFont(px, muted ? QFont::Normal : QFont::DemiBold));
    out->setTextFormat(Qt::PlainText);
    if (muted) out->setProperty("tone", QStringLiteral("muted"));
    return out;
}

QButtonGroup* switches(QHBoxLayout* row, const QStringList& options, int selected) {
    auto* group = new QButtonGroup(row);
    for (int i = 0; i < options.size(); ++i) {
        auto* button = new GlowButton(options[i], GlowButton::Variant::Ghost);
        button->setFont(ThemeManager::uiFont(12));
        button->setFixedSize(60, 30);
        button->setCheckable(true);
        group->addButton(button, i);
        button->setChecked(i == selected);
        row->addWidget(button);
    }
    return group;
}
} // namespace

class DistributionChart final : public QWidget {
public:
    void setData(const BookStats& books) {
        m_books = books;
        setFormatMode(m_formats);
    }

    void setFormatMode(bool formats) {
        m_formats = formats;
        m_rows.clear();
        const auto& counts = formats ? m_books.formats : m_books.categories;
        for (auto i = counts.begin(); i != counts.end(); ++i)
            m_rows.append({i.key(), i.value()});
        std::sort(m_rows.begin(), m_rows.end(), [](const auto& a, const auto& b) {
            return a.second == b.second ? a.first < b.first : a.second > b.second;
        });
        QStringList details;
        for (const auto& row : std::as_const(m_rows))
            details << QStringLiteral("%1  %2 本").arg(row.first).arg(row.second);
        if (m_rows.size() > 5) {
            int other = 0;
            while (m_rows.size() > 4) other += m_rows.takeLast().second;
            m_rows.append({QStringLiteral("其他"), other});
        }
        setAccessibleName(details.join(QStringLiteral("，")));
        details.prepend(formats ? QStringLiteral("每本书只统计一种主格式") : QStringLiteral("按主库分类统计，每本书只计一次"));
        setToolTip(details.join(QLatin1Char('\n')));
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        const auto& p = ThemeManager::instance().palette();
        QPainter out(this);
        out.setRenderHint(QPainter::Antialiasing);
        const int diameter = std::min({width() * 44 / 100, height() - 8, 230});
        if (diameter < 40) return;
        const qreal stroke = diameter * 0.112;
        const QRectF ring(stroke / 2 + 2, (height() - diameter + stroke) / 2,
                          diameter - stroke, diameter - stroke);
        out.setPen(QPen(p.bgInput, stroke));
        out.drawEllipse(ring);
        const QColor tones[] = {p.accentPrimary, p.iris, p.accentSage, p.rose, p.accentWarn};
        const int total = m_books.total;
        const int rowH = std::min(43, height() / std::max(1, int(m_rows.size())));
        const int x = diameter + std::clamp(width() / 14, 13, 36);
        const int n = m_rows.size();
        int angle = 90 * 16;
        for (int i = 0; i < n && total; ++i) {
            const auto& [name, count] = m_rows[i];
            const auto color = ThemePalette::lerpColor(tones[i], p.bgCard, p.isDark() ? 0.09 : 0.16);
            const int span = qRound(5760.0 * count / total);
            const int gap = n > 1 ? std::min(34, span / 5) : 0;
            out.setPen(QPen(color, stroke, Qt::SolidLine, Qt::FlatCap));
            out.drawArc(ring, angle - gap / 2, gap - span);
            angle -= span;
            const int y = (height() - rowH * n) / 2 + i * rowH;
            out.setPen(Qt::NoPen);
            out.setBrush(color);
            out.drawEllipse(x, y + rowH / 2 - 5, 10, 10);
            out.setPen(p.textPrimary);
            out.setFont(ThemeManager::uiFont(13));
            const bool showPercent = width() - x >= 165;
            const int right = width() - (showPercent ? 62 : 2);
            const int room = right - x - 19 - out.fontMetrics().horizontalAdvance(QString::number(count)) - 6;
            out.drawText(QRect(x + 18, y, room, rowH), Qt::AlignVCenter,
                         out.fontMetrics().elidedText(name, Qt::ElideRight, room));
            out.setFont(ThemeManager::uiFont(13, QFont::DemiBold));
            out.drawText(QRect(x, y, right - x, rowH), Qt::AlignRight | Qt::AlignVCenter, QString::number(count));
            if (showPercent) {
                out.setPen(p.textMuted);
                out.setFont(ThemeManager::uiFont(12));
                out.drawText(QRect(right, y, 60, rowH), Qt::AlignRight | Qt::AlignVCenter,
                             QString::number(100.0 * count / total, 'f', 1) + QLatin1Char('%'));
            }
        }
        out.setFont(ThemeManager::displayFont(std::clamp(diameter / 6, 17, 32), QFont::DemiBold));
        out.setPen(p.textPrimary);
        out.drawText(ring.translated(0, -10), Qt::AlignCenter, QString::number(total));
        out.setFont(ThemeManager::uiFont(12));
        out.setPen(p.textMuted);
        out.drawText(ring.translated(0, 18), Qt::AlignCenter, QStringLiteral("藏书总数"));
        if (!total) out.drawText(QRect(x, 0, width() - x, height()), Qt::AlignCenter, QStringLiteral("暂无书目"));
    }
private:
    bool m_formats = false;
    BookStats m_books;
    QVector<QPair<QString, int>> m_rows;
};

class TrendChart final : public QWidget {
public:
    TrendChart() { setMouseTracking(true); }

    void setData(const BookStats& books) {
        m_books = books;
        setPeriod(m_period);
    }
    void setPeriod(Period period) {
        m_period = period;
        m_today = QDate::currentDate();
        m_bins = m_books.trend(period, m_today);
        m_hover = -1;
        m_total = std::accumulate(m_bins.begin(), m_bins.end(), 0);
        setAccessibleName(QStringLiteral("所选时段入库 %1 本").arg(m_total));
        update();
    }
    void checkDate() {
        if (m_today != QDate::currentDate()) setPeriod(m_period);
    }

protected:
    QDate start(int i) const {
        const int offset = i + 1 - m_bins.size();
        if (m_period == Period::TwelveMonths)
            return QDate(m_today.year(), m_today.month(), 1).addMonths(offset);
        if (m_period == Period::EightWeeks)
            return m_today.addDays(1 - m_today.dayOfWeek() + 7 * offset);
        return m_today.addDays(offset);
    }

    void mouseMoveEvent(QMouseEvent* e) override {
        if (m_bins.isEmpty()) return;
        const int i = std::clamp(int(e->position().x() * m_bins.size() / width()), 0, int(m_bins.size() - 1));
        if (m_hover == i) return;
        m_hover = i;
        const QDate last = i + 1 == m_bins.size() ? m_today : start(i + 1).addDays(-1);
        QString date = start(i).toString(QStringLiteral("yyyy/MM/dd"));
        if (last != start(i)) date += QStringLiteral(" – ") + last.toString(QStringLiteral("MM/dd"));
        QToolTip::showText(e->globalPosition().toPoint(), QStringLiteral("%1    %2 本").arg(date).arg(m_bins[i]), this);
        update();
    }
    void leaveEvent(QEvent*) override {
        m_hover = -1;
        QToolTip::hideText();
        update();
    }

    void paintEvent(QPaintEvent*) override {
        if (m_bins.isEmpty() || height() < 85) return;
        const auto& p = ThemeManager::instance().palette();
        QPainter out(this);
        out.setRenderHint(QPainter::Antialiasing);
        const auto peak = std::max(1, *std::max_element(m_bins.begin(), m_bins.end()));
        const int bottom = height() - 30;
        const int plotH = bottom - 58;
        const qreal step = qreal(width()) / m_bins.size();
        const qreal bar = std::min(34.0, step * 0.55);
        out.setFont(ThemeManager::uiFont(13));
        out.setPen(p.textSecondary);
        out.drawText(QRect(0, 0, width(), 23), Qt::AlignVCenter,
                     QStringLiteral("共入库 %1 本").arg(m_total));
        out.setPen(p.textMuted);
        out.setFont(ThemeManager::uiFont(11));
        out.drawText(QRect(0, 0, width(), 23), Qt::AlignRight | Qt::AlignVCenter,
                     start(0).toString(QStringLiteral("yyyy/MM/dd")) + QStringLiteral(" – ") +
                     m_today.toString(QStringLiteral("yyyy/MM/dd")));
        out.setPen(QPen(p.hairline, 1, Qt::DashLine));
        for (int j = 0; j < 4; ++j) {
            const int y = bottom - j * plotH / 3;
            out.drawLine(0, y, width(), y);
        }
        for (int i = 0; i < m_bins.size(); ++i) {
            const auto count = m_bins[i];
            const auto h = std::max(count ? 3.0 : 2.0, qreal(plotH) * count / peak);
            const auto center = (i + 0.5) * step;
            const auto top = bottom - h;
            const QColor tone = i == m_hover ? p.iris : p.accentPrimary;
            QLinearGradient ink(0, top, 0, bottom);
            ink.setColorAt(0, ThemePalette::lerpColor(tone, p.accentSoft, 0.15));
            ink.setColorAt(1, ThemePalette::lerpColor(tone, p.accentSoft, 0.62));
            out.setPen(Qt::NoPen);
            out.setBrush(count ? QBrush(ink) : QBrush(p.hairlineStrong));
            out.drawRoundedRect(QRectF(center - bar / 2, top, bar, h), 5, 5);
            out.setPen(p.textPrimary);
            out.setFont(ThemeManager::uiFont(12, QFont::DemiBold));
            if (count || m_hover == i)
                out.drawText(QRectF(i * step, top - 22, step, 19), Qt::AlignCenter, QString::number(count));
            const bool month = m_period == Period::TwelveMonths;
            const auto caption = start(i).toString(month ? QStringLiteral("M月") : QStringLiteral("M/d"));
            out.setFont(ThemeManager::uiFont(11));
            out.setPen(i == m_hover ? tone : p.textMuted);
            if (step >= (month ? 29 : 35) || i % 2 == 0)
                out.drawText(QRectF(i * step, bottom + 6, step, 22), Qt::AlignCenter, caption);
        }
        if (!m_total) {
            out.setPen(p.textMuted);
            out.setFont(ThemeManager::uiFont(13));
            out.drawText(QRect(0, 55, width(), plotH), Qt::AlignCenter, QStringLiteral("这段时间没有新增书目"));
        }
    }
private:
    BookStats m_books;
    Period m_period = Period::EightWeeks;
    QDate m_today;
    QVector<int> m_bins;
    int m_total = 0;
    int m_hover = -1;
};


StatisticsView::StatisticsView(JobQueueManager* queue, QWidget* parent) : QWidget(parent), m_queue(queue) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 24);
    root->setSpacing(16);
    auto* header = new QHBoxLayout;
    auto* title = label(QStringLiteral("实时统计"), 24);
    title->setFont(ThemeManager::displayFont(24, QFont::DemiBold));
    header->addWidget(title);
    header->addStretch();
    m_updated = label({}, 12, true);
    header->addWidget(m_updated);
    header->addSpacing(8);
    auto* refresh = new GlowButton(QStringLiteral("刷新"), GlowButton::Variant::Subtle);
    refresh->setIconId(icons::IconId::Refresh);
    header->addWidget(refresh);
    connect(refresh, &QAbstractButton::clicked, this, &StatisticsView::refreshRequested);
    root->addLayout(header);

    auto* grid = new QGridLayout;
    grid->setSpacing(14);
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);
    grid->setRowStretch(0, 3);
    grid->setRowStretch(1, 2);
    root->addLayout(grid, 1);

    auto panel = [grid](int row, int column, const QString& title) {
        auto* card = new GlowCard;
        card->setInteractive(false);
        auto* body = new QVBoxLayout(card);
        body->setContentsMargins(20, 16, 20, 18);
        body->setSpacing(9);
        auto* head = new QHBoxLayout;
        head->setSpacing(2);
        head->addWidget(label(title, 16));
        head->addStretch();
        body->addLayout(head);
        grid->addWidget(card, row, column);
        return std::pair{body, head};
    };
    auto [library, libHead] = panel(0, 0, QStringLiteral("主库构成"));
    auto* mode = switches(libHead, {QStringLiteral("分类"), QStringLiteral("主格式")}, 0);
    m_share = new DistributionChart;
    library->addWidget(m_share, 1);
    connect(mode, &QButtonGroup::idClicked, this, [this](int i) { m_share->setFormatMode(i == 1); });

    auto [history, timeHead] = panel(0, 1, QStringLiteral("入库趋势"));
    auto* range = switches(timeHead, {QStringLiteral("7 天"), QStringLiteral("8 周"), QStringLiteral("12 个月")}, 1);
    m_trend = new TrendChart;
    history->addWidget(m_trend, 1);
    connect(range, &QButtonGroup::idClicked, this, [this](int i) {
        m_trend->setPeriod(i == 0 ? Period::SevenDays : i == 1 ? Period::EightWeeks : Period::TwelveMonths);
    });
    auto link = [this](QHBoxLayout* head, const QString& text, int page) {
        auto* button = new GlowButton(text, GlowButton::Variant::Ghost);
        button->setFont(ThemeManager::uiFont(12));
        button->setFixedHeight(28);
        head->addWidget(button);
        connect(button, &QAbstractButton::clicked, this, [this, page]() { emit navigateToPage(page); });
    };
    auto progress = [](QVBoxLayout* body, QLabel*& value, QLabel*& detail) {
        auto* row = new QHBoxLayout;
        value = label({}, 23);
        row->addWidget(value);
        row->addStretch();
        detail = label({}, 12, true);
        row->addWidget(detail);
        body->addStretch();
        body->addLayout(row);
        auto* bar = new LuminousProgressBar;
        bar->setBarHeight(9);
        body->addWidget(bar);
        body->addStretch();
        return bar;
    };
    auto [manga, mangaHead] = panel(1, 0, QStringLiteral("漫源导入"));
    link(mangaHead, QStringLiteral("查看漫源  ›"), 2);
    m_importBar = progress(manga, m_mangaPercent, m_mangaTotal);
    m_importBar->setUseSageAccent(true);
    auto* counts = new QHBoxLayout;
    m_mangaDone = label({}, 14);
    m_mangaLeft = label({}, 14, true);
    counts->addWidget(m_mangaDone);
    counts->addStretch();
    counts->addWidget(m_mangaLeft);
    manga->addLayout(counts);

    auto [jobs, jobHead] = panel(1, 1, QStringLiteral("转换与传输"));
    link(jobHead, QStringLiteral("查看队列  ›"), 3);
    m_jobBar = progress(jobs, m_queuePercent, m_queueState);
    m_jobBar->setToolTip(QStringLiteral("正在转换或传输的任务平均进度"));
    auto* jobRow = new QHBoxLayout;
    for (const auto& text : {QStringLiteral("等待"), QStringLiteral("运行"), QStringLiteral("完成"),
                             QStringLiteral("异常"), QStringLiteral("取消")}) {
        auto* metric = label({}, 12);
        metric->setObjectName(text);
        jobRow->addWidget(metric);
        m_jobCounts.append(metric);
    }
    jobs->addLayout(jobRow);
    auto* storage = new GlowCard;
    storage->setInteractive(false);
    auto* cells = new QHBoxLayout(storage);
    cells->setContentsMargins(20, 14, 20, 14);
    auto cell = [cells](const QString& caption) {
        auto* column = new QVBoxLayout;
        column->setSpacing(4);
        column->addWidget(label(caption, 12, true));
        auto* value = label(QStringLiteral("—"), 16);
        column->addWidget(value);
        cells->addLayout(column, 1);
        return value;
    };
    m_bookSize = cell(QStringLiteral("主库文件"));
    m_mangaSize = cell(QStringLiteral("漫源原档"));
    m_cacheSize = cell(QStringLiteral("转换缓存"));
    m_device = cell(QStringLiteral("KPW6 可用空间"));
    root->addWidget(storage);

    m_queueTimer.setSingleShot(true);
    m_queueTimer.setInterval(100);
    connect(&m_queueTimer, &QTimer::timeout, this, &StatisticsView::updateQueue);
    auto schedule = [this]() {
        if (isVisible() && !m_queueTimer.isActive()) m_queueTimer.start();
    };
    connect(queue, &JobQueueManager::jobUpdated, this, schedule);
    connect(queue, &JobQueueManager::queueStatsChanged, this, schedule);
    connect(queue, &JobQueueManager::pausedChanged, this, schedule);
    connect(&m_dateTimer, &QTimer::timeout, m_trend, &TrendChart::checkDate);
    connect(&ThemeManager::instance(), &ThemeManager::paletteUpdated, this, [this]() {
        m_share->update();
        m_trend->update();
    });
    m_updated->setText(QStringLiteral("正在加载"));
    m_queuePercent->setObjectName(QStringLiteral("runningProgress"));
    m_mangaPercent->setObjectName(QStringLiteral("importedPercent"));
    m_updated->setObjectName(QStringLiteral("updated"));
}

void StatisticsView::setBooks(const BookStats& books, const QString& error) {
    m_libraryError = error;
    if (error.isEmpty()) {
        m_share->setData(books);
        m_trend->setData(books);
        m_bookSize->setText(sizeText(books.bytes));
    }
    markUpdated();
}

void StatisticsView::setManga(const MangaStats& manga, bool indexAvailable) {
    const double percent = manga.volumes ? 100.0 * manga.imported / manga.volumes : 0;
    m_mangaPercent->setText(manga.volumes ? QStringLiteral("%1%").arg(percent, 0, 'f', 1)
                                         : QStringLiteral("暂无漫源"));
    m_mangaTotal->setText(QStringLiteral("%1 个系列  ·  %2 卷").arg(manga.series).arg(manga.volumes));
    m_importBar->setValue(qRound(percent));
    m_mangaDone->setText(QStringLiteral("已导入  %1 卷").arg(manga.imported));
    m_mangaLeft->setText(QStringLiteral("未导入  %1 卷").arg(manga.volumes - manga.imported));
    m_mangaSize->setText(sizeText(manga.bytes));
    if (!indexAvailable) {
        m_mangaPercent->setText(QStringLiteral("进度未知"));
        m_importBar->setValue(0);
        m_mangaDone->setText(QStringLiteral("无法读取导入索引"));
        m_mangaLeft->clear();
    }
    markUpdated();
}

void StatisticsView::setStorage(const DeviceInfo& device, qint64 cacheBytes) {
    m_cacheSize->setText(sizeText(cacheBytes));
    m_device->setText(!device.connected ? QStringLiteral("未连接")
                      : device.totalBytes <= 0 ? QStringLiteral("容量未知") : sizeText(device.freeBytes));
    m_device->setToolTip(device.connected && device.totalBytes > 0
                         ? QStringLiteral("总容量  %1").arg(sizeText(device.totalBytes)) : QString());
    markUpdated();
}

void StatisticsView::updateQueue() {
    if (!m_queue) return;
    const auto q = QueueStats::from(m_queue->snapshot());
    const int counts[] = {q.waiting, q.running, q.done, q.failed, q.cancelled};
    for (int i = 0; i < m_jobCounts.size(); ++i) {
        auto* metric = m_jobCounts[i];
        metric->setText(QStringLiteral("%1  %2").arg(metric->objectName()).arg(counts[i]));
    }
    m_queuePercent->setText(q.running ? QStringLiteral("%1%").arg(q.runningProgress)
                           : m_queue->isPaused() ? QStringLiteral("已暂停")
                           : q.waiting ? QStringLiteral("等待中")
                           : q.failed ? QStringLiteral("有异常")
                           : q.done ? QStringLiteral("已完成") : QStringLiteral("空闲"));
    m_queueState->setText(q.running ? (m_queue->isPaused() ? QStringLiteral("已暂停调度") : QStringLiteral("运行中任务平均进度"))
                                    : QStringLiteral("当前队列"));
    m_jobBar->setValue(q.running ? q.runningProgress : q.done && !q.waiting && !q.failed ? 100 : 0);
    markUpdated();
}

void StatisticsView::markUpdated() {
    m_updated->setToolTip(m_libraryError);
    m_updated->setText(m_libraryError.isEmpty()
                       ? QStringLiteral("更新于  %1").arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")))
                       : QStringLiteral("主库读取失败，请刷新"));
}

void StatisticsView::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    updateQueue();
    m_trend->checkDate();
    m_dateTimer.start(30000);
}

void StatisticsView::hideEvent(QHideEvent* event) {
    m_queueTimer.stop();
    m_dateTimer.stop();
    QWidget::hideEvent(event);
}

} // namespace inkdesk
