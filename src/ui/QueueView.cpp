#include "ui/QueueView.h"
#include "theme/MdIcons.h"
#include "theme/ThemeManager.h"

#include <QHBoxLayout>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>

namespace inkdesk {

namespace {

// Compact MD3 stat pill: tonal dot + label + emphasised value.
class StatPill : public QWidget {
public:
    StatPill(const QString& label, QColor ThemePalette::*tone, QWidget* parent = nullptr)
        : QWidget(parent), m_label(label), m_tone(tone) {
        setFont(ThemeManager::uiFont(11, QFont::Medium));
        setFixedHeight(28);
        connect(&ThemeManager::instance(), &ThemeManager::paletteUpdated, this, [this]() {
            if (isVisible()) update();
        });
    }

    void setValue(int v) {
        if (m_value == v) return;
        m_value = v;
        updateGeometry();
        update();
    }

    QSize sizeHint() const override {
        const QFontMetrics fm(font());
        return {fm.horizontalAdvance(m_label) + fm.horizontalAdvance(QString::number(m_value)) + 46, 28};
    }

protected:
    void paintEvent(QPaintEvent*) override {
        const ThemePalette& p = ThemeManager::instance().palette();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath path;
        path.addRoundedRect(r, r.height() / 2.0, r.height() / 2.0);
        QColor bg = p.*m_tone;
        bg.setAlpha(p.duskFactor > 0.5 ? 34 : 26);
        painter.fillPath(path, bg);
        QColor edge = p.*m_tone;
        edge.setAlpha(70);
        painter.setPen(QPen(edge, 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(path);

        painter.setPen(Qt::NoPen);
        painter.setBrush(p.*m_tone);
        painter.drawEllipse(QPointF(r.left() + 12.0, r.center().y()), 3.2, 3.2);

        painter.setFont(font());
        painter.setPen(p.textSecondary);
        const QRectF labelRect(r.left() + 20.0, r.top(), r.width() - 28.0, r.height());
        painter.drawText(labelRect, Qt::AlignVCenter | Qt::AlignLeft, m_label);

        painter.setFont(ThemeManager::monoFont(12, QFont::DemiBold));
        painter.setPen(p.textPrimary);
        painter.drawText(r.adjusted(0, 0, -10, 0), Qt::AlignRight | Qt::AlignVCenter,
                         QString::number(m_value));
    }

private:
    QString m_label;
    QColor ThemePalette::*m_tone;
    int m_value = 0;
};

} // namespace

QueueView::QueueView(JobQueueManager* queue, QWidget* parent)
    : QWidget(parent), m_queue(queue) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 24);
    root->setSpacing(16);

    auto* hdr = new QHBoxLayout();
    auto* title = new QLabel(QStringLiteral("转换与传输队列"), this);
    title->setFont(ThemeManager::displayFont(24, QFont::DemiBold));

    auto* pillPending = new StatPill(QStringLiteral("待处理"), &ThemePalette::accentWarn, this);
    auto* pillRunning = new StatPill(QStringLiteral("进行中"), &ThemePalette::accentPrimary, this);
    auto* pillDone = new StatPill(QStringLiteral("已完成"), &ThemePalette::accentSage, this);
    auto* pillFailed = new StatPill(QStringLiteral("失败或取消"), &ThemePalette::accentDanger, this);

    m_pauseBtn = new GlowButton(QStringLiteral("暂停队列"), GlowButton::Variant::Subtle, this);
    m_pauseBtn->setIconId(icons::IconId::Queue);
    auto* retryAllBtn = new GlowButton(QStringLiteral("重试全部失败"), GlowButton::Variant::Subtle, this);
    retryAllBtn->setIconId(icons::IconId::Refresh);
    auto* resumeTxBtn = new GlowButton(QStringLiteral("续传待发项"), GlowButton::Variant::Primary, this);
    resumeTxBtn->setIconId(icons::IconId::Refresh);
    auto* clearDoneBtn = new GlowButton(QStringLiteral("清空已完成"), GlowButton::Variant::Ghost, this);
    clearDoneBtn->setIconId(icons::IconId::Trash);
    auto* purgeCacheBtn = new GlowButton(QStringLiteral("清空缓存"), GlowButton::Variant::Subtle, this);
    purgeCacheBtn->setIconId(icons::IconId::Trash);

    hdr->addWidget(title);
    hdr->addSpacing(12);
    hdr->addWidget(pillPending);
    hdr->addWidget(pillRunning);
    hdr->addWidget(pillDone);
    hdr->addWidget(pillFailed);
    hdr->addStretch();
    root->addLayout(hdr);
    auto* actions = new QHBoxLayout();
    actions->setSpacing(8);
    actions->addWidget(resumeTxBtn);
    actions->addWidget(m_pauseBtn);
    actions->addWidget(retryAllBtn);
    actions->addStretch();
    actions->addWidget(clearDoneBtn);
    actions->addWidget(purgeCacheBtn);
    root->addLayout(actions);

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_listHost = new QWidget(m_scroll);
    m_listLayout = new QVBoxLayout(m_listHost);
    m_listLayout->setContentsMargins(2, 4, 10, 12);
    m_listLayout->setSpacing(12);

    m_emptyHint = new QLabel(QStringLiteral("队列为空。将书籍拖到书台概览，或从主库、漫源选择要发送的书。"), m_listHost);
    m_emptyHint->setAlignment(Qt::AlignCenter);
    m_emptyHint->setMinimumHeight(160);
    m_emptyHint->setProperty("tone", QStringLiteral("muted"));
    m_listLayout->addWidget(m_emptyHint);
    m_listLayout->addStretch();

    m_scroll->setWidget(m_listHost);
    root->addWidget(m_scroll, 1);

    connect(m_pauseBtn, &QAbstractButton::clicked, this, [this]() {
        const bool next = !m_queue->isPaused();
        m_queue->setPaused(next);
        m_pauseBtn->setText(next ? QStringLiteral("恢复队列") : QStringLiteral("暂停队列"));
        emit toastRequested(next ? QStringLiteral("队列已暂停") : QStringLiteral("队列已恢复"), false);
    });
    connect(retryAllBtn, &QAbstractButton::clicked, this, [this, retryAllBtn]() {
        const int n = m_queue->retryAllFailed();
        if (n > 0) {
            emit toastRequested(QStringLiteral("已重排 %1 个失败/取消任务").arg(n), false);
        } else {
            emit toastRequested(QStringLiteral("没有可重试的失败任务"), false);
        }
        Q_UNUSED(retryAllBtn);
    });
    connect(resumeTxBtn, &QAbstractButton::clicked, this, [this]() {
        const int count = m_queue->retryReadyTransfers();
        emit toastRequested(count ? QStringLiteral("已安排续传 %1 项").arg(count)
                                  : QStringLiteral("没有可续传的任务"), false);
    });
    connect(clearDoneBtn, &QAbstractButton::clicked, this, [this]() {
        m_queue->clearCompleted();
        refreshAll();
        emit toastRequested(QStringLiteral("已清空已完成任务"), false);
    });
    connect(purgeCacheBtn, &QAbstractButton::clicked, this, [this]() {
        if (m_queue->activeCount()) {
            emit toastRequested(QStringLiteral("队列仍有任务，请在结束后清理缓存"), true);
            return;
        }
        if (QMessageBox::question(this, QStringLiteral("清理转换缓存"),
                QStringLiteral("将删除 InkDesk 生成的缓存，包括仅转换的成品和续传文件。原书保留。确定清理吗？"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        const bool ok = m_queue->purgeCache();
        emit toastRequested(ok ? QStringLiteral("转换缓存已清理") : QStringLiteral("未能清理全部缓存，请检查队列和目录权限"), !ok);
    });

    // Keep the four pills accurate by deriving them from the real job states.
    auto recompute = [this, pillPending, pillRunning, pillDone, pillFailed]() {
        int pending = 0, running = 0, done = 0, failed = 0;
        const auto snap = m_queue->snapshot();
        for (const auto& j : snap) {
            switch (j.status) {
                case JobStatus::Queued:
                case JobStatus::ReadyToTransfer: pending++; break;
                case JobStatus::Converting:
                case JobStatus::Transferring: running++; break;
                case JobStatus::Completed: done++; break;
                case JobStatus::Failed:
                case JobStatus::SpaceSkipped:
                case JobStatus::Cancelled: failed++; break;
            }
        }
        pillPending->setValue(pending);
        pillRunning->setValue(running);
        pillDone->setValue(done);
        pillFailed->setValue(failed);
    };

    connect(m_queue, &JobQueueManager::jobAdded, this, [this, recompute](const JobItem& item) {
        addOrUpdateCard(item);
        recompute();
    });
    connect(m_queue, &JobQueueManager::jobUpdated, this, [this, recompute](const JobItem& item) {
        addOrUpdateCard(item);
        recompute();
    });
    connect(m_queue, &JobQueueManager::queueStatsChanged, this, [recompute](int, int, int) { recompute(); });

    recompute();
}

void QueueView::refreshAll() {
    // deleteLater() leaves the widget briefly alive; hide immediately so the
    // cleared list never flashes stale cards.
    while (QLayoutItem* item = m_listLayout->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            if (w != m_emptyHint) {
                w->hide();
                w->deleteLater();
            }
        }
        delete item;
    }
    m_cards.clear();
    m_listLayout->addWidget(m_emptyHint);
    m_listLayout->addStretch();

    const auto snap = m_queue->snapshot();
    m_emptyHint->setVisible(snap.isEmpty());
    for (int i = snap.size() - 1; i >= 0; --i) {
        addOrUpdateCard(snap[i]);
    }
}

void QueueView::addOrUpdateCard(const JobItem& item) {
    auto it = m_cards.find(item.id);
    if (it != m_cards.end() && it->card) {
        applyItemToCard(*it, item);
        return;
    }
    m_emptyHint->setVisible(false);

    CardRefs refs;
    refs.card = new GlowCard(m_listHost);
    refs.card->setInteractive(true);
    auto* ly = new QVBoxLayout(refs.card);
    ly->setContentsMargins(18, 14, 18, 14);
    ly->setSpacing(8);

    auto* row1 = new QHBoxLayout();
    refs.titleLbl = new QLabel(item.title, refs.card);
    refs.titleLbl->setFont(ThemeManager::uiFont(14, QFont::DemiBold));
    refs.titleLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    refs.titleLbl->setToolTip(item.title);
    refs.routeBadge = new TagBadge(QString(), TagBadge::Tone::Neutral, refs.card);
    refs.statusBadge = new TagBadge(QString(), TagBadge::Tone::Neutral, refs.card);
    refs.actionBtn = new GlowButton(QStringLiteral("取消"), GlowButton::Variant::Ghost, refs.card);
    refs.actionBtn->setIconId(icons::IconId::Close);
    refs.actionBtn->setIconSize(13);
    refs.actionBtn->setFixedSize(74, 28);

    row1->addWidget(refs.titleLbl, 1);
    row1->addWidget(refs.routeBadge);
    row1->addWidget(refs.statusBadge);
    row1->addWidget(refs.actionBtn);

    auto* row2 = new QHBoxLayout();
    refs.stageLbl = new QLabel(item.stageText, refs.card);
    refs.stageLbl->setFont(ThemeManager::uiFont(12));
    refs.stageLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    refs.pctLbl = new QLabel(QStringLiteral("0%"), refs.card);
    refs.pctLbl->setFont(ThemeManager::monoFont(12, QFont::Medium));
    row2->addWidget(refs.stageLbl, 1);
    row2->addWidget(refs.pctLbl);

    refs.bar = new LuminousProgressBar(refs.card);
    refs.bar->setBarHeight(8);

    ly->addLayout(row1);
    ly->addLayout(row2);
    ly->addWidget(refs.bar);

    const QString id = item.id;
    connect(refs.actionBtn, &QAbstractButton::clicked, this, [this, id]() {
        const auto snap = m_queue->snapshot();
        for (const auto& j : snap) {
            if (j.id == id) {
                if (j.status == JobStatus::Failed || j.status == JobStatus::SpaceSkipped || j.status == JobStatus::Cancelled) {
                    m_queue->retryJob(id);
                    emit toastRequested(QStringLiteral("已重新排队：%1").arg(j.title), false);
                } else {
                    m_queue->cancelJob(id);
                    emit toastRequested(QStringLiteral("已取消：%1").arg(j.title), false);
                }
                break;
            }
        }
    });

    applyItemToCard(refs, item);
    m_cards.insert(item.id, refs);
    m_listLayout->insertWidget(0, refs.card);
}

void QueueView::applyItemToCard(CardRefs& refs, const JobItem& item) {
    QString routeTxt = QStringLiteral("精排文字书");
    if (item.route == JobRoute::MangaFixedLayout) routeTxt = QStringLiteral("漫画 L 方案 | q%1").arg(item.convertReq.mangaJpegQuality);
    else if (item.route == JobRoute::PdfDocument) routeTxt = (item.convertReq.pdfMode == PdfImportMode::VectorCrop) ? QStringLiteral("PDF 矢量切边") : QStringLiteral("PDF 原样");
    else if (item.route == JobRoute::FontDeploy) routeTxt = QStringLiteral("字体部署");
    refs.routeBadge->setBadge(routeTxt, TagBadge::Tone::Accent);

    QString stTxt;
    TagBadge::Tone tone = TagBadge::Tone::Neutral;
    bool active = false;
    switch (item.status) {
        case JobStatus::Queued:          stTxt = QStringLiteral("排队中"); break;
        case JobStatus::Converting:      stTxt = QStringLiteral("转码中"); tone = TagBadge::Tone::Accent; active = true; break;
        case JobStatus::ReadyToTransfer: stTxt = QStringLiteral("待传机"); tone = TagBadge::Tone::Accent; break;
        case JobStatus::Transferring:    stTxt = QStringLiteral("传书中"); tone = TagBadge::Tone::Sage; active = true; break;
        case JobStatus::Completed:       stTxt = QStringLiteral("已完成"); tone = TagBadge::Tone::Sage; break;
        case JobStatus::SpaceSkipped:    stTxt = QStringLiteral("空间不足"); tone = TagBadge::Tone::Warn; break;
        case JobStatus::Failed:          stTxt = QStringLiteral("失败"); tone = TagBadge::Tone::Danger; break;
        case JobStatus::Cancelled:       stTxt = QStringLiteral("已取消"); break;
    }
    refs.statusBadge->setBadge(stTxt, tone);

    QString stage = item.stageText;
    if (!item.errorText.isEmpty()) stage += QStringLiteral(" — ") + item.errorText;
    else if (!item.detailNote.isEmpty()) stage += QStringLiteral(" | ") + item.detailNote;
    refs.stageLbl->setText(stage);
    refs.stageLbl->setToolTip(stage);
    refs.pctLbl->setText(QStringLiteral("%1%").arg(item.progress));

    refs.bar->setValue(item.progress);
    refs.bar->setActive(active);
    refs.bar->setUseSageAccent(item.status == JobStatus::Completed || item.status == JobStatus::Transferring);

    if (item.status == JobStatus::Completed) {
        refs.actionBtn->setVisible(false);
    } else if (item.status == JobStatus::Failed || item.status == JobStatus::SpaceSkipped || item.status == JobStatus::Cancelled) {
        refs.actionBtn->setVisible(true);
        refs.actionBtn->setText(QStringLiteral("重试"));
        refs.actionBtn->setIconId(icons::IconId::Refresh);
    } else {
        refs.actionBtn->setVisible(true);
        refs.actionBtn->setText(QStringLiteral("取消"));
        refs.actionBtn->setIconId(icons::IconId::Close);
    }
}

} // namespace inkdesk
