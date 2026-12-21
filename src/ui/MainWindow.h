#pragma once

#include "core/AppConfig.h"
#include "core/device/IKindleTransport.h"
#include "core/jobs/JobQueueManager.h"
#include "core/library/CalibreRepository.h"
#include "core/library/CalibreWriteQueue.h"
#include "core/library/ImportIndex.h"
#include "core/library/LibraryWatch.h"
#include "theme/GlowWidgets.h"
#include "ui/BookDetailDrawer.h"
#include "ui/CalibreLibraryView.h"
#include "ui/ClippingsView.h"
#include "ui/DashboardView.h"
#include "ui/DeviceToolboxView.h"
#include "ui/MangaSourcesView.h"
#include "ui/QueueView.h"
#include "ui/StatisticsView.h"

#include <QAbstractButton>
#include <QLabel>
#include <QMainWindow>
#include <QPointer>
#include <QTimer>
#include <QVariantAnimation>
#include <QStackedWidget>
#include <QVector>
#include <atomic>
#include <memory>

namespace inkdesk {

class NavItemButton : public QAbstractButton {
    Q_OBJECT
public:
    explicit NavItemButton(icons::IconId icon, const QString& label, QWidget* parent = nullptr);
    void setBadgeCount(int count);
    QSize sizeHint() const override { return {176, 40}; }

protected:
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    icons::IconId m_icon = icons::IconId::None;
    int m_badge = 0;
    bool m_hovered = false;
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(const AppConfig& config, QWidget* parent = nullptr);
    ~MainWindow() override;

    void switchToPage(int index);
    void captureSmokeScreenshots(const QString& outputDir);

protected:
    void resizeEvent(QResizeEvent* event) override;
    // Windows USB hotplug: WM_DEVICECHANGE (KPW6 plug / unplug) restarts a
    // debounced automatic device rescan. No-op on other platforms.
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;

private:
    static constexpr int kDrawerWidth = 340;

    void buildUi();
    void wireSignals();
    void refreshCalibreAsync(bool userInitiated = false);
    void refreshMangaAsync(bool userInitiated = false);
    void refreshDeviceAsync(bool userInitiated = false);
    void updateDashboardMetrics();
    void refreshCacheSizeAsync();

    void handleQuickSendPaths(const QStringList& paths);
    void finishQuickSend(const QStringList& files);
    void handleAddToCalibre(const QStringList& paths);
    void handleSendCalibreBooks(const QVector<BookRecord>& books, bool forceVertical = false);
    void handleSendMangaVolumes(const QVector<MangaVolumeItem>& volumes, int jpegQuality, bool transferToKindle);
    void handleBatchClean(const QVector<AuditIssue>& issues);
    void handleDeleteDeviceFiles(const QStringList& namesOrIds);
    void handleDeployFonts(const QStringList& fontPaths);
    void handleExportCollectionGuide();

    void setDrawerOpen(bool open, bool animate);
    void repositionToast();
    void showToast(const QString& text, bool isError = false);
    void captureSmokeFrames(const QString& outputDir);

    AppConfig m_config;
    std::shared_ptr<ImportIndex> m_importIndex;
    CalibreRepository m_calibreRepo;
    // Serialized background writer for every Calibre mutating call. Declared
    // after m_calibreRepo so it drains (waitForDone) before the repo dies.
    CalibreWriteQueue m_calibreWriteQueue;
    JobQueueManager* m_queue = nullptr;

    QVector<BookRecord> m_calibreBooks;
    QVector<MangaSeriesGroup> m_mangaGroups;
    QStringList m_mangaFolders;
    LibraryWatch m_libraryWatch;
    bool m_transferChangedDevice = false;
    bool m_indexAvailable = true;
    DeviceInfo m_deviceInfo;
    QVector<DeviceFile> m_deviceDocs;

    QVector<NavItemButton*> m_navButtons;
    BreathingDot* m_sideDot = nullptr;
    QLabel* m_sideDevTitle = nullptr;
    QLabel* m_sideDevSub = nullptr;
    LuminousProgressBar* m_sideDevBar = nullptr;

    QWidget* m_mainCanvas = nullptr;
    QStackedWidget* m_stack = nullptr;
    DashboardView* m_dashboard = nullptr;
    CalibreLibraryView* m_calibreView = nullptr;
    MangaSourcesView* m_mangaView = nullptr;
    QueueView* m_queueView = nullptr;
    DeviceToolboxView* m_toolboxView = nullptr;
    ClippingsView* m_clippingsView = nullptr;
    StatisticsView* m_statistics = nullptr;
    BookDetailDrawer* m_drawer = nullptr;
    QVariantAnimation* m_drawerAnim = nullptr;
    ToastBanner* m_toast = nullptr;

    // Cache size is measured on a worker thread; the dashboard always reads
    // this GUI-thread-owned snapshot.
    qint64 m_cachedCacheBytes = 0;
    bool m_cacheSizeBusy = false;
    bool m_cacheSizePending = false;

    // Independent generation counters: a Calibre rescan must never be cancelled
    // by a concurrent Manga / Device scan (and vice versa).
    std::atomic<quint64> m_calibreGen{0};
    std::atomic<quint64> m_mangaGen{0};
    std::atomic<quint64> m_deviceGen{0};
    std::atomic<bool> m_shuttingDown{false};

    // Windows KPW6 hotplug: WM_DEVICECHANGE restarts this 1500ms single-shot
    // debounce, then one automatic refreshDeviceAsync(false) runs.
    QTimer m_deviceHotplugDebounce;
    // 15s watchdog for the background WPD/MTP probe of one refresh attempt.
    QTimer m_deviceWatchdog;
    quint64 m_deviceWatchdogGen = 0;
    bool m_deviceWatchdogUserInitiated = false;
};

} // namespace inkdesk
