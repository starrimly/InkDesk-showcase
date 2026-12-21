#include "ui/MangaSourcesView.h"
#include "theme/MdIcons.h"
#include "theme/ThemeManager.h"

#include <QFontMetrics>
#include <QHBoxLayout>
#include <QHeaderView>
#include <algorithm>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSplitter>

namespace inkdesk {

MangaSourcesView::MangaSourcesView(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 24);
    root->setSpacing(16);

    // Header
    auto* hdr = new QHBoxLayout();
    hdr->setSpacing(8);
    auto* title = new QLabel(QStringLiteral("漫源与原档"), this);
    title->setFont(ThemeManager::displayFont(24, QFont::DemiBold));
    m_summaryLabel = new QLabel(QStringLiteral("0 系列"), this);
    m_summaryLabel->setFont(ThemeManager::monoFont(12));

    m_qualityCombo = new QComboBox(this);
    m_qualityCombo->addItem(QStringLiteral("漫画 · 均衡 q80"), 80);
    m_qualityCombo->addItem(QStringLiteral("漫画 · 极清 q88"), 88);
    m_qualityCombo->addItem(QStringLiteral("漫画 · 紧凑 q72"), 72);
    m_qualityCombo->setToolTip(QStringLiteral("漫画固定版式 L 方案，推荐均衡画质"));

    m_onlyUnimportedCheck = new QCheckBox(QStringLiteral("仅显示未导入"), this);
    auto* rescanBtn = new GlowButton(QStringLiteral("重新扫描"), GlowButton::Variant::Subtle, this);
    rescanBtn->setIconId(icons::IconId::Refresh);

    hdr->addWidget(title);
    hdr->addWidget(m_summaryLabel);
    hdr->addStretch();
    hdr->addWidget(m_onlyUnimportedCheck);
    hdr->addWidget(m_qualityCombo);
    hdr->addWidget(rescanBtn);
    root->addLayout(hdr);

    // Master-detail splitter
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);

    // Left series list
    m_seriesScroll = new QScrollArea(splitter);
    m_seriesScroll->setWidgetResizable(true);
    m_seriesScroll->setMinimumWidth(260);
    m_seriesScroll->setFrameShape(QFrame::NoFrame);
    m_seriesHost = new QWidget(m_seriesScroll);
    m_seriesLayout = new QVBoxLayout(m_seriesHost);
    m_seriesLayout->setContentsMargins(2, 2, 10, 10);
    m_seriesLayout->setSpacing(10);
    m_seriesScroll->setWidget(m_seriesHost);

    // Right volumes panel
    auto* rightPane = new QWidget(splitter);
    auto* rLy = new QVBoxLayout(rightPane);
    rLy->setContentsMargins(14, 0, 0, 0);
    rLy->setSpacing(12);

    auto* rHdr = new QHBoxLayout();
    rHdr->setSpacing(8);
    m_detailTitle = new QLabel(QStringLiteral("请选择左侧漫画/原档系列"), rightPane);
    m_detailTitle->setFont(ThemeManager::displayFont(17, QFont::DemiBold));
    m_detailTitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_selUnimpBtn = new GlowButton(QStringLiteral("选未导入"), GlowButton::Variant::Subtle, rightPane);
    m_selUnimpBtn->setIconId(icons::IconId::Download);
    m_selAllBtn = new GlowButton(QStringLiteral("全选"), GlowButton::Variant::Ghost, rightPane);
    m_selAllBtn->setIconId(icons::IconId::Check);
    m_convOnlyBtn = new GlowButton(QStringLiteral("仅转换"), GlowButton::Variant::Subtle, rightPane);
    m_convOnlyBtn->setIconId(icons::IconId::Refresh);
    m_sendBtn = new GlowButton(QStringLiteral("发送到 KPW6"), GlowButton::Variant::Primary, rightPane);
    m_sendBtn->setIconId(icons::IconId::Send);

    rLy->addWidget(m_detailTitle);
    rHdr->addStretch();
    rHdr->addWidget(m_selUnimpBtn);
    rHdr->addWidget(m_selAllBtn);
    rHdr->addWidget(m_convOnlyBtn);
    rHdr->addWidget(m_sendBtn);
    rLy->addLayout(rHdr);

    m_volTable = new QTableWidget(0, 5, rightPane);
    m_volTable->setHorizontalHeaderLabels({QStringLiteral("选"), QStringLiteral("规范输出书名"),
                                           QStringLiteral("类型"), QStringLiteral("源体积"), QStringLiteral("导入状态")});
    m_volTable->verticalHeader()->setVisible(false);
    m_volTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_volTable->setAlternatingRowColors(true);
    m_volTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_volTable->setColumnWidth(0, 42);
    m_volTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_volTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_volTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_volTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    rLy->addWidget(m_volTable, 1);

    splitter->addWidget(m_seriesScroll);
    splitter->addWidget(rightPane);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 5);
    root->addWidget(splitter, 1);

    connect(rescanBtn, &QAbstractButton::clicked, this, &MangaSourcesView::rescanRequested);
    connect(m_onlyUnimportedCheck, &QCheckBox::toggled, this, [this]() {
        // Snapshot before the visible-row set changes, restore afterwards.
        captureCheckedPaths();
        if (m_selectedIndex >= 0) selectSeries(m_selectedIndex);
    });
    connect(m_volTable, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
        if (!item || item->column() != 0) return;
        const QString key = item->data(Qt::UserRole + 1).toString();
        if (key.isEmpty()) return;
        if (item->checkState() == Qt::Checked) {
            m_checkedPaths.insert(key);
        } else {
            m_checkedPaths.remove(key);
        }
        updateActionButtons();
    });
    auto selectRows = [this](bool onlyNew) {
        QSignalBlocker blocker(m_volTable);
        for (int row = 0; row < m_volTable->rowCount(); ++row) {
            auto* item = m_volTable->item(row, 0);
            if (!item) continue;
            const auto& volume = m_groups[m_selectedIndex].volumes.at(item->data(Qt::UserRole).toInt());
            const bool select = !onlyNew || (!volume.imported && !volume.onDevice);
            item->setCheckState(select ? Qt::Checked : Qt::Unchecked);
        }
        captureCheckedPaths();
        updateActionButtons();
    };
    connect(m_selAllBtn, &QAbstractButton::clicked, this, [selectRows]() { selectRows(false); });
    connect(m_selUnimpBtn, &QAbstractButton::clicked, this, [selectRows]() { selectRows(true); });

    auto submit = [this](bool transfer) {
        const auto selected = collectCheckedVolumes();
        if (selected.isEmpty()) return;
        // Only visible volumes in this series were submitted. Keep selections
        // from other series and filtered-out rows for the next operation.
        for (const auto& volume : selected) m_checkedPaths.remove(volume.sourcePath);
        restoreCheckedPaths();
        updateActionButtons();
        emit sendVolumesRequested(selected, m_qualityCombo->currentData().toInt(), transfer);
    };
    connect(m_sendBtn, &QAbstractButton::clicked, this, [submit]() { submit(true); });
    connect(m_convOnlyBtn, &QAbstractButton::clicked, this, [submit]() { submit(false); });
    updateActionButtons();
}

void MangaSourcesView::setQualityPreset(MangaQualityPreset preset) {
    const int idx = m_qualityCombo->findData(static_cast<int>(preset));
    if (idx >= 0) m_qualityCombo->setCurrentIndex(idx);
}

void MangaSourcesView::updateActionButtons() {
    int count = 0;
    for (int row = 0; row < m_volTable->rowCount(); ++row) {
        const auto* item = m_volTable->item(row, 0);
        if (item && item->checkState() == Qt::Checked) ++count;
    }
    m_sendBtn->setEnabled(count > 0);
    m_convOnlyBtn->setEnabled(count > 0);
    const QString suffix = count > 0 ? QStringLiteral(" (%1)").arg(count) : QString();
    m_sendBtn->setText(QStringLiteral("发送到 KPW6") + suffix);
    m_sendBtn->updateGeometry();
    m_convOnlyBtn->setText(QStringLiteral("仅转换") + suffix);
    m_convOnlyBtn->updateGeometry();
}

void MangaSourcesView::setSeriesGroups(const QVector<MangaSeriesGroup>& groups) {
    QString series, root;
    if (m_selectedIndex >= 0 && m_selectedIndex < m_groups.size()) {
        series = m_groups[m_selectedIndex].seriesName;
        root = m_groups[m_selectedIndex].sourceRoot;
    }
    m_groups = groups;
    m_selectedIndex = -1;
    for (int i = 0; i < m_groups.size(); ++i) {
        if (m_groups[i].seriesName == series && m_groups[i].sourceRoot == root) {
            m_selectedIndex = i;
            break;
        }
    }

    // Drop remembered paths that no longer exist in the freshly scanned tree.
    QSet<QString> valid;
    int totalVols = 0;
    qint64 totalBytes = 0;
    for (const auto& g : groups) {
        totalVols += g.volumes.size();
        totalBytes += g.totalSizeBytes;
        for (const auto& v : g.volumes) valid.insert(v.sourcePath);
    }
    m_checkedPaths.intersect(valid);

    m_summaryLabel->setText(
        QStringLiteral("%1 系列 · %2 卷 · %3 GB")
            .arg(groups.size())
            .arg(totalVols)
            .arg(totalBytes / 1073741824.0, 0, 'f', 2));

    // Hidden pages pay for the summary text only. Cards and the volume table
    // are materialised on the first show (or immediately if already visible).
    m_dirty = true;
    if (isVisible()) renderIfNeeded();
}

void MangaSourcesView::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (m_dirty) renderIfNeeded();
}

void MangaSourcesView::renderIfNeeded() {
    if (!m_dirty) return;
    m_dirty = false;

    rebuildSeriesList();
    if (!m_groups.isEmpty()) {
        selectSeries(std::max(0, m_selectedIndex));
    } else {
        m_selectedIndex = -1;
        m_detailTitle->setText(QStringLiteral("未找到漫源"));
        m_detailTitle->setToolTip({});
        m_volTable->setRowCount(0);
        updateActionButtons();
    }
}

void MangaSourcesView::rebuildSeriesList() {
    m_seriesCards.clear();
    if (m_seriesHost) m_seriesHost->setUpdatesEnabled(false);
    m_seriesLayout->setEnabled(false);
    while (QLayoutItem* item = m_seriesLayout->takeAt(0)) {
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }
    m_seriesLayout->setEnabled(true);

    const QFont nameFont = ThemeManager::uiFont(13, QFont::DemiBold);
    const QFontMetrics nameFm(nameFont);
    // Left rail is ~300-360px wide; reserve padding + size label.
    const int nameAvail = std::max(120, m_seriesScroll->width() - 108);

    for (int i = 0; i < m_groups.size(); ++i) {
        const MangaSeriesGroup g = m_groups[i]; // own copy: no dangling group refs
        auto* card = new GlowCard(m_seriesHost);
        card->setFixedHeight(86);
        auto* ly = new QVBoxLayout(card);
        ly->setContentsMargins(14, 12, 14, 12);
        ly->setSpacing(6);

        auto* top = new QHBoxLayout();
        top->setSpacing(8);
        auto* nameLbl = new QLabel(nameFm.elidedText(g.seriesName, Qt::ElideRight, nameAvail), card);
        nameLbl->setFont(nameFont);
        nameLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        nameLbl->setToolTip(g.seriesName);
        auto* szLbl = new QLabel(QStringLiteral("%1 GB").arg(g.totalSizeBytes / 1073741824.0, 0, 'f', 2), card);
        szLbl->setFont(ThemeManager::monoFont(11));
        szLbl->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
        top->addWidget(nameLbl, 1);
        top->addWidget(szLbl, 0);

        auto* subLbl = new QLabel(
            QStringLiteral("共 %1 卷 · 已导 %2 卷 · 在机 %3 卷")
                .arg(g.volumes.size())
                .arg(g.importedCount)
                .arg(g.onDeviceCount),
            card);
        subLbl->setFont(ThemeManager::uiFont(11));
        subLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        subLbl->setProperty("tone", QStringLiteral("secondary"));

        auto* bar = new LuminousProgressBar(card);
        bar->setBarHeight(5);
        bar->setUseSageAccent(true);
        const int pct = g.volumes.isEmpty() ? 0 : static_cast<int>(100.0 * g.importedCount / g.volumes.size());
        bar->setValue(pct);

        ly->addLayout(top);
        ly->addWidget(subLbl);
        ly->addWidget(bar);

        // Lifetime-safe: re-resolve the row index by series name at click time
        // instead of capturing the build-time `i` (cards are rebuilt wholesale).
        const QString seriesName = g.seriesName;
        const QString sourceRoot = g.sourceRoot;
        connect(card, &GlowCard::clicked, this, [this, seriesName, sourceRoot]() {
            for (int row = 0; row < m_groups.size(); ++row) {
                if (m_groups[row].seriesName == seriesName && m_groups[row].sourceRoot == sourceRoot) {
                    selectSeries(row);
                    return;
                }
            }
        });
        m_seriesCards.append(card);
        m_seriesLayout->addWidget(card);
    }
    m_seriesLayout->addStretch();
    for (int i = 0; i < m_seriesCards.size(); ++i) {
        m_seriesCards[i]->setSelected(i == m_selectedIndex);
    }
    if (m_seriesHost) {
        m_seriesHost->setUpdatesEnabled(true);
        m_seriesHost->update();
    }
}

void MangaSourcesView::captureCheckedPaths() {
    for (int r = 0; r < m_volTable->rowCount(); ++r) {
        auto* chk = m_volTable->item(r, 0);
        if (!chk) continue;
        const QString key = chk->data(Qt::UserRole + 1).toString();
        if (key.isEmpty()) continue;
        if (chk->checkState() == Qt::Checked) m_checkedPaths.insert(key);
        else m_checkedPaths.remove(key);
    }
}

void MangaSourcesView::restoreCheckedPaths() {
    if (m_selectedIndex < 0 || m_selectedIndex >= m_groups.size()) return;
    const auto& g = m_groups[m_selectedIndex];

    QSignalBlocker blocker(m_volTable);
    for (int r = 0; r < m_volTable->rowCount(); ++r) {
        auto* chk = m_volTable->item(r, 0);
        if (!chk) continue;
        const int vi = chk->data(Qt::UserRole).toInt();
        if (vi < 0 || vi >= g.volumes.size()) continue;
        const auto& v = g.volumes[vi];
        const bool checked = m_checkedPaths.contains(v.sourcePath);
        chk->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        chk->setData(Qt::UserRole + 1, v.sourcePath);
    }
}

void MangaSourcesView::selectSeries(int index) {
    if (index < 0 || index >= m_groups.size()) return;

    // Persist whatever the outgoing table showed before swapping the selection.
    if (index != m_selectedIndex) captureCheckedPaths();

    m_selectedIndex = index;
    for (int i = 0; i < m_seriesCards.size(); ++i) {
        if (m_seriesCards[i]) m_seriesCards[i]->setSelected(i == index);
    }

    const auto& g = m_groups[index];
    m_detailTitle->setText(QStringLiteral("%1（%2 项）").arg(g.seriesName).arg(g.volumes.size()));
    m_detailTitle->setToolTip(g.seriesName);

    const bool onlyUnimp = m_onlyUnimportedCheck->isChecked();
    QVector<int> visibleIdx;
    visibleIdx.reserve(g.volumes.size());
    for (int i = 0; i < g.volumes.size(); ++i) {
        const auto& v = g.volumes[i];
        if (onlyUnimp && (v.imported || v.onDevice)) continue;
        visibleIdx.append(i);
    }

    {
        QSignalBlocker blocker(m_volTable);
        m_volTable->setRowCount(visibleIdx.size());
        for (int r = 0; r < visibleIdx.size(); ++r) {
            const auto& v = g.volumes[visibleIdx[r]];
            auto* chk = new QTableWidgetItem();
            chk->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            const bool wasChecked = m_checkedPaths.contains(v.sourcePath);
            chk->setCheckState(wasChecked ? Qt::Checked : Qt::Unchecked);
            chk->setData(Qt::UserRole, visibleIdx[r]);
            chk->setData(Qt::UserRole + 1, v.sourcePath);
            m_volTable->setItem(r, 0, chk);

            m_volTable->setItem(r, 1, new QTableWidgetItem(v.displayTitle));
            m_volTable->setItem(r, 2, new QTableWidgetItem(
                v.isPdf ? QStringLiteral("PDF") : (v.isManga ? QStringLiteral("漫画 L 方案") : QStringLiteral("文字书"))));
            m_volTable->setItem(r, 3, new QTableWidgetItem(
                QStringLiteral("%1 MB").arg(v.sourceSizeBytes / 1048576.0, 0, 'f', 1)));

            const QString statusTxt = v.onDevice ? QStringLiteral("已在机")
                                                 : (v.imported ? QStringLiteral("已导入") : QStringLiteral("待导入"));
            m_volTable->setItem(r, 4, new QTableWidgetItem(statusTxt));
        }
    }
    restoreCheckedPaths();
    updateActionButtons();
}

QVector<MangaVolumeItem> MangaSourcesView::collectCheckedVolumes() const {
    QVector<MangaVolumeItem> out;
    if (m_selectedIndex < 0 || m_selectedIndex >= m_groups.size()) return out;
    const auto& g = m_groups[m_selectedIndex];
    for (int r = 0; r < m_volTable->rowCount(); ++r) {
        auto* chk = m_volTable->item(r, 0);
        if (chk && chk->checkState() == Qt::Checked) {
            const int vi = chk->data(Qt::UserRole).toInt();
            if (vi >= 0 && vi < g.volumes.size()) out.append(g.volumes[vi]);
        }
    }
    return out;
}

} // namespace inkdesk
