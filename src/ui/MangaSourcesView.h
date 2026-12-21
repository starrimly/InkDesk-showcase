#pragma once

#include "core/AppConfig.h"
#include "core/library/BookModels.h"
#include "theme/GlowWidgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QScrollArea>
#include <QSet>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QVector>
#include <QWidget>

class QShowEvent;

namespace inkdesk {

class MangaSourcesView : public QWidget {
    Q_OBJECT
public:
    explicit MangaSourcesView(QWidget* parent = nullptr);

    void setSeriesGroups(const QVector<MangaSeriesGroup>& groups);
    void setQualityPreset(MangaQualityPreset preset);

protected:
    void showEvent(QShowEvent* event) override;

signals:
    void rescanRequested();
    void sendVolumesRequested(const QVector<MangaVolumeItem>& volumes, int jpegQuality, bool transferToKindle);

private:
    void renderIfNeeded();
    void rebuildSeriesList();
    void selectSeries(int index);
    QVector<MangaVolumeItem> collectCheckedVolumes() const;
    void captureCheckedPaths();
    void restoreCheckedPaths();
    void updateActionButtons();

    QVector<MangaSeriesGroup> m_groups;
    bool m_dirty = false;
    int m_selectedIndex = -1;

    // Remembers user checkmarks by volume source path, so toggling the
    // "仅显示未导入" filter never drops a selection.
    QSet<QString> m_checkedPaths;

    QLabel* m_summaryLabel = nullptr;
    QComboBox* m_qualityCombo = nullptr;
    QCheckBox* m_onlyUnimportedCheck = nullptr;

    QScrollArea* m_seriesScroll = nullptr;
    QWidget* m_seriesHost = nullptr;
    QVBoxLayout* m_seriesLayout = nullptr;
    QVector<GlowCard*> m_seriesCards;

    QLabel* m_detailTitle = nullptr;
    QTableWidget* m_volTable = nullptr;
    GlowButton* m_convOnlyBtn = nullptr;
    GlowButton* m_sendBtn = nullptr;
    GlowButton* m_selAllBtn = nullptr;
    GlowButton* m_selUnimpBtn = nullptr;
};

} // namespace inkdesk
