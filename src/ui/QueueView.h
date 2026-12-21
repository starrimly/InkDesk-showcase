#pragma once

#include "core/jobs/JobQueueManager.h"
#include "theme/GlowWidgets.h"

#include <QHash>
#include <QLabel>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QWidget>

namespace inkdesk {

class QueueView : public QWidget {
    Q_OBJECT
public:
    explicit QueueView(JobQueueManager* queue, QWidget* parent = nullptr);

    void refreshAll();

signals:
    void toastRequested(const QString& text, bool isError);

private:
    struct CardRefs {
        GlowCard* card = nullptr;
        QLabel* titleLbl = nullptr;
        TagBadge* routeBadge = nullptr;
        TagBadge* statusBadge = nullptr;
        QLabel* stageLbl = nullptr;
        QLabel* pctLbl = nullptr;
        LuminousProgressBar* bar = nullptr;
        GlowButton* actionBtn = nullptr;
    };

    void addOrUpdateCard(const JobItem& item);
    void applyItemToCard(CardRefs& refs, const JobItem& item);

    JobQueueManager* m_queue = nullptr;
    GlowButton* m_pauseBtn = nullptr;
    QLabel* m_emptyHint = nullptr;
    QScrollArea* m_scroll = nullptr;
    QWidget* m_listHost = nullptr;
    QVBoxLayout* m_listLayout = nullptr;
    QHash<QString, CardRefs> m_cards;
};

} // namespace inkdesk
