#include "ui/DashboardView.h"
#include "theme/MdIcons.h"
#include "theme/ThemeManager.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QUrl>
#include <QVBoxLayout>

namespace inkdesk {

// ============================================================================
// GlyphIcon — palette-aware crisp vector glyph (no pixmap caching needed).
// ============================================================================
GlyphIcon::GlyphIcon(icons::IconId id, int px, QWidget* parent)
    : QWidget(parent), m_id(id), m_px(px) {
    setFixedSize(m_px, m_px);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    connect(&ThemeManager::instance(), &ThemeManager::paletteUpdated, this, [this]() {
        if (isVisible()) update();
    });
}

void GlyphIcon::setIconId(icons::IconId id) {
    if (m_id == id) return;
    m_id = id;
    update();
}

void GlyphIcon::paintEvent(QPaintEvent*) {
    if (m_id == icons::IconId::None) return;
    QPainter painter(this);
    const auto& p = ThemeManager::instance().palette();
    QColor ink = p.accentPrimary, fill = p.accentSoft;
    if (m_id == icons::IconId::Manga) { ink = p.iris; fill = p.irisSoft; }
    if (m_id == icons::IconId::Device) { ink = p.accentSage; fill = p.accentSageSoft; }
    if (m_id == icons::IconId::Queue) { ink = p.rose; fill = p.roseSoft; }
    QRectF glyph(rect());
    if (m_px >= 28) {
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawRoundedRect(glyph, 10, 10);
        glyph.adjust(6, 6, -6, -6);
    }
    icons::paint(painter, m_id, glyph, ink, 1.7);
}

DropZoneCard::DropZoneCard(QWidget* parent) : GlowCard(parent) {
    setAcceptDrops(true);
    setDashedBorder(true);
    setMinimumHeight(166);
    setInteractive(false);
}

void DropZoneCard::paintEvent(QPaintEvent* event) {
    GlowCard::paintEvent(event);
    const auto& p = ThemeManager::instance().palette();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath bounds;
    bounds.addRoundedRect(QRectF(rect()).adjusted(2, 2, -2, -2), radius() - 1, radius() - 1);
    QLinearGradient wash(0, height(), width(), 0);
    wash.setColorAt(0, p.accentSoft);
    wash.setColorAt(0.5, ThemePalette::lerpColor(p.bgCard, p.accentSoft, 0.25));
    wash.setColorAt(1, p.irisSoft);
    painter.fillPath(bounds, wash);

    QRadialGradient light(width() * 0.78, height() * 1.5, width() * 0.42);
    QColor tint = p.roseSoft;
    tint.setAlpha(140);
    light.setColorAt(0, tint);
    tint.setAlpha(0);
    light.setColorAt(1, tint);
    painter.fillPath(bounds, light);
}

void DropZoneCard::dragEnterEvent(QDragEnterEvent* event) {
    for (const auto& url : event->mimeData()->urls()) {
        if (url.isLocalFile()) {
            setSelected(true);
            event->acceptProposedAction();
            return;
        }
    }
}

void DropZoneCard::dragLeaveEvent(QDragLeaveEvent* event) {
    setSelected(false);
    event->accept();
}

void DropZoneCard::dropEvent(QDropEvent* event) {
    setSelected(false);
    QStringList paths;
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile()) paths.append(u.toLocalFile());
    }
    if (!paths.isEmpty()) {
        event->acceptProposedAction();
        emit pathsDropped(paths);
    }
}

DashboardView::DashboardView(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 24);
    root->setSpacing(18);

    // Header
    auto* title = new QLabel(QStringLiteral("书台概览"), this);
    title->setFont(ThemeManager::displayFont(24, QFont::DemiBold));
    root->addWidget(title);

    // 4 Metric Cards (clickable → navigate)
    auto* grid = new QGridLayout();
    grid->setSpacing(14);
    for (int col = 0; col < 4; ++col) grid->setColumnStretch(col, 1);

    auto makeMetricCard = [&](icons::IconId icon, const QString& labelText, QLabel*& valOut,
                              QLabel** subOut, int navTarget) -> GlowCard* {
        auto* card = new GlowCard(this);
        card->setMinimumHeight(128);
        card->setCursor(Qt::PointingHandCursor);
        card->setToolTip(QStringLiteral("点击前往对应页面"));

        auto* ly = new QVBoxLayout(card);
        ly->setContentsMargins(16, 14, 16, 14);
        ly->setSpacing(6);

        auto* headRow = new QHBoxLayout();
        headRow->setSpacing(8);
        auto* glyph = new GlyphIcon(icon, 30, card);
        auto* lbl = new QLabel(labelText, card);
        lbl->setFont(ThemeManager::uiFont(13, QFont::Medium));
        lbl->setProperty("tone", QStringLiteral("secondary"));
        headRow->addWidget(glyph);
        headRow->addWidget(lbl);
        headRow->addStretch();

        valOut = new QLabel(QStringLiteral("—"), card);
        valOut->setFont(ThemeManager::uiFont(22, QFont::DemiBold));

        auto* sub = new QLabel(QStringLiteral("正在载入"), card);
        sub->setFont(ThemeManager::uiFont(12));
        sub->setProperty("tone", QStringLiteral("muted"));
        if (subOut) *subOut = sub;

        ly->addLayout(headRow);
        ly->addWidget(valOut);
        ly->addWidget(sub);
        if (navTarget >= 0) {
            connect(card, &GlowCard::clicked, this, [this, navTarget]() { emit navigateToPage(navTarget); });
        }
        return card;
    };

    QLabel* sub1 = nullptr;
    auto* c1 = makeMetricCard(icons::IconId::Library, QStringLiteral("Calibre 主库"), m_calibreVal, &sub1, 1);
    sub1->setText(QStringLiteral("查看书库与元数据"));

    auto* c2 = makeMetricCard(icons::IconId::Manga, QStringLiteral("外部漫源"), m_mangaVal, &m_mangaSub, 2);

    auto* c3 = makeMetricCard(icons::IconId::Device, QStringLiteral("KPW6 设备状态"), m_deviceVal, &m_deviceSub, 4);
    m_deviceBar = new LuminousProgressBar(c3);
    m_deviceBar->setUseSageAccent(true);
    m_deviceBar->setBarHeight(5);
    c3->layout()->addWidget(m_deviceBar);

    auto* c4 = makeMetricCard(icons::IconId::Queue, QStringLiteral("转换缓存"), m_cacheVal, &m_cacheSub, 3);

    grid->addWidget(c1, 0, 0);
    grid->addWidget(c2, 0, 1);
    grid->addWidget(c3, 0, 2);
    grid->addWidget(c4, 0, 3);
    root->addLayout(grid);

    // Drag & Drop Hero Zone
    auto* dropCard = new DropZoneCard(this);
    auto* dzLayout = new QVBoxLayout(dropCard);
    dzLayout->setContentsMargins(28, 26, 28, 26);
    dzLayout->setSpacing(10);
    dzLayout->setAlignment(Qt::AlignCenter);

    auto* dzTitle = new QLabel(QStringLiteral("拖入书籍或文件夹，发送到 Kindle"), dropCard);
    dzTitle->setFont(ThemeManager::uiFont(20, QFont::DemiBold));

    auto* dzDesc = new QLabel(
        QStringLiteral("支持 EPUB、PDF、CBZ、MOBI 和 AZW3 格式"),
        dropCard);
    dzDesc->setProperty("tone", QStringLiteral("secondary"));

    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(12);
    btnRow->setAlignment(Qt::AlignCenter);
    auto* pickSendBtn = new GlowButton(QStringLiteral("选择文件发送"), GlowButton::Variant::Primary, dropCard);
    auto* pickAddBtn = new GlowButton(QStringLiteral("添加到 Calibre"), GlowButton::Variant::Subtle, dropCard);
    pickSendBtn->setIconId(icons::IconId::Send);
    pickSendBtn->setIconSize(17);
    pickAddBtn->setIconId(icons::IconId::Plus);
    pickAddBtn->setIconSize(17);
    pickSendBtn->setFixedHeight(38);
    pickAddBtn->setFixedHeight(38);
    btnRow->addWidget(pickSendBtn);
    btnRow->addWidget(pickAddBtn);

    dzLayout->addWidget(dzTitle, 0, Qt::AlignHCenter);
    dzLayout->addWidget(dzDesc, 0, Qt::AlignHCenter);
    dzLayout->addSpacing(6);
    dzLayout->addLayout(btnRow);

    connect(dropCard, &DropZoneCard::pathsDropped, this, &DashboardView::quickSendPathsRequested);
    connect(pickSendBtn, &QAbstractButton::clicked, this, [this]() {
        const QStringList files = QFileDialog::getOpenFileNames(
            this, QStringLiteral("选择要转换并发送至 KPW6 的书籍"), {},
            QStringLiteral("电子书 (*.epub *.pdf *.cbz *.mobi *.azw3);;所有文件 (*.*)"));
        if (!files.isEmpty()) emit quickSendPathsRequested(files);
    });
    connect(pickAddBtn, &QAbstractButton::clicked, this, [this]() {
        const QStringList files = QFileDialog::getOpenFileNames(
            this, QStringLiteral("选择要规范入库 Calibre 的新书"), {},
            QStringLiteral("电子书 (*.epub *.pdf *.mobi *.azw3);;所有文件 (*.*)"));
        if (!files.isEmpty()) emit quickAddToCalibreRequested(files);
    });

    root->addWidget(dropCard);

    // Activity Log Card
    auto* logCard = new GlowCard(this);
    logCard->setInteractive(false);
    auto* logLy = new QVBoxLayout(logCard);
    logLy->setContentsMargins(18, 14, 18, 14);
    logLy->setSpacing(8);

    auto* logTitle = new QLabel(QStringLiteral("书台动态"), logCard);
    logTitle->setFont(ThemeManager::uiFont(15, QFont::DemiBold));
    m_logView = new QPlainTextEdit(logCard);
    m_logView->setReadOnly(true);
    m_logView->setFont(ThemeManager::uiFont(13));
    m_logView->setMinimumHeight(80);
    m_logView->setMaximumBlockCount(1000);
    m_logView->setPlaceholderText(QStringLiteral("就绪。拖入书籍或在书库勾选书目即可开始转码与直传。"));

    logLy->addWidget(logTitle);
    logLy->addWidget(m_logView, 1);
    root->addWidget(logCard, 1);
}

void DashboardView::updateMetrics(int calibreBooks,
                                  int mangaSeriesCount,
                                  int mangaVolumeCount,
                                  const DeviceInfo& device,
                                  int deviceDocCount,
                                  qint64 cacheBytes, CachePolicy cachePolicy) {
    m_calibreVal->setText(QStringLiteral("%1 本").arg(calibreBooks));
    m_mangaVal->setText(QStringLiteral("%1 卷").arg(mangaVolumeCount));
    m_mangaSub->setText(QStringLiteral("共 %1 个系列").arg(mangaSeriesCount));
    m_cacheSub->setText(cachePolicy == CachePolicy::AutoCleanAfterTransfer
        ? QStringLiteral("传输成功后自动清理")
        : QStringLiteral("最多保留 %1 GB").arg(cachePolicy == CachePolicy::KeepLru2GB ? 2 : 5));

    if (device.connected) {
        const double freeGb = device.freeBytes / 1073741824.0;
        const double totalGb = std::max(0.1, device.totalBytes / 1073741824.0);
        const int usedPct = std::clamp(static_cast<int>((1.0 - freeGb / totalGb) * 100.0), 0, 100);
        m_deviceVal->setText(QStringLiteral("剩 %1 GB").arg(freeGb, 0, 'f', 1));
        m_deviceSub->setText(QStringLiteral("在机 %1 项 · %2").arg(deviceDocCount).arg(device.transportName));
        m_deviceBar->show();
        m_deviceBar->setValue(usedPct);
    } else {
        m_deviceVal->setText(QStringLiteral("未连接"));
        m_deviceSub->setText(QStringLiteral("连接 USB 并解锁设备"));
        m_deviceBar->hide();
        m_deviceBar->setValue(0);
    }

    const double cacheMb = cacheBytes / 1048576.0;
    if (cacheMb >= 1024.0) {
        m_cacheVal->setText(QStringLiteral("%1 GB").arg(cacheMb / 1024.0, 0, 'f', 2));
    } else {
        m_cacheVal->setText(QStringLiteral("%1 MB").arg(cacheMb, 0, 'f', 1));
    }
}

void DashboardView::appendLog(const QString& line) {
    m_logView->appendPlainText(line);
}

} // namespace inkdesk
