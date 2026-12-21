#pragma once

#include "core/device/IKindleTransport.h"
#include "core/AppConfig.h"
#include "theme/GlowWidgets.h"

#include <QLabel>
#include <QPlainTextEdit>
#include <QWidget>

namespace inkdesk {

// Small crisp vector-icon widget (paints an icons::IconId with the live palette).
class GlyphIcon : public QWidget {
public:
    explicit GlyphIcon(icons::IconId id, int px = 18, QWidget* parent = nullptr);
    void setIconId(icons::IconId id);
    QSize sizeHint() const override { return {m_px, m_px}; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    icons::IconId m_id = icons::IconId::None;
    int m_px = 18;
};

class DropZoneCard : public GlowCard {
    Q_OBJECT
public:
    explicit DropZoneCard(QWidget* parent = nullptr);

signals:
    void pathsDropped(const QStringList& paths);

protected:
    void paintEvent(QPaintEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
};

class DashboardView : public QWidget {
    Q_OBJECT
public:
    explicit DashboardView(QWidget* parent = nullptr);

    void updateMetrics(int calibreBooks,
                       int mangaSeriesCount,
                       int mangaVolumeCount,
                       const DeviceInfo& device,
                       int deviceDocCount,
                       qint64 cacheBytes,
                       CachePolicy cachePolicy);
    void appendLog(const QString& line);

signals:
    void quickSendPathsRequested(const QStringList& paths);
    void quickAddToCalibreRequested(const QStringList& paths);
    void navigateToPage(int pageIndex);

private:
    QLabel* m_calibreVal = nullptr;
    QLabel* m_mangaVal = nullptr;
    QLabel* m_mangaSub = nullptr;
    QLabel* m_deviceVal = nullptr;
    QLabel* m_cacheVal = nullptr;
    QLabel* m_cacheSub = nullptr;
    QLabel* m_deviceSub = nullptr;
    LuminousProgressBar* m_deviceBar = nullptr;
    QPlainTextEdit* m_logView = nullptr;
};

} // namespace inkdesk
