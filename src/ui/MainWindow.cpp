#include "ui/MainWindow.h"
#include "core/device/ShellMtpTransport.h"
#include "core/device/WpdTransport.h"
#include "core/library/MangaSourceScanner.h"
#include "core/library/MetadataCleaner.h"
#include "theme/MdIcons.h"
#include "theme/PaperCanvas.h"
#include "theme/ThemeManager.h"
#include "theme/WindowBackdrop.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QMetaObject>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPointer>
#include <QResizeEvent>
#include <QSet>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent>
#include <algorithm>
#include <utility>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dbt.h>
#endif

namespace inkdesk {

// ============================================================================
// NavItemButton — MD3 soft-pill navigation entry with a crisp vector icon and a
// left accent indicator.
// ============================================================================
NavItemButton::NavItemButton(icons::IconId icon, const QString& label, QWidget* parent)
    : QAbstractButton(parent), m_icon(icon) {
    setText(label);
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFixedHeight(40);
    setAttribute(Qt::WA_Hover, true);
    connect(&ThemeManager::instance(), &ThemeManager::paletteUpdated, this, [this]() {
        if (isVisible()) update();
    });
}

void NavItemButton::setBadgeCount(int count) {
    if (m_badge == count) return;
    m_badge = count;
    update();
}

void NavItemButton::enterEvent(QEnterEvent* event) {
    m_hovered = true;
    update();
    QAbstractButton::enterEvent(event);
}

void NavItemButton::leaveEvent(QEvent* event) {
    m_hovered = false;
    update();
    QAbstractButton::leaveEvent(event);
}

void NavItemButton::paintEvent(QPaintEvent*) {
    const auto& p = ThemeManager::instance().palette();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    const QRectF r = QRectF(rect()).adjusted(0.5, 1.0, -0.5, -1.0);
    QPainterPath path;
    path.addRoundedRect(r, 11, 11);

    if (isChecked()) {
        // MD3 soft tonal pill with a 3px left accent indicator.
        painter.fillPath(path, p.accentSoft);
        const QRectF bar(r.left() + 3.0, r.center().y() - 9.0, 3.0, 18.0);
        QPainterPath barPath;
        barPath.addRoundedRect(bar, 1.5, 1.5);
        painter.fillPath(barPath, p.accentPrimary);
    } else if (m_hovered) {
        QColor hv = p.bgSurfaceHover;
        hv.setAlpha(p.duskFactor > 0.5 ? 180 : 150);
        painter.fillPath(path, hv);
    }

    const QColor fg = isChecked() ? p.accentPrimary : (m_hovered ? p.inkPrimary : p.inkSecondary);

    // Crisp 18px vector glyph, vertically centred in the 40px row.
    const QRectF iconRect(r.left() + 15.0, r.center().y() - 9.0, 18.0, 18.0);
    icons::paint(painter, m_icon, iconRect, fg, 1.7);

    painter.setPen(fg);
    painter.setFont(ThemeManager::uiFont(13, isChecked() ? QFont::DemiBold : QFont::Normal));
    const QRectF textRect(r.left() + 43.0, r.top(), r.width() - 74.0, r.height());
    const QFontMetrics fm(painter.font());
    painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                     fm.elidedText(text(), Qt::ElideRight, static_cast<int>(textRect.width())));

    if (m_badge > 0) {
        const QString bTxt = m_badge > 99 ? QStringLiteral("99+") : QString::number(m_badge);
        const QFont badgeFont = ThemeManager::monoFont(10, QFont::DemiBold);
        const int bw = std::max(20, QFontMetrics(badgeFont).horizontalAdvance(bTxt) + 12);
        const QRectF br(r.right() - bw - 6.0, r.center().y() - 9.0, bw, 18.0);
        QPainterPath bp;
        bp.addRoundedRect(br, 9, 9);
        painter.fillPath(bp, p.accentPrimary);
        painter.setPen(p.accentOnPrimary);
        painter.setFont(badgeFont);
        painter.drawText(br, Qt::AlignCenter, bTxt);
    }
}

// ============================================================================
// MainWindow
// ============================================================================
MainWindow::MainWindow(const AppConfig& config, QWidget* parent)
    : QMainWindow(parent),
      m_config(config),
      m_importIndex(std::make_shared<ImportIndex>(AppConfig::importIndexFilePath())),
      m_calibreRepo(config) {
    setWindowTitle(QStringLiteral("InkDesk - 墨纸书台 (KPW6)"));
    resize(1240, 790);
    setMinimumSize(1024, 660);

    m_indexAvailable = m_importIndex->load() || !QFileInfo::exists(AppConfig::importIndexFilePath());
    m_queue = new JobQueueManager(m_config, m_importIndex.get(), this);

    ThemeManager::instance().setMicroGlowEnabled(m_config.enableMicroGlow);
    ThemeManager::instance().setMode(m_config.themeMode, false);

    buildUi();
    wireSignals();

    // Windows KPW6 hotplug: coalesce a burst of WM_DEVICECHANGE notifications
    // into one automatic (non-user-initiated) device rescan.
    m_deviceHotplugDebounce.setSingleShot(true);
    m_deviceHotplugDebounce.setInterval(1500);
    connect(&m_deviceHotplugDebounce, &QTimer::timeout, this, [this]() {
        if (m_shuttingDown.load()) return;
        refreshDeviceAsync(false);
    });
    m_deviceWatchdog.setSingleShot(true);
    m_deviceWatchdog.setInterval(15000);
    connect(&m_deviceWatchdog, &QTimer::timeout, this, [this]() {
        if (m_shuttingDown.load() || m_deviceWatchdogGen != m_deviceGen.load()) return;
        // Invalidate the stuck scan so a very late result is dropped.
        m_deviceGen.fetch_add(1);
        m_deviceInfo = {};
        m_deviceInfo.error = QStringLiteral("探测超时，请重新连接并解锁设备");
        const bool hadDocuments = !m_deviceDocs.isEmpty();
        m_deviceDocs.clear();
        if (hadDocuments) refreshMangaAsync();
        m_sideDot->setOnline(false);
        m_sideDevTitle->setText(QStringLiteral("KPW6 探测超时"));
        m_sideDevSub->setText(QStringLiteral("请重新插拔后稍候"));
        m_sideDevBar->setValue(0);
        m_toolboxView->setDeviceState(m_deviceInfo, m_deviceDocs);
        updateDashboardMetrics();
        if (m_deviceWatchdogUserInitiated) {
            showToast(QStringLiteral("USB 设备探测超时，请重新插拔 KPW6 或检查数据线"), true);
        }
    });

    WindowBackdrop::applyTitleBarTheme(this, ThemeManager::instance().palette());

    // Non-blocking startup scans (each with its own generation counter).
    QTimer::singleShot(60, this, [this]() {
        if (m_shuttingDown.load()) return;
        refreshCalibreAsync();
        refreshMangaAsync();
        refreshDeviceAsync();
        refreshCacheSizeAsync();
    });
}

MainWindow::~MainWindow() {
    m_shuttingDown.store(true);
    // Invalidate every in-flight scan so no stale result is applied.
    m_calibreGen.fetch_add(1);
    m_mangaGen.fetch_add(1);
    m_deviceGen.fetch_add(1);
    // QObject children normally die after members. Drain the transfer worker
    // while the import index it borrows is still alive.
    delete m_queue;
    m_queue = nullptr;
}

void MainWindow::buildUi() {
    auto* central = new QWidget(this);
    auto* root = new QHBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ------------------------------------------------------------------
    // Left 204px Sunken Paper Navigation Sidebar
    // ------------------------------------------------------------------
    auto* sidebar = new PaperBackgroundWidget(true, central);
    sidebar->setFixedWidth(204);
    auto* sideLy = new QVBoxLayout(sidebar);
    sideLy->setContentsMargins(14, 22, 14, 16);
    sideLy->setSpacing(6);

    // Brand Mark
    auto* brandRow = new QHBoxLayout();
    brandRow->setContentsMargins(8, 0, 0, 0);
    brandRow->setSpacing(8);
    auto* brandGlyph = new GlyphIcon(icons::IconId::Library, 28, sidebar);
    auto* brandTitle = new QLabel(QStringLiteral("InkDesk"), sidebar);
    brandTitle->setFont(ThemeManager::displayFont(22, QFont::DemiBold));
    brandRow->addWidget(brandGlyph, 0, Qt::AlignVCenter);
    brandRow->addWidget(brandTitle, 1);

    auto* brandSub = new QLabel(QStringLiteral("墨纸书台  ·  Kindle Paperwhite"), sidebar);
    brandSub->setFont(ThemeManager::uiFont(11));
    brandSub->setContentsMargins(8, 0, 0, 14);
    // Semantic tone recolouring is owned by the cached global QSS.
    brandSub->setProperty("tone", QStringLiteral("muted"));

    sideLy->addLayout(brandRow);
    sideLy->addWidget(brandSub);

    const QVector<QPair<icons::IconId, QString>> navSpec = {
        {icons::IconId::Dashboard, QStringLiteral("书台概览")},
        {icons::IconId::Library, QStringLiteral("Calibre 主库")},
        {icons::IconId::Manga, QStringLiteral("漫源与原档")},
        {icons::IconId::Queue, QStringLiteral("转换与传输")},
        {icons::IconId::Toolbox, QStringLiteral("设备与工具箱")},
        {icons::IconId::Quote, QStringLiteral("书摘整理")},
        {icons::IconId::Statistics, QStringLiteral("实时统计")}
    };
    for (int i = 0; i < navSpec.size(); ++i) {
        auto* btn = new NavItemButton(navSpec[i].first, navSpec[i].second, sidebar);
        btn->setChecked(i == 0);
        connect(btn, &QAbstractButton::clicked, this, [this, i]() { switchToPage(i); });
        m_navButtons.append(btn);
        sideLy->addWidget(btn);
    }

    sideLy->addStretch();

    // KPW6 Live Capsule Card at Sidebar Bottom
    auto* devCapsule = new GlowCard(sidebar);
    devCapsule->setRadius(10);
    auto* capLy = new QVBoxLayout(devCapsule);
    capLy->setContentsMargins(12, 10, 12, 10);
    capLy->setSpacing(6);

    auto* capTop = new QHBoxLayout();
    capTop->setSpacing(6);
    m_sideDot = new BreathingDot(devCapsule);
    m_sideDevTitle = new QLabel(QStringLiteral("KPW6 检测中"), devCapsule);
    m_sideDevTitle->setFont(ThemeManager::uiFont(12, QFont::DemiBold));
    capTop->addWidget(m_sideDot);
    capTop->addWidget(m_sideDevTitle, 1);

    m_sideDevSub = new QLabel(QStringLiteral("等待 USB 连接"), devCapsule);
    m_sideDevSub->setFont(ThemeManager::monoFont(10));
    m_sideDevBar = new LuminousProgressBar(devCapsule);
    m_sideDevBar->setBarHeight(4);
    m_sideDevBar->setUseSageAccent(true);

    capLy->addLayout(capTop);
    capLy->addWidget(m_sideDevSub);
    capLy->addWidget(m_sideDevBar);
    connect(devCapsule, &GlowCard::clicked, this, [this]() { switchToPage(4); });

    sideLy->addWidget(devCapsule);
    sideLy->addSpacing(8);

    auto* themePill = new ThemeTogglePill(sidebar);
    sideLy->addWidget(themePill);

    // Subtle 1px hairline divider between sidebar & canvas
    auto* divider = new QWidget(central);
    divider->setFixedWidth(1);
    divider->setAutoFillBackground(true);
    auto syncDiv = [divider]() {
        QPalette pal = divider->palette();
        pal.setColor(QPalette::Window, ThemeManager::instance().palette().hairlineStrong);
        divider->setPalette(pal);
    };
    syncDiv();
    connect(&ThemeManager::instance(), &ThemeManager::paletteUpdated, divider, syncDiv);

    // ------------------------------------------------------------------
    // Right Main Paper Canvas + Slide Detail Drawer
    // ------------------------------------------------------------------
    m_mainCanvas = new PaperBackgroundWidget(false, central);
    auto* canvasLy = new QHBoxLayout(m_mainCanvas);
    canvasLy->setContentsMargins(0, 0, 0, 0);
    canvasLy->setSpacing(0);

    m_stack = new QStackedWidget(m_mainCanvas);
    // Hidden pages must not force the window to grow when the drawer opens.
    m_stack->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    m_dashboard = new DashboardView(m_stack);
    m_calibreView = new CalibreLibraryView(m_stack);
    m_mangaView = new MangaSourcesView(m_stack);
    m_mangaView->setQualityPreset(m_config.mangaQuality);
    m_queueView = new QueueView(m_queue, m_stack);
    m_toolboxView = new DeviceToolboxView(m_stack);
    m_toolboxView->loadConfig(m_config);
    m_clippingsView = new ClippingsView(m_stack);
    m_statistics = new StatisticsView(m_queue, m_stack);

    m_stack->addWidget(m_dashboard);
    m_stack->addWidget(m_calibreView);
    m_stack->addWidget(m_mangaView);
    m_stack->addWidget(m_queueView);
    m_stack->addWidget(m_toolboxView);
    m_stack->addWidget(m_clippingsView);
    m_stack->addWidget(m_statistics);

    m_drawer = new BookDetailDrawer(m_mainCanvas);
    m_drawer->setVisible(false);

    canvasLy->addWidget(m_stack, 1);
    canvasLy->addWidget(m_drawer);

    root->addWidget(sidebar);
    root->addWidget(divider);
    root->addWidget(m_mainCanvas, 1);

    setCentralWidget(central);

    // Floating snackbar, docked to the bottom-centre of the content area.
    m_toast = new ToastBanner(m_mainCanvas);
    m_toast->hide();

    // Drawer width animation (200ms OutCubic, instant when micro-glow is off).
    m_drawerAnim = new QVariantAnimation(this);
    m_drawerAnim->setDuration(200);
    m_drawerAnim->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_drawerAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        if (!m_drawer) return;
        m_drawer->setAnimatedWidth(v.toInt());
        repositionToast();
    });
    connect(m_drawerAnim, &QVariantAnimation::finished, this, [this]() {
        if (!m_drawer) return;
        if (m_drawer->width() <= 1) m_drawer->setVisible(false);
        repositionToast();
    });
}

void MainWindow::wireSignals() {
    connect(&ThemeManager::instance(), &ThemeManager::modeChanged, this, [this](ThemeMode m) {
        m_config.themeMode = m;
        if (!qApp->property("inkdeskSmokeMode").toBool() && !m_config.save())
            showToast(QStringLiteral("主题已切换，但无法保存到配置文件"), true);
        WindowBackdrop::applyTitleBarTheme(this, ThemeManager::instance().palette());
    });

    // Dashboard — metric cards navigate straight to their page.
    connect(m_statistics, &StatisticsView::navigateToPage, this, &MainWindow::switchToPage);
    connect(&m_libraryWatch, &LibraryWatch::booksChanged, this, [this]() { refreshCalibreAsync(); });
    connect(&m_libraryWatch, &LibraryWatch::mangaChanged, this, [this]() { refreshMangaAsync(); });
    connect(m_stack, &QStackedWidget::currentChanged, this, [this]() {
        if (qApp->property("inkdeskSmokeMode").toBool()) return;
        if (m_stack->currentWidget() != m_statistics) {
            m_libraryWatch.stop();
            return;
        }
        m_libraryWatch.start(m_config.calibreLibraryPath, m_mangaFolders);
        // Catch changes made while this page was hidden, then rely on notifications.
        refreshCalibreAsync();
        refreshMangaAsync();
        refreshCacheSizeAsync();
    });
    connect(m_statistics, &StatisticsView::refreshRequested, this, [this]() {
        refreshCalibreAsync();
        refreshMangaAsync();
        refreshCacheSizeAsync();
        if (!m_deviceWatchdog.isActive() && !m_queue->activeCount()) refreshDeviceAsync();
    });
    connect(m_dashboard, &DashboardView::navigateToPage, this, &MainWindow::switchToPage);
    connect(m_dashboard, &DashboardView::quickSendPathsRequested, this, &MainWindow::handleQuickSendPaths);
    connect(m_dashboard, &DashboardView::quickAddToCalibreRequested, this, &MainWindow::handleAddToCalibre);

    // Calibre Library & Drawer
    connect(m_calibreView, &CalibreLibraryView::refreshRequested, this, [this]() { refreshCalibreAsync(true); });
    connect(m_calibreView, &CalibreLibraryView::addBooksRequested, this, &MainWindow::handleAddToCalibre);
    connect(m_calibreView, &CalibreLibraryView::sendBooksRequested, this, [this](const QVector<BookRecord>& books) {
        handleSendCalibreBooks(books, false);
    });
    connect(m_calibreView, &CalibreLibraryView::batchCleanRequested, this, &MainWindow::handleBatchClean);
    connect(m_calibreView, &CalibreLibraryView::bookSelected, this, [this](const BookRecord& book) {
        m_drawer->setBook(book);
        setDrawerOpen(true, true);
    });
    connect(m_drawer, &BookDetailDrawer::closeRequested, this, [this]() { setDrawerOpen(false, true); });
    connect(m_drawer, &BookDetailDrawer::saveMetadataRequested, this,
            [this](qint64 id, const QString& title, const QString& authors,
                   const QString& series, double idx, const QStringList& tags) {
                m_drawer->setSaving(true);
                showToast(QStringLiteral("正在后台保存元数据…"));
                const AppConfig cfg = m_config;
                QPointer<MainWindow> self(this);
                // Serialized on the Calibre write queue so the GUI thread never
                // blocks on calibredb.exe and writes never overlap.
                m_calibreWriteQueue.enqueue([self, cfg, id, title, authors,
                                             series, idx, tags]() {
                    CalibreRepository repo(cfg);
                    const auto r = repo.updateMetadata(id, title, authors, series, idx, tags);
                    if (auto* app = QCoreApplication::instance()) {
                        QMetaObject::invokeMethod(app, [self, r, id, title]() {
                            if (!self || self->m_shuttingDown.load()) return;
                            self->m_drawer->setSaving(false);
                            if (!r.ok) {
                                self->m_dashboard->appendLog(
                                    QStringLiteral("保存元数据失败：%1").arg(r.message));
                                self->showToast(QStringLiteral("保存元数据失败：%1").arg(r.message), true);
                            } else {
                                self->m_dashboard->appendLog(
                                    QStringLiteral("已更新 Calibre 书目 #%1 元数据：%2").arg(id).arg(title));
                                self->showToast(QStringLiteral("元数据已保存：#%1 %2").arg(id).arg(title));
                                self->refreshCalibreAsync();
                            }
                        }, Qt::QueuedConnection);
                    }
                });
            });
    connect(m_drawer, &BookDetailDrawer::sendToKindleRequested, this,
            [this](const BookRecord& b, bool vertOverride) {
                handleSendCalibreBooks({b}, vertOverride);
            });

    // Manga Sources
    connect(m_mangaView, &MangaSourcesView::rescanRequested, this, [this]() { refreshMangaAsync(true); });
    connect(m_mangaView, &MangaSourcesView::sendVolumesRequested, this, &MainWindow::handleSendMangaVolumes);

    // Device & Toolbox
    connect(m_toolboxView, &DeviceToolboxView::refreshDeviceRequested, this, [this]() { refreshDeviceAsync(true); });
    connect(m_toolboxView, &DeviceToolboxView::deleteDeviceFilesRequested, this, &MainWindow::handleDeleteDeviceFiles);
    connect(m_toolboxView, &DeviceToolboxView::deployFontsRequested, this, &MainWindow::handleDeployFonts);
    connect(m_toolboxView, &DeviceToolboxView::exportCollectionGuideRequested, this, &MainWindow::handleExportCollectionGuide);
    connect(m_toolboxView, &DeviceToolboxView::toastRequested, this, &MainWindow::showToast);
    connect(m_toolboxView, &DeviceToolboxView::configSaved, this, [this](const AppConfig& next) {
        AppConfig updated = next;
        updated.themeMode = ThemeManager::instance().mode();
        if (!updated.save()) {
            showToast(QStringLiteral("配置保存失败，请检查目录权限与磁盘空间"), true);
            return;
        }
        m_config = updated;
        m_toolboxView->loadConfig(m_config);
        m_calibreRepo.setConfig(m_config);
        m_queue->updateConfig(m_config);
        ThemeManager::instance().setMicroGlowEnabled(m_config.enableMicroGlow);
        m_dashboard->appendLog(QStringLiteral("已保存配置并重新加载书库。"));
        showToast(QStringLiteral("配置已保存并生效"));
        refreshCacheSizeAsync();
        refreshCalibreAsync();
        refreshMangaAsync();
    });

    // Queue & Clippings signals
    connect(m_queueView, &QueueView::toastRequested, this, &MainWindow::showToast);
    connect(m_clippingsView, &ClippingsView::toastRequested, this, &MainWindow::showToast);
    connect(m_queue, &JobQueueManager::jobUpdated, this, [this](const JobItem& item) {
        if (item.status != JobStatus::Completed || !item.transferToKindle) return;
        m_transferChangedDevice = true;
        if (item.route == JobRoute::FontDeploy) return;
        // Reflect a successful upload immediately, without rescanning the source
        // tree or probing the device for every volume in a batch.
        for (auto& group : m_mangaGroups) {
            for (auto& volume : group.volumes) {
                if (!volume.imported && (volume.relativeKey == item.sourceKey ||
                    volume.sourcePath == item.sourcePath ||
                    volume.outputFileName.compare(item.outputFileName, Qt::CaseInsensitive) == 0)) {
                    volume.imported = true;
                    ++group.importedCount;
                }
            }
        }
        m_statistics->setManga(MangaStats::from(m_mangaGroups), m_indexAvailable);
    });
    connect(m_queue, &JobQueueManager::queueStatsChanged, this, [this](int active, int, int) {
        if (m_navButtons.size() > 3) m_navButtons[3]->setBadgeCount(active);
        updateDashboardMetrics();
        // A completed/cancelled batch can change cache usage; measure again
        // only when the queue has drained so we never scan during work.
        if (active == 0) refreshCacheSizeAsync();
        if (active == 0 && std::exchange(m_transferChangedDevice, false)) refreshDeviceAsync();
    });
    connect(m_queue, &JobQueueManager::cacheChanged, this, &MainWindow::refreshCacheSizeAsync);
    connect(m_queue, &JobQueueManager::logMessage, this, [this](const QString& msg) {
        m_dashboard->appendLog(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss ")) + msg);
    });
}

void MainWindow::showToast(const QString& text, bool isError) {
    if (!m_toast || text.isEmpty()) return;
    m_toast->showMessage(text, isError);
    repositionToast();
}

void MainWindow::repositionToast() {
    if (!m_toast || !m_mainCanvas || !m_stack) return;
    m_toast->resize(m_toast->sizeHint());
    const QPoint origin = m_stack->mapTo(m_mainCanvas, QPoint(0, 0));
    const int margin = 26;
    const int x = origin.x() + (m_stack->width() - m_toast->width()) / 2;
    const int y = m_mainCanvas->height() - m_toast->height() - margin;
    m_toast->move(std::max(margin, x), std::max(margin, y));
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    repositionToast();
}

void MainWindow::setDrawerOpen(bool open, bool animate) {
    if (!m_drawer || !m_drawerAnim) return;
    if (!open && !m_drawer->isVisible()) return;

    const bool smooth = animate && ThemeManager::instance().microGlowEnabled();
    const int from = m_drawer->isVisible() ? m_drawer->width() : 0;
    const int to = open ? kDrawerWidth : 0;

    m_drawerAnim->stop();

    if (!smooth) {
        m_drawer->setAnimatedWidth(to);
        m_drawer->setVisible(open);
        repositionToast();
        return;
    }

    if (open && !m_drawer->isVisible()) {
        m_drawer->setAnimatedWidth(0);
        m_drawer->setVisible(true);
    }
    m_drawerAnim->setStartValue(from);
    m_drawerAnim->setEndValue(to);
    m_drawerAnim->start();
}

void MainWindow::switchToPage(int index) {
    if (!m_stack || index < 0 || index >= m_stack->count()) return;
    // Plain, instant index switch: no QGraphicsEffect on stacked views, so
    // child widgets are never clipped or flickered during the swap.
    m_stack->setCurrentIndex(index);
    m_stack->update();
    for (int i = 0; i < m_navButtons.size(); ++i) {
        m_navButtons[i]->setChecked(i == index);
    }
    if (index != 1) setDrawerOpen(false, true);
    repositionToast();
}

// ---------------------------------------------------------------------------
// Scans: each one owns an independent generation counter so a Manga or Device
// scan can never invalidate a concurrently running Calibre load (the old single
// shared counter caused "0 books" at startup).
// ---------------------------------------------------------------------------
void MainWindow::refreshCalibreAsync(bool userInitiated) {
    if (m_shuttingDown.load()) return;
    const quint64 gen = ++m_calibreGen;
    const AppConfig cfg = m_config;
    QPointer<MainWindow> self(this);

    (void)QtConcurrent::run([self, cfg, gen, userInitiated]() {
        CalibreRepository repo(cfg);
        QString err;
        auto books = repo.loadBooks(&err);
        const auto stats = BookStats::from(books);
        QMetaObject::invokeMethod(qApp, [self, gen, userInitiated, books = std::move(books), stats, err]() {
            if (!self || self->m_shuttingDown.load()) return;
            if (gen != self->m_calibreGen.load()) return; // superseded by a newer scan
            self->m_statistics->setBooks(stats, err);
            self->m_calibreBooks = books;
            if (!err.isEmpty()) {
                self->m_dashboard->appendLog(QStringLiteral("Calibre 加载提示：%1").arg(err));
            } else {
                self->m_dashboard->appendLog(QStringLiteral("已载入 Calibre 主库：%1 本书").arg(self->m_calibreBooks.size()));
            }
            self->m_calibreView->setBooks(self->m_calibreBooks);
            self->updateDashboardMetrics();
            if (userInitiated) {
                self->showToast(err.isEmpty()
                                    ? QStringLiteral("书库已刷新：%1 本书").arg(self->m_calibreBooks.size())
                                    : QStringLiteral("书库刷新有提示：%1").arg(err),
                                !err.isEmpty());
            }
        }, Qt::QueuedConnection);
    });
}

void MainWindow::refreshMangaAsync(bool userInitiated) {
    if (m_shuttingDown.load()) return;
    const quint64 gen = ++m_mangaGen;
    const QStringList dirs = m_config.mangaSourceDirs;
    QSet<QString> devLower;
    for (const auto& d : m_deviceDocs) devLower.insert(d.name.toLower());
    const auto index = m_importIndex;
    QPointer<MainWindow> self(this);

    (void)QtConcurrent::run([self, index, dirs, devLower, gen, userInitiated]() {
        QStringList folders;
        auto groups = MangaSourceScanner::scanDirectories(dirs, index.get(), devLower, &folders);
        QMetaObject::invokeMethod(qApp, [self, gen, userInitiated, groups = std::move(groups), folders]() {
            if (!self || self->m_shuttingDown.load()) return;
            if (gen != self->m_mangaGen.load()) return;
            self->m_mangaGroups = groups;
            self->m_mangaFolders = folders;
            self->m_libraryWatch.setMangaFolders(folders);
            self->m_statistics->setManga(MangaStats::from(groups), self->m_indexAvailable);
            self->m_mangaView->setSeriesGroups(self->m_mangaGroups);
            self->updateDashboardMetrics();
            if (userInitiated) {
                self->showToast(QStringLiteral("漫源已重扫：%1 系列").arg(self->m_mangaGroups.size()));
            }
        }, Qt::QueuedConnection);
    });
}

bool MainWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result) {
#ifdef Q_OS_WIN
    if (eventType == QByteArrayLiteral("windows_generic_MSG") && message) {
        const auto* msg = static_cast<const MSG*>(message);
        if (msg->message == WM_DEVICECHANGE) {
            switch (msg->wParam) {
            case DBT_DEVICEARRIVAL:
            case DBT_DEVICEREMOVECOMPLETE:
            case DBT_DEVNODES_CHANGED:
                if (!m_shuttingDown.load()) m_deviceHotplugDebounce.start();
                break;
            default:
                break;
            }
        }
    }
#else
    Q_UNUSED(eventType);
    Q_UNUSED(message);
#endif
    return QMainWindow::nativeEvent(eventType, message, result);
}

void MainWindow::refreshDeviceAsync(bool userInitiated) {
    if (m_shuttingDown.load()) return;
    const quint64 gen = ++m_deviceGen;
    QPointer<MainWindow> self(this);

    // 15s watchdog: a hung WPD/MTP probe must never leave the UI stuck in an
    // unknown state. On expiry the late result is invalidated and the user is
    // told to replug the cable (only for user-initiated scans, to avoid toast
    // spam on every background hotplug rescan).
    m_deviceWatchdog.stop();
    m_deviceWatchdogGen = gen;
    m_deviceWatchdogUserInitiated = userInitiated;
    m_deviceWatchdog.start();

    (void)QtConcurrent::run([self, gen, userInitiated]() {
        WpdTransport wpd;
        DeviceInfo info = wpd.probeDevice();
        QVector<DeviceFile> docs;
        if (info.connected) {
            docs = wpd.listDocuments();
        } else {
            ShellMtpTransport sh;
            DeviceInfo fb = sh.probeDevice();
            if (fb.connected) {
                info = fb;
                docs = sh.listDocuments();
            }
        }
        QMetaObject::invokeMethod(qApp, [self, gen, userInitiated, info, docs = std::move(docs)]() {
            if (!self || self->m_shuttingDown.load()) return;
            if (gen != self->m_deviceGen.load()) return;
            // The probe landed in time; disarm the 15s watchdog.
            self->m_deviceWatchdog.stop();
            self->m_deviceInfo = info;
            const bool documentsChanged = !std::equal(docs.cbegin(), docs.cend(),
                self->m_deviceDocs.cbegin(), self->m_deviceDocs.cend(),
                [](const DeviceFile& a, const DeviceFile& b) { return a.name == b.name; });
            self->m_deviceDocs = docs;
            // A matching document also counts as imported. Reconcile after a
            // hotplug or transfer, including a probe that finished after startup.
            if (documentsChanged) self->refreshMangaAsync();

            self->m_sideDot->setOnline(info.connected);
            if (info.connected) {
                const double freeGb = info.freeBytes / 1073741824.0;
                const double totalGb = std::max(0.1, info.totalBytes / 1073741824.0);
                const int usedPct = std::clamp(static_cast<int>((1.0 - freeGb / totalGb) * 100.0), 0, 100);
                self->m_sideDevTitle->setText(QStringLiteral("KPW6 已连接"));
                self->m_sideDevSub->setText(QStringLiteral("余 %1 / %2 GB").arg(freeGb, 0, 'f', 1).arg(totalGb, 0, 'f', 1));
                self->m_sideDevBar->setValue(usedPct);
            } else {
                self->m_sideDevTitle->setText(QStringLiteral("KPW6 未连接"));
                self->m_sideDevSub->setText(QStringLiteral("插线解锁后点击刷新"));
                self->m_sideDevBar->setValue(0);
            }

            self->m_toolboxView->setDeviceState(self->m_deviceInfo, self->m_deviceDocs);
            self->updateDashboardMetrics();
            if (userInitiated) {
                self->showToast(info.connected
                                    ? QStringLiteral("KPW6 已连接 · 在机 %1 项").arg(self->m_deviceDocs.size())
                                    : QStringLiteral("未检测到 KPW6，请连接 USB 并解锁屏幕"),
                                !info.connected);
            }
        }, Qt::QueuedConnection);
    });
}

void MainWindow::updateDashboardMetrics() {
    m_statistics->setStorage(m_deviceInfo, m_cachedCacheBytes);
    int totalVols = 0;
    for (const auto& g : m_mangaGroups) totalVols += g.volumes.size();
    m_dashboard->updateMetrics(
        m_calibreBooks.size(),
        m_mangaGroups.size(),
        totalVols,
        m_deviceInfo,
        m_deviceDocs.size(),
        m_cachedCacheBytes, m_config.cachePolicy);
}

void MainWindow::refreshCacheSizeAsync() {
    if (m_shuttingDown.load() || !m_queue) return;

    if (m_cacheSizeBusy) {
        // Coalesce: one more scan after the current one if a purge / batch
        // completion arrived mid-scan.
        m_cacheSizePending = true;
        return;
    }

    m_cacheSizeBusy = true;
    m_cacheSizePending = false;
    const QString cacheDir = m_config.cacheDir;
    QPointer<MainWindow> self(this);

    (void)QtConcurrent::run([self, cacheDir]() {
        const qint64 bytes = JobQueueManager::cacheSizeBytes(cacheDir);
        // Never dereference `self` on the worker thread: marshal back via the
        // application object and re-check liveness on the GUI thread only.
        if (auto* app = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(app, [self, bytes]() {
                if (!self || self->m_shuttingDown.load()) return;
                self->m_cachedCacheBytes = bytes;
                self->m_cacheSizeBusy = false;
                self->updateDashboardMetrics();
                if (self->m_cacheSizePending) {
                    self->m_cacheSizePending = false;
                    self->refreshCacheSizeAsync();
                }
            }, Qt::QueuedConnection);
        }
    });
}

void MainWindow::handleQuickSendPaths(const QStringList& paths) {
    bool hasDir = false;
    QStringList files;
    for (const QString& p : paths) {
        QFileInfo fi(p);
        if (fi.isDir()) { hasDir = true; break; }
    }

    if (!hasDir) {
        // Fast path: files only — keep the old synchronous enumeration.
        for (const QString& p : paths) {
            QFileInfo fi(p);
            if (fi.isFile()) files.append(p);
        }
        finishQuickSend(files);
        return;
    }

    // Slow path: at least one directory — recursive QDirIterator must never
    // run on the GUI thread (huge trees freeze the interface).
    showToast(QStringLiteral("正在扫描所选目录…"));
    QPointer<MainWindow> self(this);
    const QStringList local = paths;
    (void)QtConcurrent::run([self, local]() {
        QStringList found;
        for (const QString& p : local) {
            QFileInfo fi(p);
            if (fi.isDir()) {
                QDirIterator it(p, {QStringLiteral("*.epub"), QStringLiteral("*.pdf"),
                                    QStringLiteral("*.cbz"), QStringLiteral("*.mobi"), QStringLiteral("*.azw3")},
                                QDir::Files, QDirIterator::Subdirectories);
                while (it.hasNext()) found.append(it.next());
            } else if (fi.isFile()) {
                found.append(p);
            }
        }
        if (auto* app = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(app, [self, found]() {
                if (!self || self->m_shuttingDown.load()) return;
                self->finishQuickSend(found);
            }, Qt::QueuedConnection);
        }
    });
}

void MainWindow::finishQuickSend(const QStringList& files) {
    if (files.isEmpty()) {
        showToast(QStringLiteral("未找到可转换的书籍文件"), true);
        return;
    }

    QVector<JobItem> batch;
    for (const QString& f : files) {
        QFileInfo fi(f);
        const QString ext = fi.suffix().toLower();
        const QString parentDir = fi.dir().dirName();
        const ParsedVolumeInfo parsed = MetadataCleaner::parseVolumeInfo({}, fi.fileName(), parentDir);

        JobItem job;
        job.sourcePath = f;
        job.sourceKey = f.toLower();
        job.transferToKindle = true;

        if (ext == QStringLiteral("pdf")) {
            job.route = JobRoute::PdfDocument;
            job.title = MetadataCleaner::cleanBookTitle(fi.completeBaseName());
            job.outputFileName = MetadataCleaner::sanitizeFileName(job.title) + QStringLiteral(".pdf");
            job.convertReq.sourcePath = f;
            job.convertReq.title = job.title;
            job.convertReq.pdfMode = m_config.pdfMode;
        } else if (ext == QStringLiteral("cbz") || parsed.isMangaPattern) {
            job.route = JobRoute::MangaFixedLayout;
            job.title = parsed.normalizedTitle;
            job.outputFileName = MetadataCleaner::sanitizeFileName(job.title) + QStringLiteral(".azw3");
            job.convertReq.sourcePath = f;
            job.convertReq.title = job.title;
            job.convertReq.series = parsed.series;
            job.convertReq.seriesIndex = parsed.volumeIndex;
            job.convertReq.tag = QStringLiteral("漫畫");
            job.convertReq.mangaJpegQuality = static_cast<int>(m_config.mangaQuality);
        } else {
            job.route = JobRoute::BookReflowable;
            QString auth;
            job.title = MetadataCleaner::cleanBookTitle(fi.completeBaseName(), &auth);
            job.outputFileName = MetadataCleaner::sanitizeFileName(job.title) + QStringLiteral(".azw3");
            job.convertReq.sourcePath = f;
            job.convertReq.title = job.title;
            job.convertReq.author = auth;
            job.convertReq.verticalLayout = MetadataCleaner::isLikelyVerticalTitle(job.title, {});
            job.convertReq.tag = QStringLiteral("文字書");
        }
        batch.append(std::move(job));
    }

    const int n = batch.size();
    m_queue->enqueueBatch(batch);
    m_dashboard->appendLog(QStringLiteral("已提交 %1 个文件至转换队列").arg(n));
    showToast(QStringLiteral("已加入转换队列：%1 个文件").arg(n));
    switchToPage(3);
}

void MainWindow::handleAddToCalibre(const QStringList& paths) {
    if (paths.isEmpty()) return;
    showToast(QStringLiteral("正在后台入库 %1 本书籍…").arg(paths.size()));
    QPointer<MainWindow> self(this);
    const AppConfig cfg = m_config;
    const QStringList local = paths;
    // The addBook loop spawns one calibredb.exe per book; run it serially on
    // the write queue so the GUI stays responsive and SQLite never locks.
    m_calibreWriteQueue.enqueue([self, cfg, local]() {
        CalibreRepository repo(cfg);
        int ok = 0;
        QStringList errs;
        for (const QString& p : local) {
            QFileInfo fi(p);
            QString author;
            const QString title = MetadataCleaner::cleanBookTitle(fi.completeBaseName(), &author);
            BookRecord probe;
            probe.title = title;
            probe.formats.append({fi.suffix().toUpper(), p, fi.size()});
            const QString tag = MetadataCleaner::normalizeMainTag(probe);
            const auto r = repo.addBook(p, title, author, {}, -1.0, {tag});
            if (r.ok) ++ok;
            else errs.append(QStringLiteral("%1: %2").arg(fi.fileName(), r.message));
        }
        const int total = local.size();
        if (auto* app = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(app, [self, ok, total, errs]() {
                if (!self || self->m_shuttingDown.load()) return;
                self->m_dashboard->appendLog(
                    QStringLiteral("Calibre 入库完成：成功 %1，失败 %2").arg(ok).arg(errs.size()));
                if (!errs.isEmpty()) {
                    self->showToast(QStringLiteral("入库部分失败：成功 %1 / 失败 %2").arg(ok).arg(errs.size()), true);
                    QMessageBox::warning(self, QStringLiteral("部分书籍入库失败"), errs.join(QLatin1Char('\n')));
                } else {
                    self->showToast(QStringLiteral("已入库 Calibre：%1 本").arg(ok));
                }
                self->refreshCalibreAsync();
            }, Qt::QueuedConnection);
        }
    });
}

void MainWindow::handleSendCalibreBooks(const QVector<BookRecord>& books, bool forceVertical) {
    QVector<JobItem> batch;
    for (const auto& b : books) {
        const QString src = b.primaryFilePath();
        if (src.isEmpty() || !QFileInfo::exists(src)) continue;
        const QString ext = QFileInfo(src).suffix().toLower();

        JobItem job;
        job.title = b.title;
        job.sourcePath = src;
        job.sourceKey = QStringLiteral("calibre:%1").arg(b.calibreId);
        job.transferToKindle = true;

        if (ext == QStringLiteral("pdf")) {
            job.route = JobRoute::PdfDocument;
            job.outputFileName = MetadataCleaner::sanitizeFileName(b.title) + QStringLiteral(".pdf");
            job.convertReq.sourcePath = src;
            job.convertReq.title = b.title;
            job.convertReq.pdfMode = m_config.pdfMode;
        } else if (b.primaryCategoryTag() == QStringLiteral("漫畫") && ext == QStringLiteral("epub")) {
            job.route = JobRoute::MangaFixedLayout;
            job.outputFileName = MetadataCleaner::sanitizeFileName(b.title) + QStringLiteral(".azw3");
            job.convertReq.sourcePath = src;
            job.convertReq.title = b.title;
            job.convertReq.author = b.authors;
            job.convertReq.series = b.series;
            job.convertReq.seriesIndex = b.series.isEmpty() ? -1 : static_cast<int>(b.seriesIndex);
            job.convertReq.tag = QStringLiteral("漫畫");
            job.convertReq.mangaJpegQuality = static_cast<int>(m_config.mangaQuality);
        } else {
            job.route = JobRoute::BookReflowable;
            job.outputFileName = MetadataCleaner::sanitizeFileName(b.title) + QStringLiteral(".azw3");
            job.convertReq.sourcePath = src;
            job.convertReq.title = b.title;
            job.convertReq.author = b.authors;
            job.convertReq.series = b.series;
            job.convertReq.seriesIndex = b.series.isEmpty() ? -1 : static_cast<int>(b.seriesIndex);
            job.convertReq.tag = b.primaryCategoryTag();
            job.convertReq.verticalLayout = forceVertical || b.verticalLayout;
        }
        batch.append(std::move(job));
    }
    if (batch.isEmpty()) {
        showToast(QStringLiteral("所选书目没有可转换的源文件"), true);
        return;
    }
    const int n = batch.size();
    m_queue->enqueueBatch(batch);
    m_dashboard->appendLog(QStringLiteral("已将 %1 本 Calibre 书目提交至队列").arg(n));
    showToast(QStringLiteral("已提交 %1 本书至转换队列").arg(n));
    switchToPage(3);
}

void MainWindow::handleSendMangaVolumes(const QVector<MangaVolumeItem>& volumes, int jpegQuality, bool transferToKindle) {
    QVector<JobItem> batch;
    for (const auto& v : volumes) {
        JobItem job;
        job.title = v.displayTitle;
        job.sourcePath = v.sourcePath;
        job.sourceKey = v.relativeKey;
        job.outputFileName = v.outputFileName;
        job.transferToKindle = transferToKindle;

        if (v.isPdf) {
            job.route = JobRoute::PdfDocument;
            job.convertReq.sourcePath = v.sourcePath;
            job.convertReq.title = v.displayTitle;
            job.convertReq.pdfMode = m_config.pdfMode;
        } else if (v.isManga) {
            job.route = JobRoute::MangaFixedLayout;
            job.convertReq.sourcePath = v.sourcePath;
            job.convertReq.title = v.displayTitle;
            job.convertReq.author = v.author;
            job.convertReq.series = v.seriesName;
            job.convertReq.seriesIndex = v.volumeIndex;
            job.convertReq.tag = QStringLiteral("漫畫");
            job.convertReq.mangaJpegQuality = jpegQuality;
        } else {
            job.route = JobRoute::BookReflowable;
            job.convertReq.sourcePath = v.sourcePath;
            job.convertReq.title = v.displayTitle;
            job.convertReq.author = v.author;
            job.convertReq.tag = QStringLiteral("文字書");
        }
        batch.append(std::move(job));
    }
    if (batch.isEmpty()) {
        showToast(QStringLiteral("请先勾选要处理的卷目"), true);
        return;
    }
    const int n = batch.size();
    m_queue->enqueueBatch(batch);
    m_dashboard->appendLog(QStringLiteral("已将 %1 卷漫源提交至队列").arg(n));
    showToast(transferToKindle ? QStringLiteral("已提交 %1 卷漫源，直传 KPW6").arg(n)
                               : QStringLiteral("已提交 %1 卷漫源，仅转码缓存").arg(n));
    switchToPage(3);
}

void MainWindow::handleBatchClean(const QVector<AuditIssue>& issues) {
    if (issues.isEmpty()) return;

    // Heavy Calibre CLI loop runs off the GUI thread; the dialog closes first so
    // the interface never freezes. QPointer-safe + QMetaObject-marshalled back.
    const AppConfig cfg = m_config;
    const QVector<BookRecord> books = m_calibreBooks;
    const QVector<AuditIssue> local = issues;
    QPointer<MainWindow> self(this);

    if (m_toast) showToast(QStringLiteral("正在后台规范 %1 本书的元数据…").arg(local.size()));

    // Runs on the serialized Calibre write queue (never QtConcurrent) so the
    // batch clean cannot overlap a concurrent save/add on the same library.
    m_calibreWriteQueue.enqueue([self, cfg, books, local]() {
        CalibreRepository repo(cfg);
        QSet<qint64> touched;
        int fixed = 0;
        for (const auto& iss : local) {
            if (iss.kind != QStringLiteral("mis_tagged_ln") && iss.kind != QStringLiteral("dirty_title")) continue;
            if (touched.contains(iss.calibreId)) continue;
            touched.insert(iss.calibreId);

            for (const auto& b : books) {
                if (b.calibreId != iss.calibreId) continue;
                QString author = b.authors;
                const QString cleanTitle = MetadataCleaner::cleanBookTitle(b.title, &author);
                const QString normTag = MetadataCleaner::normalizeMainTag(b);
                const auto r = repo.updateMetadata(b.calibreId, cleanTitle, author, b.series, b.seriesIndex, {normTag});
                if (r.ok) ++fixed;
                break;
            }
        }
        QMetaObject::invokeMethod(qApp, [self, fixed, total = local.size()]() {
            if (!self || self->m_shuttingDown.load()) return;
            self->m_dashboard->appendLog(
                QStringLiteral("书库体检批量规范完成：已修正 %1 本书元数据").arg(fixed));
            self->showToast(QStringLiteral("体检清理完成：已修正 %1 / %2 本").arg(fixed).arg(total));
            self->refreshCalibreAsync();
        }, Qt::QueuedConnection);
    });
}

void MainWindow::handleDeleteDeviceFiles(const QStringList& namesOrIds) {
    if (!m_deviceInfo.connected || m_deviceInfo.transportName != QStringLiteral("WPD")) {
        showToast(QStringLiteral("请先连接 KPW6 并使用 WPD 通道刷新文件列表"), true);
        return;
    }
    QPointer<MainWindow> self(this);
    (void)QtConcurrent::run([self, namesOrIds]() {
        WpdTransport wpd;
        int ok = 0;
        QString lastErr;
        for (const QString& target : namesOrIds) {
            if (wpd.deleteDocument(target, &lastErr)) ++ok;
        }
        QMetaObject::invokeMethod(qApp, [self, ok, total = namesOrIds.size(), lastErr]() {
            if (!self || self->m_shuttingDown.load()) return;
            self->m_dashboard->appendLog(QStringLiteral("从 KPW6 移除文件：%1/%2 成功%3")
                                             .arg(ok)
                                             .arg(total)
                                             .arg(lastErr.isEmpty() ? QString() : (QStringLiteral(" (") + lastErr + QLatin1Char(')'))));
            self->showToast(QStringLiteral("设备文件已移除：%1 / %2").arg(ok).arg(total), ok != total);
            self->refreshDeviceAsync();
        }, Qt::QueuedConnection);
    });
}

void MainWindow::handleDeployFonts(const QStringList& fontPaths) {
    QVector<JobItem> batch;
    for (const QString& fp : fontPaths) {
        QFileInfo fi(fp);
        JobItem j;
        j.route = JobRoute::FontDeploy;
        j.title = QStringLiteral("字体：%1").arg(fi.fileName());
        j.sourcePath = fp;
        j.cachedOutputPath = fp;
        j.outputFileName = fi.fileName();
        j.transferToKindle = true;
        batch.append(std::move(j));
    }
    if (batch.isEmpty()) {
        showToast(QStringLiteral("未找到可部署的字体文件"), true);
        return;
    }
    const int n = batch.size();
    m_queue->enqueueBatch(batch);
    showToast(QStringLiteral("已排队部署 %1 款字体至 KPW6").arg(n));
    switchToPage(3);
}

void MainWindow::handleExportCollectionGuide() {
    const QString outPath = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出 KPW6 收藏夹辅助分组清单"),
        QDir::homePath() + QStringLiteral("/KPW6-收藏夹分组清单.md"),
        QStringLiteral("Markdown (*.md)"));
    if (outPath.isEmpty()) return;

    QMap<QString, QStringList> buckets;
    for (const auto& b : m_calibreBooks) {
        const QString cat = b.series.isEmpty()
                                ? QStringLiteral("%1｜单行本").arg(b.primaryCategoryTag())
                                : QStringLiteral("%1｜%2").arg(b.primaryCategoryTag(), b.series);
        buckets[cat].append(b.title);
    }
    for (const auto& g : m_mangaGroups) {
        for (const auto& v : g.volumes) {
            if (v.imported || v.onDevice) {
                buckets[QStringLiteral("漫畫｜%1").arg(g.seriesName)].append(v.displayTitle);
            }
        }
    }

    QFile f(outPath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QTextStream ts(&f);
        ts.setEncoding(QStringConverter::Utf8);
        ts << "# KPW6 收藏夹辅助分组清单\n\n";
        ts << "> 生成时间：" << QDateTime::currentDateTime().toString(Qt::ISODate) << "\n\n";
        for (auto it = buckets.constBegin(); it != buckets.constEnd(); ++it) {
            ts << "## " << it.key() << "（" << it.value().size() << " 本）\n\n";
            for (const QString& t : it.value()) ts << "- [ ] " << t << "\n";
            ts << "\n";
        }
        m_dashboard->appendLog(QStringLiteral("已导出收藏夹分组清单：%1").arg(outPath));
        showToast(QStringLiteral("已导出收藏夹分组清单"));
    } else {
        m_dashboard->appendLog(QStringLiteral("导出收藏夹分组清单失败：%1").arg(outPath));
        showToast(QStringLiteral("导出失败，无法写入目标文件"), true);
    }
}

void MainWindow::captureSmokeScreenshots(const QString& outputDir) {
    QDir().mkpath(outputDir);

    // Poll until both scans landed (real books + manga), then capture:
    // fixed short sleeps raced the workers and produced empty galleries.
    auto* poll = new QTimer(this);
    poll->setInterval(350);
    connect(poll, &QTimer::timeout, this, [this, poll, ticks = 0, outputDir]() mutable {
        ++ticks;
        const bool libraryReady = !m_calibreBooks.isEmpty() && !m_mangaGroups.isEmpty();
        const bool deviceSettled = !m_deviceWatchdog.isActive() || ticks > 8;
        if ((libraryReady && deviceSettled) || ticks >= 24) {
            poll->stop();
            poll->deleteLater();
            QTimer::singleShot(220, this, [this, outputDir]() { captureSmokeFrames(outputDir); });
        }
    });
    poll->start();
}

void MainWindow::captureSmokeFrames(const QString& outputDir) {
    auto snap = [&](const QString& name) {
        QApplication::processEvents();
        QApplication::processEvents();
        this->repaint();
        QApplication::processEvents();
        this->grab().save(QDir(outputDir).filePath(name));
    };

    ThemeManager::instance().setMode(ThemeMode::Dawn, false);
    switchToPage(0);
    snap(QStringLiteral("01_dawn_dashboard.png"));

    switchToPage(1);
    snap(QStringLiteral("02_dawn_calibre.png"));

    if (!m_calibreBooks.isEmpty()) {
        m_drawer->setBook(m_calibreBooks.first());
        setDrawerOpen(true, false);
        snap(QStringLiteral("03_dawn_calibre_drawer.png"));
        setDrawerOpen(false, false);
    }

    switchToPage(2);
    snap(QStringLiteral("04_dawn_manga.png"));

    switchToPage(3);
    snap(QStringLiteral("10_dawn_queue.png"));
    switchToPage(4);
    snap(QStringLiteral("11_dawn_toolbox.png"));

    switchToPage(5);
    snap(QStringLiteral("08_dawn_clippings.png"));

    // Re-check the full-width filtered grid after the detail drawer closes.
    switchToPage(1);
    const auto filters = m_calibreView->findChildren<GlowButton*>();
    for (auto* button : filters)
        if (button->text() == QStringLiteral("文字書")) button->click();
    snap(QStringLiteral("17_dawn_text_books.png"));
    for (auto* button : filters)
        if (button->text() == QStringLiteral("全部")) button->click();

    switchToPage(6);
    snap(QStringLiteral("18_dawn_statistics.png"));
    ThemeManager::instance().setMode(ThemeMode::Dusk, false);
    snap(QStringLiteral("19_dusk_statistics.png"));
    switchToPage(0);
    snap(QStringLiteral("05_dusk_dashboard.png"));

    switchToPage(1);
    snap(QStringLiteral("12_dusk_calibre.png"));
    if (!m_calibreBooks.isEmpty()) {
        m_drawer->setBook(m_calibreBooks.first());
        setDrawerOpen(true, false);
    }
    snap(QStringLiteral("06_dusk_calibre_drawer.png"));
    setDrawerOpen(false, false);

    switchToPage(2);
    snap(QStringLiteral("13_dusk_manga.png"));
    switchToPage(3);
    snap(QStringLiteral("14_dusk_queue.png"));
    switchToPage(4);
    snap(QStringLiteral("07_dusk_toolbox.png"));

    switchToPage(5);
    snap(QStringLiteral("09_dusk_clippings.png"));

    resize(1024, 660);
    switchToPage(6);
    for (auto* option : m_statistics->findChildren<GlowButton*>()) {
        if (option->text() == QStringLiteral("主格式") || option->text() == QStringLiteral("12 个月"))
            option->click();
    }
    snap(QStringLiteral("20_compact_statistics.png"));
    switchToPage(2);
    snap(QStringLiteral("15_compact_manga.png"));
    switchToPage(1);
    if (!m_calibreBooks.isEmpty()) setDrawerOpen(true, false);
    snap(QStringLiteral("16_compact_library.png"));

    QApplication::quit();
}

} // namespace inkdesk
