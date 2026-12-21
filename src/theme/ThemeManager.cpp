#include "theme/ThemeManager.h"

#include <QApplication>
#include <QEasingCurve>
#include <QEvent>
#include <QFontDatabase>
#include <QHash>
#include <QPainter>
#include <QPaintEvent>

namespace inkdesk {

namespace {

QString rgbaCss(const QColor& c) {
    return QStringLiteral("rgba(%1, %2, %3, %4)")
        .arg(c.red())
        .arg(c.green())
        .arg(c.blue())
        .arg(c.alphaF(), 0, 'f', 3);
}

QString pickAvailableFamily(const QStringList& candidates, const QString& fallback) {
    const QStringList families = QFontDatabase::families();
    for (const QString& c : candidates) {
        if (families.contains(c, Qt::CaseInsensitive)) return c;
    }
    return fallback;
}

const QString& uiFamily() {
    static const QString family = pickAvailableFamily(
        {QStringLiteral("Microsoft YaHei UI"), QStringLiteral("Segoe UI Variable"),
         QStringLiteral("Segoe UI")},
        QStringLiteral("Microsoft YaHei UI"));
    return family;
}

const QString& monoFamily() {
    static const QString family = pickAvailableFamily(
        {QStringLiteral("Cascadia Mono"), QStringLiteral("Consolas"),
         QStringLiteral("Courier New")},
        QStringLiteral("Consolas"));
    return family;
}

// One-pass {{token}} substitution: every placeholder is replaced literally so
// positional .arg() drift (the old %1..%9 bug) is structurally impossible.
QString expandTokens(const QString& tmpl, const QHash<QString, QString>& tokens) {
    QString out = tmpl;
    for (auto it = tokens.constBegin(); it != tokens.constEnd(); ++it) {
        out.replace(QStringLiteral("{{") + it.key() + QStringLiteral("}}"), it.value());
    }
    return out;
}

} // namespace

ThemeManager& ThemeManager::instance() {
    static ThemeManager mgr;
    return mgr;
}

ThemeManager::ThemeManager() = default;

void ThemeManager::setMode(ThemeMode mode, bool animated) {
    Q_UNUSED(animated); // single-shot landing; perceived motion is ThemeTransitionOverlay's job

    if (m_mode == mode) return;
    m_mode = mode;
    m_current = (mode == ThemeMode::Dusk) ? m_dusk : m_dawn;

    applyStyleSheetNow();

    emit paletteUpdated();
    emit modeChanged(m_mode);
}

void ThemeManager::toggleMode(bool animated) {
    setMode(m_mode == ThemeMode::Dawn ? ThemeMode::Dusk : ThemeMode::Dawn, animated);
}

void ThemeManager::setMicroGlowEnabled(bool enabled) {
    if (m_microGlowEnabled == enabled) return;
    m_microGlowEnabled = enabled;
    emit microGlowChanged(enabled);
    emit paletteUpdated();
}

void ThemeManager::applyStyleSheetNow() {
    // Count unconditionally: offscreen QApplication tests can assert the
    // number of pushes even before a qApp exists.
    ++m_styleSheetApplyCount;
    if (qApp) qApp->setStyleSheet(buildGlobalStyleSheet());
}

void ThemeManager::resetTelemetryForTest() {
    m_styleSheetBuildCount = 0;
    m_styleSheetApplyCount = 0;
    m_cachedDawnQss.clear();
    m_cachedDuskQss.clear();
}

QFont ThemeManager::displayFont(int pixelSize, QFont::Weight weight) {
    static const QString family = pickAvailableFamily(
        {QStringLiteral("Source Han Serif SC"), QStringLiteral("Noto Serif SC"),
         QStringLiteral("STSong"), QStringLiteral("Microsoft YaHei UI"), QStringLiteral("SimSun")},
        QStringLiteral("Microsoft YaHei UI"));
    QFont f(family);
    f.setPixelSize(pixelSize);
    f.setWeight(weight);
    f.setLetterSpacing(QFont::AbsoluteSpacing, 0.5);
    return f;
}

QFont ThemeManager::uiFont(int pixelSize, QFont::Weight weight) {
    QFont f(uiFamily());
    f.setPixelSize(pixelSize);
    f.setWeight(weight);
    f.setHintingPreference(QFont::PreferFullHinting);
    return f;
}

QFont ThemeManager::monoFont(int pixelSize, QFont::Weight weight) {
    QFont f(monoFamily());
    f.setPixelSize(pixelSize);
    f.setWeight(weight);
    return f;
}

QString ThemeManager::buildGlobalStyleSheet() const {
    const bool dusk = (m_mode == ThemeMode::Dusk);
    QString& cached = dusk ? m_cachedDuskQss : m_cachedDawnQss;
    if (cached.isEmpty()) {
        ++m_styleSheetBuildCount;
        cached = buildModeStyleSheet(dusk ? m_dusk : m_dawn);
    }
    return cached;
}

QString ThemeManager::buildModeStyleSheet(const ThemePalette& p) const {
    const QString selectionBg = rgbaCss(p.accentSoft);
    const QString scrollHandle = rgbaCss(p.hairlineStrong);
    const QString focusRing = p.accentPrimary.name();

    const QHash<QString, QString> tokens = {
        {QStringLiteral("bgCanvas"), p.bgCanvas.name()},
        {QStringLiteral("bgSidebar"), p.bgSidebar.name()},
        {QStringLiteral("bgCard"), p.bgCard.name()},
        {QStringLiteral("bgCardHover"), p.bgCardHover.name()},
        {QStringLiteral("bgInput"), p.bgInput.name()},
        {QStringLiteral("hairline"), rgbaCss(p.hairline)},
        {QStringLiteral("hairlineStrong"), rgbaCss(p.hairlineStrong)},
        {QStringLiteral("textPrimary"), p.textPrimary.name()},
        {QStringLiteral("textSecondary"), p.textSecondary.name()},
        {QStringLiteral("textMuted"), p.textMuted.name()},
        {QStringLiteral("accentPrimary"), p.accentPrimary.name()},
        {QStringLiteral("accentPrimaryHover"), p.accentPrimaryHover.name()},
        {QStringLiteral("accentOnPrimary"), p.accentOnPrimary.name()},
        {QStringLiteral("accentSoft"), p.accentSoft.name()},
        {QStringLiteral("accentSage"), p.accentSage.name()},
        {QStringLiteral("accentSageSoft"), p.accentSageSoft.name()},
        {QStringLiteral("accentWarn"), p.accentWarn.name()},
        {QStringLiteral("accentDanger"), p.accentDanger.name()},
        {QStringLiteral("selectionBg"), selectionBg},
        {QStringLiteral("scrollHandle"), scrollHandle},
        {QStringLiteral("focusRing"), focusRing},
        {QStringLiteral("inkSecondary"), p.inkSecondary.name()},
        {QStringLiteral("inkMuted"), p.inkMuted.name()},
    };

    static const QString kTemplate = QStringLiteral(R"QSS(
/* ---------------------------------------------------------------- base */
QWidget {
    color: {{textPrimary}};
    selection-background-color: {{selectionBg}};
    selection-color: {{textPrimary}};
}
QMainWindow, QDialog {
    background-color: {{bgCanvas}};
}
QDialog {
    border: 1px solid {{hairlineStrong}};
    border-radius: 12px;
}
QLabel {
    color: {{textPrimary}};
    background: transparent;
}
QLabel:disabled {
    color: {{textMuted}};
}
/* Semantic tone badges: single-shot QSS switch recolours these labels
   without any per-widget connections or local stylesheets. */
QLabel[tone="secondary"] {
    color: {{inkSecondary}};
}
QLabel[tone="muted"] {
    color: {{inkMuted}};
}

/* -------------------------------------------------------------- scrolling */
QScrollArea, QAbstractScrollArea {
    border: none;
    background: transparent;
}
QScrollArea > QWidget > QWidget {
    background: transparent;
}
QScrollBar:vertical {
    background: transparent;
    width: 10px;
    margin: 4px 2px 4px 2px;
}
QScrollBar::handle:vertical {
    background: {{scrollHandle}};
    border-radius: 3px;
    min-height: 32px;
}
QScrollBar::handle:vertical:hover {
    background: {{textMuted}};
}
QScrollBar::handle:vertical:pressed {
    background: {{accentPrimary}};
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
    background: transparent;
    height: 0px;
}
QScrollBar:horizontal {
    background: transparent;
    height: 10px;
    margin: 2px 4px 2px 4px;
}
QScrollBar::handle:horizontal {
    background: {{scrollHandle}};
    border-radius: 3px;
    min-width: 32px;
}
QScrollBar::handle:horizontal:hover {
    background: {{textMuted}};
}
QScrollBar::handle:horizontal:pressed {
    background: {{accentPrimary}};
}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal,
QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
    background: transparent;
    width: 0px;
}

/* ------------------------------------------------------------ text inputs */
QLineEdit, QPlainTextEdit, QTextEdit {
    background-color: {{bgInput}};
    color: {{textPrimary}};
    border: 1px solid {{hairline}};
    border-radius: 10px;
    padding: 8px 12px;
    selection-background-color: {{selectionBg}};
    selection-color: {{textPrimary}};
}
QLineEdit:hover, QPlainTextEdit:hover, QTextEdit:hover {
    background-color: {{bgCardHover}};
    border: 1px solid {{hairlineStrong}};
}
QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus {
    background-color: {{bgCard}};
    border: 1px solid {{focusRing}};
    padding: 8px 12px;
}
QLineEdit:disabled, QPlainTextEdit:disabled, QTextEdit:disabled {
    color: {{textMuted}};
    background-color: {{bgCanvas}};
    border-color: {{hairline}};
}
QLineEdit[echoMode="2"] {
    lineedit-password-character: 9679;
}

/* ------------------------------------------------------------ combo boxes */
QComboBox {
    background-color: {{bgInput}};
    color: {{textPrimary}};
    border: 1px solid {{hairline}};
    border-radius: 10px;
    padding: 7px 12px;
    min-height: 18px;
}
QComboBox:hover {
    background-color: {{bgCardHover}};
    border: 1px solid {{hairlineStrong}};
}
QComboBox:focus, QComboBox:on {
    background-color: {{bgCard}};
    border: 1px solid {{focusRing}};
}
QComboBox:disabled {
    color: {{textMuted}};
    background-color: {{bgCanvas}};
}
QComboBox::drop-down {
    subcontrol-origin: padding;
    subcontrol-position: center right;
    width: 24px;
    border: none;
    background: transparent;
}
QComboBox QAbstractItemView {
    background-color: {{bgCard}};
    color: {{textPrimary}};
    border: 1px solid {{hairlineStrong}};
    border-radius: 10px;
    padding: 5px;
    outline: none;
    selection-background-color: {{accentSoft}};
    selection-color: {{accentPrimary}};
}
QComboBox QAbstractItemView::item {
    min-height: 26px;
    padding: 3px 8px;
    border-radius: 7px;
}
QComboBox QAbstractItemView::item:hover {
    background-color: {{bgCardHover}};
}

/* -------------------------------------------------------- spin boxes */
QSpinBox, QDoubleSpinBox {
    background-color: {{bgInput}};
    color: {{textPrimary}};
    border: 1px solid {{hairline}};
    border-radius: 10px;
    padding: 7px 10px;
    min-height: 18px;
    selection-background-color: {{selectionBg}};
}
QSpinBox:hover, QDoubleSpinBox:hover {
    background-color: {{bgCardHover}};
    border: 1px solid {{hairlineStrong}};
}
QSpinBox:focus, QDoubleSpinBox:focus {
    background-color: {{bgCard}};
    border: 1px solid {{focusRing}};
}
QSpinBox:disabled, QDoubleSpinBox:disabled {
    color: {{textMuted}};
    background-color: {{bgCanvas}};
}
QSpinBox::up-button, QDoubleSpinBox::up-button,
QSpinBox::down-button, QDoubleSpinBox::down-button {
    subcontrol-origin: border;
    background: transparent;
    border: none;
    width: 20px;
}
QSpinBox::up-button, QDoubleSpinBox::up-button {
    subcontrol-position: top right;
}
QSpinBox::down-button, QDoubleSpinBox::down-button {
    subcontrol-position: bottom right;
}
/* Arrows are intentionally left to the platform style: hand-rolled
   border-triangle arrows render as stray blocks under the Windows style. */

/* ----------------------------------------------------------- tables & trees */
QTableWidget, QTableView, QTreeWidget, QTreeView, QListWidget, QListView {
    background-color: {{bgCard}};
    alternate-background-color: {{bgCardHover}};
    color: {{textPrimary}};
    border: 1px solid {{hairline}};
    border-radius: 12px;
    gridline-color: {{hairline}};
    outline: none;
    selection-background-color: {{accentSoft}};
    selection-color: {{accentPrimary}};
}
QTableWidget::item, QTableView::item,
QTreeWidget::item, QListWidget::item {
    padding: 6px 10px;
    border: none;
    border-radius: 6px;
}
QTableWidget::item:hover, QTreeWidget::item:hover, QListWidget::item:hover {
    background-color: {{bgCardHover}};
}
QTableWidget::item:selected, QTableView::item:selected,
QTreeWidget::item:selected, QListWidget::item:selected {
    background-color: {{accentSoft}};
    color: {{accentPrimary}};
}
QHeaderView {
    background: transparent;
    border: none;
}
QHeaderView::section {
    background-color: {{bgInput}};
    color: {{textSecondary}};
    border: none;
    border-bottom: 1px solid {{hairline}};
    border-right: 1px solid {{hairline}};
    padding: 8px 10px;
    font-weight: 600;
    font-size: 12px;
}
QHeaderView::section:hover {
    background-color: {{bgCardHover}};
    color: {{textPrimary}};
}
QHeaderView::section:first {
    border-top-left-radius: 11px;
}
QHeaderView::section:last {
    border-top-right-radius: 11px;
    border-right: none;
}
QTableCornerButton::section {
    background-color: {{bgInput}};
    border: none;
}

/* ------------------------------------------------------------ check & radio */
QCheckBox, QRadioButton {
    spacing: 8px;
    color: {{textPrimary}};
    background: transparent;
}
QCheckBox:disabled, QRadioButton:disabled {
    color: {{textMuted}};
}
QCheckBox::indicator {
    width: 16px;
    height: 16px;
    border-radius: 5px;
    border: 1px solid {{hairlineStrong}};
    background-color: {{bgCard}};
}
QCheckBox::indicator:hover {
    border-color: {{accentPrimary}};
    background-color: {{bgCardHover}};
}
QCheckBox::indicator:checked {
    background-color: {{accentPrimary}};
    border-color: {{accentPrimary}};
    image: none;
}
QCheckBox::indicator:checked:hover {
    background-color: {{accentPrimaryHover}};
    border-color: {{accentPrimaryHover}};
}
QRadioButton::indicator {
    width: 16px;
    height: 16px;
    border-radius: 8px;
    border: 1px solid {{hairlineStrong}};
    background-color: {{bgCard}};
}
QRadioButton::indicator:checked {
    border: 4px solid {{accentPrimary}};
    background-color: {{bgCard}};
}

/* --------------------------------------------------------------- buttons */
QPushButton {
    background-color: {{bgCard}};
    color: {{textPrimary}};
    border: 1px solid {{hairlineStrong}};
    border-radius: 10px;
    padding: 7px 16px;
    min-height: 18px;
}
QPushButton:hover {
    background-color: {{bgCardHover}};
    border-color: {{accentPrimary}};
}
QPushButton:pressed {
    background-color: {{accentSoft}};
    border-color: {{accentPrimary}};
}
QPushButton:default {
    background-color: {{accentPrimary}};
    color: {{accentOnPrimary}};
    border-color: {{accentPrimary}};
}
QPushButton:disabled {
    color: {{textMuted}};
    border-color: {{hairline}};
    background-color: {{bgCanvas}};
}
QToolButton {
    background: transparent;
    border: 1px solid transparent;
    border-radius: 8px;
    padding: 4px;
}
QToolButton:hover {
    background-color: {{accentSoft}};
    border-color: {{hairline}};
}

/* ---------------------------------------------------------------- menus */
QMenu {
    background-color: {{bgCard}};
    color: {{textPrimary}};
    border: 1px solid {{hairlineStrong}};
    border-radius: 10px;
    padding: 6px;
}
QMenu::item {
    padding: 6px 22px 6px 14px;
    border-radius: 7px;
}
QMenu::item:selected {
    background-color: {{accentSoft}};
    color: {{accentPrimary}};
}
QMenu::separator {
    height: 1px;
    background: {{hairline}};
    margin: 5px 8px;
}

/* ----------------------------------------------------------- misc surfaces */
QGroupBox {
    border: 1px solid {{hairline}};
    border-radius: 12px;
    margin-top: 14px;
    padding: 10px;
    background-color: {{bgCard}};
}
QGroupBox::title {
    subcontrol-origin: margin;
    left: 12px;
    padding: 0 5px;
    color: {{textSecondary}};
}
QTabWidget::pane {
    border: 1px solid {{hairline}};
    border-radius: 12px;
    background-color: {{bgCard}};
    top: -1px;
}
QTabBar::tab {
    background: transparent;
    color: {{textSecondary}};
    border: none;
    border-bottom: 2px solid transparent;
    padding: 8px 16px;
    margin-right: 2px;
}
QTabBar::tab:hover {
    color: {{textPrimary}};
    background-color: {{bgCardHover}};
}
QTabBar::tab:selected {
    color: {{accentPrimary}};
    border-bottom: 2px solid {{accentPrimary}};
    font-weight: 600;
}
QSplitter::handle {
    background: {{hairline}};
}
QSplitter::handle:hover {
    background: {{accentPrimary}};
}
QProgressBar {
    background-color: {{bgInput}};
    border: none;
    border-radius: 4px;
    height: 8px;
    text-align: center;
    color: {{textSecondary}};
}
QProgressBar::chunk {
    background-color: {{accentPrimary}};
    border-radius: 4px;
}
QSlider::groove:horizontal {
    height: 4px;
    background: {{bgInput}};
    border-radius: 2px;
}
QSlider::sub-page:horizontal {
    background: {{accentPrimary}};
    border-radius: 2px;
}
QSlider::handle:horizontal {
    background: {{bgCard}};
    border: 2px solid {{accentPrimary}};
    width: 12px;
    height: 12px;
    margin: -6px 0;
    border-radius: 8px;
}
QToolTip {
    background-color: {{bgCard}};
    color: {{textPrimary}};
    border: 1px solid {{hairlineStrong}};
    border-radius: 8px;
    padding: 6px 9px;
}
)QSS");

    return expandTokens(kTemplate, tokens);
}

// ============================================================================
// ThemeTransitionOverlay
// ============================================================================
ThemeTransitionOverlay::ThemeTransitionOverlay(QWidget* host, QPixmap snapshot, int durationMs)
    : QWidget(host), m_host(host), m_snapshot(std::move(snapshot)) {
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAttribute(Qt::WA_TranslucentBackground, true);

    m_fade.setDuration(durationMs);
    m_fade.setEasingCurve(QEasingCurve::OutCubic);
    m_fade.setStartValue(1.0);
    m_fade.setEndValue(0.0);
    connect(&m_fade, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        m_opacity = v.toDouble();
        update();
    });
    connect(&m_fade, &QVariantAnimation::finished, this, [this]() { destroyOverlay(); });

    if (m_host) m_host->installEventFilter(this);
}

ThemeTransitionOverlay::~ThemeTransitionOverlay() {
    if (m_host) m_host->removeEventFilter(this);
}

void ThemeTransitionOverlay::destroyOverlay() {
    m_fade.stop();
    if (m_host) {
        m_host->removeEventFilter(this);
        m_host = nullptr;
    }
    deleteLater();
}

void ThemeTransitionOverlay::runCrossFade(QWidget* hostWindow,
                                          const std::function<void()>& applySwitch,
                                          int durationMs) {
    if (!hostWindow || !hostWindow->isVisible()
        || !ThemeManager::instance().microGlowEnabled()
        || (qApp && qApp->property("inkdeskSmokeMode").toBool())) {
        if (applySwitch) applySwitch();
        return;
    }

    // Kill any stale overlay so rapid toggles never stack snapshots.
    if (auto* stale = hostWindow->findChild<ThemeTransitionOverlay*>()) {
        delete stale;
    }

    const QPixmap snapshot = hostWindow->grab();
    if (snapshot.isNull()) {
        if (applySwitch) applySwitch();
        return;
    }

    auto* overlay = new ThemeTransitionOverlay(hostWindow, snapshot, durationMs);
    overlay->setGeometry(hostWindow->rect());

    // Atomic restyle happens *underneath* the snapshot layer.
    if (applySwitch) applySwitch();

    overlay->show();
    overlay->raise();
    overlay->m_fade.start();
}

void ThemeTransitionOverlay::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setOpacity(m_opacity);
    painter.drawPixmap(0, 0, m_snapshot);
}

bool ThemeTransitionOverlay::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_host
        && (event->type() == QEvent::Resize || event->type() == QEvent::Hide
            || event->type() == QEvent::Close)) {
        destroyOverlay();
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace inkdesk
