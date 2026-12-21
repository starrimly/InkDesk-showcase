#include "ui/DeviceToolboxView.h"
#include "theme/MdIcons.h"
#include "theme/ThemeManager.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QScrollArea>
#include <QVBoxLayout>

namespace inkdesk {

DeviceToolboxView::DeviceToolboxView(QWidget* parent) : QWidget(parent) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* host = new QWidget(scroll);
    auto* root = new QVBoxLayout(host);
    root->setContentsMargins(28, 24, 28, 28);
    root->setSpacing(20);

    // Header
    auto* hdr = new QHBoxLayout();
    auto* title = new QLabel(QStringLiteral("设备与工具箱"), host);
    title->setFont(ThemeManager::displayFont(24, QFont::DemiBold));
    auto* refreshBtn = new GlowButton(QStringLiteral("刷新 KPW6"), GlowButton::Variant::Primary, host);
    refreshBtn->setIconId(icons::IconId::Refresh);
    auto* exportGuideBtn = new GlowButton(QStringLiteral("导出收藏夹分组清单"), GlowButton::Variant::Subtle, host);
    exportGuideBtn->setIconId(icons::IconId::Download);
    hdr->addWidget(title);
    hdr->addStretch();
    hdr->addWidget(exportGuideBtn);
    hdr->addWidget(refreshBtn);
    root->addLayout(hdr);

    // KPW6 status + documents card
    auto* devCard = new GlowCard(host);
    devCard->setInteractive(false);
    auto* dLy = new QVBoxLayout(devCard);
    dLy->setContentsMargins(20, 16, 20, 16);
    dLy->setSpacing(12);

    auto* devTop = new QHBoxLayout();
    m_devTitle = new QLabel(QStringLiteral("KPW6 未连接"), devCard);
    m_devTitle->setFont(ThemeManager::displayFont(16, QFont::DemiBold));
    m_devSpaceText = new QLabel(QStringLiteral("请通过 USB 连接并保持解锁"), devCard);
    m_devSpaceText->setFont(ThemeManager::monoFont(12));
    devTop->addWidget(m_devTitle);
    devTop->addStretch();
    devTop->addWidget(m_devSpaceText);

    m_spaceBar = new LuminousProgressBar(devCard);
    m_spaceBar->setUseSageAccent(true);
    m_spaceBar->setBarHeight(8);

    auto* docBar = new QHBoxLayout();
    m_docSearch = new QLineEdit(devCard);
    m_docSearch->setPlaceholderText(QStringLiteral("筛选在机 documents/ 文件..."));
    m_deleteButton = new GlowButton(QStringLiteral("从设备移除所选文件"), GlowButton::Variant::Danger, devCard);
    m_deleteButton->setIconId(icons::IconId::Trash);
    m_deleteButton->setEnabled(false);
    docBar->addWidget(m_docSearch, 1);
    docBar->addWidget(m_deleteButton);

    m_docTable = new QTableWidget(0, 3, devCard);
    m_docTable->setMinimumHeight(210);
    m_docTable->setMaximumHeight(260);
    m_docTable->setHorizontalHeaderLabels({QStringLiteral("文件名"), QStringLiteral("大小"), QStringLiteral("类型")});
    m_docTable->verticalHeader()->setVisible(false);
    m_docTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_docTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_docTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_docTable->setAlternatingRowColors(true);
    m_docTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_docTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_docTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);

    dLy->addLayout(devTop);
    dLy->addWidget(m_spaceBar);
    dLy->addLayout(docBar);
    dLy->addWidget(m_docTable);
    root->addWidget(devCard);

    // Bottom 2-column toolbox
    auto* bottomRow = new QHBoxLayout();
    bottomRow->setSpacing(16);

    // Left: Font Deploy Card
    auto* fontCard = new GlowCard(host);
    fontCard->setInteractive(false);
    auto* fLy = new QVBoxLayout(fontCard);
    fLy->setContentsMargins(20, 16, 20, 16);
    fLy->setSpacing(10);

    auto* fTitle = new QLabel(QStringLiteral("中文字体一键部署"), fontCard);
    fTitle->setFont(ThemeManager::displayFont(16, QFont::DemiBold));
    m_fontInfoLabel = new QLabel(QStringLiteral("检测本地字体资源中..."), fontCard);
    m_fontInfoLabel->setWordWrap(true);
    auto* deployFontsBtn = new GlowButton(QStringLiteral("一键部署全部字体至 KPW6 fonts/"), GlowButton::Variant::Primary, fontCard);
    deployFontsBtn->setIconId(icons::IconId::Device);
    deployFontsBtn->setFixedHeight(38);
    fLy->addWidget(fTitle);
    fLy->addWidget(m_fontInfoLabel, 1);
    fLy->addWidget(deployFontsBtn);

    // Right: Preferences & Tool Health Card
    auto* cfgCard = new GlowCard(host);
    cfgCard->setInteractive(false);
    auto* cLy = new QVBoxLayout(cfgCard);
    cLy->setContentsMargins(20, 16, 20, 16);
    cLy->setSpacing(10);

    auto* cTitle = new QLabel(QStringLiteral("路径、转换偏好与依赖体检"), cfgCard);
    cTitle->setFont(ThemeManager::displayFont(16, QFont::DemiBold));
    cLy->addWidget(cTitle);

    auto* form = new QFormLayout();
    form->setSpacing(8);
    m_calibreLibEdit = new QLineEdit(cfgCard);
    m_calibreBinEdit = new QLineEdit(cfgCard);
    m_mangaDirsEdit = new QLineEdit(cfgCard);
    m_kindlegenEdit = new QLineEdit(cfgCard);
    m_cacheDirEdit = new QLineEdit(cfgCard);

    m_pdfModeCombo = new QComboBox(cfgCard);
    m_pdfModeCombo->addItem(QStringLiteral("无损矢量切白边 (CropBox · 推荐)"), static_cast<int>(PdfImportMode::VectorCrop));
    m_pdfModeCombo->addItem(QStringLiteral("原样直传 PDF"), static_cast<int>(PdfImportMode::PassThrough));

    m_cachePolicyCombo = new QComboBox(cfgCard);
    m_cachePolicyCombo->addItem(QStringLiteral("传机成功后自动清理（零膨胀 · 默认）"), static_cast<int>(CachePolicy::AutoCleanAfterTransfer));
    m_cachePolicyCombo->addItem(QStringLiteral("LRU 缓存上限 2 GB"), static_cast<int>(CachePolicy::KeepLru2GB));
    m_cachePolicyCombo->addItem(QStringLiteral("LRU 缓存上限 5 GB"), static_cast<int>(CachePolicy::KeepLru5GB));

    m_glowCheck = new QCheckBox(QStringLiteral("启用动态微光与流光进度动效"), cfgCard);

    form->addRow(QStringLiteral("Calibre 主库"), m_calibreLibEdit);
    form->addRow(QStringLiteral("Calibre CLI"), m_calibreBinEdit);
    form->addRow(QStringLiteral("外部漫源目录"), m_mangaDirsEdit);
    form->addRow(QStringLiteral("KindleGen"), m_kindlegenEdit);
    form->addRow(QStringLiteral("临时缓存目录"), m_cacheDirEdit);
    form->addRow(QStringLiteral("PDF 处理策略"), m_pdfModeCombo);
    form->addRow(QStringLiteral("缓存回收策略"), m_cachePolicyCombo);
    cLy->addLayout(form);
    cLy->addWidget(m_glowCheck);

    m_healthLabel = new QLabel(cfgCard);
    m_healthLabel->setFont(ThemeManager::monoFont(11));
    m_healthLabel->setWordWrap(true);
    cLy->addWidget(m_healthLabel);

    auto* saveCfgBtn = new GlowButton(QStringLiteral("保存配置并立即生效"), GlowButton::Variant::Primary, cfgCard);
    saveCfgBtn->setIconId(icons::IconId::Check);
    saveCfgBtn->setFixedHeight(36);
    cLy->addWidget(saveCfgBtn);

    bottomRow->addWidget(fontCard, 2);
    bottomRow->addWidget(cfgCard, 3);
    root->addLayout(bottomRow);

    scroll->setWidget(host);
    outer->addWidget(scroll);

    // Debounced search: coalesce keystrokes into one table rebuild.
    m_searchDebounce.setSingleShot(true);
    m_searchDebounce.setInterval(150);
    connect(&m_searchDebounce, &QTimer::timeout, this, [this]() { rebuildDocTable(); });

    connect(refreshBtn, &QAbstractButton::clicked, this, &DeviceToolboxView::refreshDeviceRequested);
    connect(exportGuideBtn, &QAbstractButton::clicked, this, &DeviceToolboxView::exportCollectionGuideRequested);
    connect(m_docSearch, &QLineEdit::textChanged, this, [this]() { m_searchDebounce.start(); });
    connect(m_deleteButton, &QAbstractButton::clicked, this, [this]() {
        const auto rows = m_docTable->selectionModel()->selectedRows();
        if (rows.isEmpty()) {
            emit toastRequested(QStringLiteral("请先勾选要移除的设备文件"), true);
            return;
        }
        QStringList targets;
        for (const auto& idx : rows) {
            if (auto* it = m_docTable->item(idx.row(), 0)) {
                targets.append(it->data(Qt::UserRole).toString());
            }
        }
        if (QMessageBox::question(
                this, QStringLiteral("确认从 KPW6 移除"),
                QStringLiteral("确定从 Kindle 设备移除选中的 %1 个文件吗？（本地 Calibre 与原档不受影响）").arg(targets.size())) == QMessageBox::Yes) {
            emit deleteDeviceFilesRequested(targets);
        }
    });
    connect(deployFontsBtn, &QAbstractButton::clicked, this, [this]() {
        if (m_availableFonts.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("未在字体目录找到 .ttf/.ttc/.otf 文件。"));
            return;
        }
        emit deployFontsRequested(m_availableFonts);
    });
    connect(saveCfgBtn, &QAbstractButton::clicked, this, [this]() {
        AppConfig next = m_config;
        next.calibreLibraryPath = m_calibreLibEdit->text().trimmed();
        next.calibreBinDir = m_calibreBinEdit->text().trimmed();
        next.mangaSourceDirs = m_mangaDirsEdit->text().split(QLatin1Char(';'), Qt::SkipEmptyParts);
        for (QString& s : next.mangaSourceDirs) s = s.trimmed();
        next.kindlegenPath = m_kindlegenEdit->text().trimmed();
        next.cacheDir = m_cacheDirEdit->text().trimmed();
        if (!QDir::isAbsolutePath(next.cacheDir) || QDir(next.cacheDir).isRoot()) {
            emit toastRequested(QStringLiteral("请填写缓存文件夹的完整路径，不能使用磁盘根目录"), true);
            return;
        }
        next.pdfMode = static_cast<PdfImportMode>(m_pdfModeCombo->currentData().toInt());
        next.cachePolicy = static_cast<CachePolicy>(m_cachePolicyCombo->currentData().toInt());
        next.enableMicroGlow = m_glowCheck->isChecked();
        emit configSaved(next);
    });
}

void DeviceToolboxView::setDeviceState(const DeviceInfo& info, const QVector<DeviceFile>& docs) {
    m_device = info;
    m_docs = docs;
    const bool canDelete = info.connected && info.transportName == QStringLiteral("WPD");
    m_deleteButton->setEnabled(canDelete);
    m_deleteButton->setToolTip(canDelete ? QString() : QStringLiteral("仅 WPD 连接支持移除设备文件"));

    if (info.connected) {
        const double freeGb = info.freeBytes / 1073741824.0;
        const double totalGb = std::max(0.1, info.totalBytes / 1073741824.0);
        const int usedPct = std::clamp(static_cast<int>((1.0 - freeGb / totalGb) * 100.0), 0, 100);
        m_devTitle->setText(QStringLiteral("%1（%2 通道）").arg(info.friendlyName, info.transportName));
        m_devSpaceText->setText(QStringLiteral("可用 %1 GB / %2 GB · 在机 %3 项")
                                    .arg(freeGb, 0, 'f', 2)
                                    .arg(totalGb, 0, 'f', 2)
                                    .arg(docs.size()));
        m_spaceBar->setValue(usedPct);
    } else {
        m_devTitle->setText(QStringLiteral("KPW6 未连接"));
        m_devSpaceText->setText(info.error.isEmpty() ? QStringLiteral("连接 USB 并解锁屏幕后点击刷新") : info.error);
        m_spaceBar->setValue(0);
    }

    rebuildDocTable();
}

void DeviceToolboxView::rebuildDocTable() {
    const QString kw = m_docSearch->text().trimmed();
    QVector<DeviceFile> shown;
    shown.reserve(m_docs.size());
    for (const auto& d : m_docs) {
        if (d.isFolder) continue;
        if (!kw.isEmpty() && !d.name.contains(kw, Qt::CaseInsensitive)) continue;
        shown.append(d);
    }

    m_docTable->setUpdatesEnabled(false);
    m_docTable->clearSelection();
    m_docTable->setRowCount(shown.size());
    for (int i = 0; i < shown.size(); ++i) {
        auto* nameItem = new QTableWidgetItem(shown[i].name);
        nameItem->setData(Qt::UserRole, shown[i].objectId.isEmpty() ? shown[i].name : shown[i].objectId);
        m_docTable->setItem(i, 0, nameItem);
        m_docTable->setItem(i, 1, new QTableWidgetItem(
            QStringLiteral("%1 MB").arg(shown[i].sizeBytes / 1048576.0, 0, 'f', 2)));
        m_docTable->setItem(i, 2, new QTableWidgetItem(QFileInfo(shown[i].name).suffix().toUpper()));
    }
    m_docTable->setUpdatesEnabled(true);
}

void DeviceToolboxView::loadConfig(const AppConfig& cfg) {
    m_config = cfg;
    m_calibreLibEdit->setText(cfg.calibreLibraryPath);
    m_calibreBinEdit->setText(cfg.calibreBinDir);
    m_mangaDirsEdit->setText(cfg.mangaSourceDirs.join(QStringLiteral("; ")));
    m_kindlegenEdit->setText(AppConfig::resolveKindlegenPath(cfg.kindlegenPath));
    m_cacheDirEdit->setText(cfg.cacheDir);

    const int pIdx = m_pdfModeCombo->findData(static_cast<int>(cfg.pdfMode));
    if (pIdx >= 0) m_pdfModeCombo->setCurrentIndex(pIdx);
    const int cIdx = m_cachePolicyCombo->findData(static_cast<int>(cfg.cachePolicy));
    if (cIdx >= 0) m_cachePolicyCombo->setCurrentIndex(cIdx);
    m_glowCheck->setChecked(cfg.enableMicroGlow);

    const bool okCal = QFileInfo::exists(cfg.calibredbExe()) && QFileInfo::exists(cfg.ebookConvertExe());
    const bool okKg = QFileInfo::exists(AppConfig::resolveKindlegenPath(cfg.kindlegenPath));
    const bool okDb = QFileInfo::exists(QDir(cfg.calibreLibraryPath).filePath(QStringLiteral("metadata.db")));
    const bool okPdf = !AppConfig::resolvePdfCropScript().isEmpty();

    m_healthLabel->setText(
        QStringLiteral("依赖体检：Calibre CLI [%1] · metadata.db [%2] · KindleGen [%3] · PDF切边 [%4]")
            .arg(okCal ? QStringLiteral("正常") : QStringLiteral("缺失"),
                 okDb ? QStringLiteral("正常") : QStringLiteral("未找到"),
                 okKg ? QStringLiteral("正常") : QStringLiteral("缺失"),
                 okPdf ? QStringLiteral("就绪") : QStringLiteral("原样直传")));

    populateFontsSummary(cfg.fontsDir);
}

void DeviceToolboxView::populateFontsSummary(const QString& fontsDir) {
    m_availableFonts.clear();
    QDir d(fontsDir);
    if (d.exists()) {
        const auto files = d.entryInfoList({QStringLiteral("*.ttf"), QStringLiteral("*.ttc"), QStringLiteral("*.otf")},
                                           QDir::Files, QDir::Name);
        QStringList names;
        qint64 totalBytes = 0;
        for (const auto& fi : files) {
            m_availableFonts.append(fi.absoluteFilePath());
            names.append(fi.fileName());
            totalBytes += fi.size();
        }
        if (!names.isEmpty()) {
            m_fontInfoLabel->setText(
                QStringLiteral("已就绪 %1 款中文字体（共 %2 MB，位于 %3）：\n%4")
                    .arg(names.size())
                    .arg(totalBytes / 1048576.0, 0, 'f', 1)
                    .arg(fontsDir, names.join(QStringLiteral("、"))));
            return;
        }
    }
    m_fontInfoLabel->setText(QStringLiteral("字体目录暂无字体文件（%1）。可将 .ttf/.ttc 字体放入该目录后一键推送。").arg(fontsDir));
}

} // namespace inkdesk
