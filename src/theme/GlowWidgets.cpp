#include "theme/GlowWidgets.h"
#include "theme/ThemeManager.h"

#include <QApplication>
#include <QEnterEvent>
#include <QFontMetrics>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QResizeEvent>
#include <QSizePolicy>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace inkdesk {

namespace {

// Warm state-layer alpha helper: never muddy, always a whisper of ink.
QColor withAlphaFactor(QColor c, double factor) {
    c.setAlpha(std::clamp(static_cast<int>(c.alpha() * factor), 0, 255));
    return c;
}

} // namespace

// ============================================================================
// GlowCard
// ============================================================================
GlowCard::GlowCard(QWidget* parent)
    : QWidget(parent), m_hoverAnim(this, "hoverProgress") {
    setMouseTracking(true);
    setAttribute(Qt::WA_Hover, true);
    setAttribute(Qt::WA_TranslucentBackground, false);
    m_hoverAnim.setEasingCurve(QEasingCurve::OutCubic);
    connect(&ThemeManager::instance(), &ThemeManager::paletteUpdated, this, [this]() {
        if (isVisible()) update();
    });
}

void GlowCard::setRadius(int radiusPx) {
    m_radius = std::clamp(radiusPx, 0, 40);
    update();
}

void GlowCard::setInteractive(bool interactive) {
    m_interactive = interactive;
    setCursor(interactive ? Qt::PointingHandCursor : Qt::ArrowCursor);
    if (!interactive && m_hoverProgress > 0.0) {
        m_hoverAnim.stop();
        setHoverProgress(0.0);
    }
}

void GlowCard::setSelected(bool selected) {
    if (m_selected == selected) return;
    m_selected = selected;
    update();
}

void GlowCard::setDashedBorder(bool dashed) {
    if (m_dashed == dashed) return;
    m_dashed = dashed;
    update();
}

void GlowCard::setHoverProgress(double v) {
    m_hoverProgress = std::clamp(v, 0.0, 1.0);
    update();
}

void GlowCard::enterEvent(QEnterEvent* event) {
    m_cursorPos = event->position();
    if (m_interactive) {
        m_hoverAnim.stop();
        m_hoverAnim.setDuration(160);
        m_hoverAnim.setStartValue(m_hoverProgress);
        m_hoverAnim.setEndValue(1.0);
        m_hoverAnim.start();
    }
    QWidget::enterEvent(event);
}

void GlowCard::leaveEvent(QEvent* event) {
    if (m_interactive) {
        m_hoverAnim.stop();
        m_hoverAnim.setDuration(260);
        m_hoverAnim.setStartValue(m_hoverProgress);
        m_hoverAnim.setEndValue(0.0);
        m_hoverAnim.start();
    }
    QWidget::leaveEvent(event);
}

void GlowCard::mouseMoveEvent(QMouseEvent* event) {
    m_cursorPos = event->position();
    if (m_interactive && ThemeManager::instance().microGlowEnabled() && m_hoverProgress > 0.005) {
        update();
    }
    QWidget::mouseMoveEvent(event);
}

void GlowCard::mouseReleaseEvent(QMouseEvent* event) {
    if (m_interactive && event->button() == Qt::LeftButton && rect().contains(event->position().toPoint())) {
        emit clicked();
    }
    QWidget::mouseReleaseEvent(event);
}

void GlowCard::paintEvent(QPaintEvent*) {
    const ThemePalette& p = ThemeManager::instance().palette();
    const bool glowOn = ThemeManager::instance().microGlowEnabled();

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    if (r.width() <= 1.0 || r.height() <= 1.0) return;

    const double radius = std::min<double>(m_radius, std::min(r.width(), r.height()) / 2.0);
    QPainterPath path;
    path.addRoundedRect(r, radius, radius);

    // Base MD3 elevated surface with a tonal state layer on hover.
    QColor baseFill = m_selected
                          ? ThemePalette::lerpColor(p.bgCard, p.accentSoft, 0.85)
                          : ThemePalette::lerpColor(p.bgCard, p.bgCardHover, m_hoverProgress);
    painter.fillPath(path, baseFill);

    // Restrained cursor-following micro-glow (clipped to the card).
    if (glowOn && m_hoverProgress > 0.005 && m_cursorPos.x() > -500) {
        painter.save();
        painter.setClipPath(path);
        const double glowR = std::max(150.0, std::min(r.width(), r.height()) * 0.62);
        QRadialGradient glow(m_cursorPos, glowR);
        QColor center = p.glowColor;
        center.setAlphaF(std::clamp(center.alphaF() * 0.42 * m_hoverProgress, 0.0, 1.0));
        QColor mid = center;
        mid.setAlpha(static_cast<int>(center.alpha() * 0.34));
        QColor edge = center;
        edge.setAlpha(0);
        glow.setColorAt(0.0, center);
        glow.setColorAt(0.5, mid);
        glow.setColorAt(1.0, edge);
        painter.fillRect(r, glow);
        painter.restore();
    }

    // Subtle specular top inner highlight — reads as a paper-edge catch-light.
    {
        painter.save();
        painter.setClipPath(path);
        const int hiA = static_cast<int>((p.duskFactor > 0.5 ? 26 : 120) * (0.55 + 0.45 * m_hoverProgress));
        QLinearGradient topSheen(0, r.top(), 0, r.top() + std::min<double>(28.0, r.height() * 0.45));
        topSheen.setColorAt(0.0, QColor(255, 255, 255, hiA));
        topSheen.setColorAt(1.0, QColor(255, 255, 255, 0));
        painter.fillRect(r, topSheen);
        painter.restore();
    }

    // 1px hairline -> hairlineStrong on hover (or accent when selected).
    QPen borderPen(p.hairline, 1.0);
    if (m_selected) {
        borderPen = QPen(ThemePalette::lerpColor(p.hairlineStrong, p.accentPrimary, 0.85), 1.2);
    } else if (m_hoverProgress > 0.001) {
        borderPen = QPen(ThemePalette::lerpColor(p.hairline, p.hairlineStrong, m_hoverProgress), 1.0);
    }
    if (m_dashed) {
        borderPen.setStyle(Qt::DashLine);
        borderPen.setDashPattern({4.5, 4.5});
        if (m_hoverProgress > 0.05) {
            borderPen.setColor(ThemePalette::lerpColor(p.hairlineStrong, p.accentPrimary, m_hoverProgress));
        }
    }
    painter.setPen(borderPen);
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(path);
}

// ============================================================================
// GlowButton
// ============================================================================
GlowButton::GlowButton(const QString& text, Variant variant, QWidget* parent)
    : QAbstractButton(parent), m_variant(variant), m_hoverAnim(this, "hoverProgress") {
    setText(text);
    setCursor(Qt::PointingHandCursor);
    setMouseTracking(true);
    setAttribute(Qt::WA_Hover, true);
    setFont(ThemeManager::uiFont(13, variant == Variant::Primary ? QFont::DemiBold : QFont::Medium));

    m_hoverAnim.setEasingCurve(QEasingCurve::OutCubic);
    m_rippleAnim.setDuration(320);
    m_rippleAnim.setEasingCurve(QEasingCurve::OutCubic);
    m_rippleAnim.setStartValue(0.0);
    m_rippleAnim.setEndValue(1.0);
    connect(&m_rippleAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        const double t = std::clamp(v.toDouble(), 0.0, 1.0);
        setRippleRadius(m_rippleMaxRadius * t);
        setRippleOpacity((1.0 - t) * (m_variant == Variant::Primary || m_variant == Variant::Danger ? 0.22 : 0.18));
    });
    connect(&m_rippleAnim, &QVariantAnimation::finished, this, [this]() {
        setRippleRadius(0.0);
        setRippleOpacity(0.0);
    });

    connect(&ThemeManager::instance(), &ThemeManager::paletteUpdated, this, [this]() {
        if (isVisible()) update();
    });
}

void GlowButton::setVariant(Variant v) {
    if (m_variant == v) return;
    m_variant = v;
    setFont(ThemeManager::uiFont(13, v == Variant::Primary ? QFont::DemiBold : QFont::Medium));
    updateGeometry();
    update();
}

void GlowButton::setIconId(icons::IconId id) {
    if (m_iconId == id) return;
    m_iconId = id;
    updateGeometry();
    update();
}

void GlowButton::setIconSize(int px) {
    const int clamped = std::clamp(px, 10, 32);
    if (m_iconSize == clamped) return;
    m_iconSize = clamped;
    updateGeometry();
    update();
}

void GlowButton::setHoverProgress(double v) {
    m_hoverProgress = std::clamp(v, 0.0, 1.0);
    update();
}

void GlowButton::setRippleRadius(double v) {
    m_rippleRadius = std::max(0.0, v);
    update();
}

void GlowButton::setRippleOpacity(double v) {
    m_rippleOpacity = std::clamp(v, 0.0, 1.0);
    update();
}

int GlowButton::effectiveRadius() const {
    return static_cast<int>(std::min(18.0, height() / 2.0));
}

QRectF GlowButton::iconRect() const {
    if (m_iconId == icons::IconId::None) return {};

    const QFontMetrics fm(font());
    const int textW = text().isEmpty() ? 0 : fm.horizontalAdvance(text());
    const int gap = textW > 0 ? 7 : 0;
    const int totalW = m_iconSize + gap + textW;
    const double x = (width() - totalW) / 2.0;
    const double y = (height() - m_iconSize) / 2.0;
    return QRectF(x, y, m_iconSize, m_iconSize);
}

QSize GlowButton::sizeHint() const {
    const QFontMetrics fm(font());
    const int textW = text().isEmpty() ? 0 : fm.horizontalAdvance(text());
    const int gap = (m_iconId != icons::IconId::None && textW > 0) ? 7 : 0;
    const int iconW = (m_iconId != icons::IconId::None) ? m_iconSize : 0;
    const int w = textW + iconW + gap + 30;
    return {std::max(64, w), 34};
}

void GlowButton::enterEvent(QEnterEvent* event) {
    m_cursorPos = event->position();
    m_hoverAnim.stop();
    m_hoverAnim.setDuration(140);
    m_hoverAnim.setStartValue(m_hoverProgress);
    m_hoverAnim.setEndValue(1.0);
    m_hoverAnim.start();
    QAbstractButton::enterEvent(event);
}

void GlowButton::leaveEvent(QEvent* event) {
    m_hoverAnim.stop();
    m_hoverAnim.setDuration(220);
    m_hoverAnim.setStartValue(m_hoverProgress);
    m_hoverAnim.setEndValue(0.0);
    m_hoverAnim.start();
    QAbstractButton::leaveEvent(event);
}

void GlowButton::mouseMoveEvent(QMouseEvent* event) {
    m_cursorPos = event->position();
    if (ThemeManager::instance().microGlowEnabled() && m_hoverProgress > 0.005) update();
    QAbstractButton::mouseMoveEvent(event);
}

void GlowButton::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && isEnabled()) {
        startRipple(event->position());
    }
    QAbstractButton::mousePressEvent(event);
}

void GlowButton::startRipple(const QPointF& origin) {
    m_rippleCenter = origin;

    // Radius must cover the farthest corner so the ripple fully floods the pill.
    const double dx = std::max(origin.x(), width() - origin.x());
    const double dy = std::max(origin.y(), height() - origin.y());
    m_rippleMaxRadius = std::sqrt(dx * dx + dy * dy);

    m_rippleAnim.stop();
    setRippleRadius(0.0);
    setRippleOpacity(0.20);
    m_rippleAnim.start();
}

void GlowButton::paintEvent(QPaintEvent*) {
    const ThemePalette& p = ThemeManager::instance().palette();
    const bool glowOn = ThemeManager::instance().microGlowEnabled();

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    if (r.width() <= 1.0 || r.height() <= 1.0) return;

    const double radius = std::min(18.0, r.height() / 2.0);
    QPainterPath path;
    path.addRoundedRect(r, radius, radius);

    QColor bg = Qt::transparent;
    QColor fg = p.textPrimary;
    QColor border = Qt::transparent;

    switch (m_variant) {
    case Variant::Primary:
        bg = ThemePalette::lerpColor(p.accentPrimary, p.accentPrimaryHover, m_hoverProgress);
        fg = p.accentOnPrimary;
        border = Qt::transparent;
        break;
    case Variant::Danger:
        bg = ThemePalette::lerpColor(p.accentDanger, p.accentDanger.darker(112), m_hoverProgress);
        fg = p.accentOnDanger;
        break;
    case Variant::Ghost:
        bg = withAlphaFactor(p.accentSoft, 0.25 + 0.75 * m_hoverProgress);
        if (m_hoverProgress < 0.01 && !isChecked()) bg = Qt::transparent;
        fg = isChecked() ? p.accentPrimary : p.textSecondary;
        if (isChecked()) bg = p.accentSoft;
        break;
    case Variant::Subtle:
    default:
        bg = isChecked() ? p.accentSoft
                         : ThemePalette::lerpColor(p.bgCard, p.bgCardHover, m_hoverProgress);
        fg = isChecked() ? p.accentPrimary : p.textPrimary;
        border = isChecked() ? p.accentPrimary : p.hairlineStrong;
        break;
    }

    if (!isEnabled()) {
        bg = p.bgInput;
        fg = p.textMuted;
        border = p.hairline;
    } else if (isDown()) {
        bg = bg.darker(105);
    }

    if (bg.alpha() > 0) painter.fillPath(path, bg);

    // Pointer-tracking micro-glow sheen (restrained).
    if (glowOn && isEnabled() && m_hoverProgress > 0.01 && m_cursorPos.x() > -500) {
        painter.save();
        painter.setClipPath(path);
        QRadialGradient g(m_cursorPos, std::max(70.0, height() * 2.2));
        const bool solid = (m_variant == Variant::Primary || m_variant == Variant::Danger);
        QColor sheen = solid ? QColor(235, 255, 255, 40)
                             : QColor(p.glowColor.red(), p.glowColor.green(), p.glowColor.blue(),
                                      static_cast<int>(p.glowColor.alpha() * 0.9));
        sheen.setAlpha(static_cast<int>(sheen.alpha() * m_hoverProgress));
        g.setColorAt(0.0, sheen);
        g.setColorAt(1.0, QColor(sheen.red(), sheen.green(), sheen.blue(), 0));
        painter.fillRect(r, g);
        painter.restore();
    }

    // Material ripple: expanding radial circle from the click point.
    if (m_rippleRadius > 0.5 && m_rippleOpacity > 0.002) {
        painter.save();
        painter.setClipPath(path);
        QRadialGradient ripple(m_rippleCenter, m_rippleRadius);
        const bool solid = (m_variant == Variant::Primary || m_variant == Variant::Danger);
        QColor rc = solid ? QColor(255, 255, 255) : p.accentPrimary;
        rc.setAlphaF(m_rippleOpacity);
        QColor rcEdge = rc;
        rcEdge.setAlphaF(m_rippleOpacity * 0.55);
        ripple.setColorAt(0.0, rc);
        ripple.setColorAt(0.75, rc);
        ripple.setColorAt(1.0, rcEdge);
        painter.setPen(Qt::NoPen);
        painter.setBrush(ripple);
        painter.drawEllipse(m_rippleCenter, m_rippleRadius, m_rippleRadius);
        painter.restore();
    }

    if (border.alpha() > 0) {
        painter.setPen(QPen(border, 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(path);
    }

    // ---- content: optional leading icon + centred label -------------------
    painter.setFont(font());
    const QFontMetrics fm(font());
    const int textW = text().isEmpty() ? 0 : fm.horizontalAdvance(text());
    const bool hasIcon = m_iconId != icons::IconId::None;
    const int gap = (hasIcon && textW > 0) ? 7 : 0;
    const int iconW = hasIcon ? m_iconSize : 0;
    const int totalW = iconW + gap + textW;
    const double startX = r.left() + (r.width() - totalW) / 2.0;

    QRectF contentRect(startX, r.top(), totalW, r.height());
    if (hasIcon) {
        icons::paint(painter, m_iconId, iconRect(), fg, 1.7);
    }
    painter.setPen(fg);
    const QRectF textRect(startX + iconW + gap, r.top(), textW + 1.0, r.height());
    painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, text());
    Q_UNUSED(contentRect);
}

// ============================================================================
// LuminousProgressBar
// ============================================================================
LuminousProgressBar::LuminousProgressBar(QWidget* parent)
    : QWidget(parent), m_valueAnim(this, "displayValue") {
    m_timer.setInterval(16);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        m_sweepPhase += 0.014;
        if (m_sweepPhase > 1.35) m_sweepPhase = -0.35;
        update();
    });

    m_valueAnim.setDuration(340);
    m_valueAnim.setEasingCurve(QEasingCurve::OutCubic);

    connect(&ThemeManager::instance(), &ThemeManager::paletteUpdated, this, [this]() {
        if (isVisible()) update();
    });
}

void LuminousProgressBar::setValue(int percent) {
    const int clamped = std::clamp(percent, 0, 100);
    if (m_value == clamped && qFuzzyCompare(1.0 + m_displayValue, 1.0 + clamped)) return;
    m_value = clamped;

    m_valueAnim.stop();
    m_valueAnim.setStartValue(m_displayValue);
    m_valueAnim.setEndValue(static_cast<double>(clamped));
    m_valueAnim.start();

    if (m_active && ThemeManager::instance().microGlowEnabled()) {
        if (!m_timer.isActive()) m_timer.start();
    }
    update();
}

void LuminousProgressBar::setDisplayValue(double v) {
    m_displayValue = std::clamp(v, 0.0, 100.0);
    update();
}

void LuminousProgressBar::setActive(bool active) {
    m_active = active;
    if (active && ThemeManager::instance().microGlowEnabled()) {
        if (!m_timer.isActive()) m_timer.start();
    } else {
        m_timer.stop();
    }
    update();
}

void LuminousProgressBar::setBarHeight(int px) {
    m_barHeight = std::clamp(px, 4, 16);
    updateGeometry();
    update();
}

void LuminousProgressBar::setUseSageAccent(bool sage) {
    if (m_sageAccent == sage) return;
    m_sageAccent = sage;
    update();
}

QSize LuminousProgressBar::sizeHint() const {
    return {180, m_barHeight + 4};
}

void LuminousProgressBar::paintEvent(QPaintEvent*) {
    const ThemePalette& p = ThemeManager::instance().palette();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const double y = (height() - m_barHeight) / 2.0;
    const QRectF track(0.5, y, std::max(1.0, width() - 1.0), m_barHeight);
    const double rad = m_barHeight / 2.0;

    QPainterPath trackPath;
    trackPath.addRoundedRect(track, rad, rad);
    painter.fillPath(trackPath, p.bgInput);
    painter.setPen(QPen(p.hairline, 0.8));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(trackPath);

    if (m_displayValue <= 0.05) return;

    const double fillW = std::max<double>(m_barHeight, track.width() * (m_displayValue / 100.0));
    const QRectF fillRect(track.left(), track.top(), std::min(fillW, track.width()), track.height());
    QPainterPath fillPath;
    fillPath.addRoundedRect(fillRect, rad, rad);

    const QColor c0 = m_sageAccent ? p.accentSage : p.accentPrimary;
    const QColor c1 = c0.lighter(116);
    QLinearGradient barGrad(fillRect.topLeft(), fillRect.topRight());
    barGrad.setColorAt(0.0, c0);
    barGrad.setColorAt(1.0, c1);
    painter.fillPath(fillPath, barGrad);

    // Soft warm shimmer running along the fill while a job is active.
    if (m_active && ThemeManager::instance().microGlowEnabled() && fillRect.width() > 6.0) {
        painter.save();
        painter.setClipPath(fillPath);
        const double span = std::max(36.0, fillRect.width() * 0.42);
        const double cx = fillRect.left() + m_sweepPhase * (fillRect.width() + span * 2.0) - span;
        QLinearGradient sweep(cx - span, 0, cx + span, 0);
        QColor hi = p.sweepHighlight;
        QColor tr(hi.red(), hi.green(), hi.blue(), 0);
        sweep.setColorAt(0.0, tr);
        sweep.setColorAt(0.5, hi);
        sweep.setColorAt(1.0, tr);
        painter.fillRect(fillRect, sweep);
        painter.restore();
    }

    // Crisp specular cap on the leading edge.
    if (fillRect.width() > m_barHeight + 2.0) {
        painter.save();
        painter.setClipPath(fillPath);
        QColor capHi(255, 255, 255, p.duskFactor > 0.5 ? 34 : 96);
        painter.setPen(QPen(capHi, 1.0));
        painter.drawLine(QPointF(fillRect.right() - 1.5, fillRect.top() + 1.2),
                         QPointF(fillRect.right() - 1.5, fillRect.bottom() - 1.2));
        painter.restore();
    }
}

// ============================================================================
// BreathingDot
// ============================================================================
BreathingDot::BreathingDot(QWidget* parent) : QWidget(parent) {
    setFixedSize(18, 18);
    m_timer.setInterval(33);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        m_phase += 0.085;
        if (m_phase > 6.2831853) m_phase -= 6.2831853;
        update();
    });
    connect(&ThemeManager::instance(), &ThemeManager::paletteUpdated, this, [this]() {
        if (isVisible()) update();
    });
}

void BreathingDot::setOnline(bool online) {
    m_online = online;
    if (online && ThemeManager::instance().microGlowEnabled()) {
        if (!m_timer.isActive()) m_timer.start();
    } else {
        m_timer.stop();
        m_phase = 0.0;
    }
    update();
}

void BreathingDot::paintEvent(QPaintEvent*) {
    const ThemePalette& p = ThemeManager::instance().palette();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QPointF c(width() / 2.0, height() / 2.0);
    if (m_online) {
        const double wave = 0.5 + 0.5 * std::sin(m_phase);
        QColor halo = p.accentSage;
        halo.setAlphaF(0.10 + 0.26 * wave);
        painter.setPen(Qt::NoPen);
        painter.setBrush(halo);
        const double rHalo = 5.4 + 2.5 * wave;
        painter.drawEllipse(c, rHalo, rHalo);

        painter.setBrush(p.accentSage);
        painter.drawEllipse(c, 3.6, 3.6);
    } else {
        painter.setPen(Qt::NoPen);
        painter.setBrush(p.inkMuted);
        painter.drawEllipse(c, 3.4, 3.4);
    }
}

// ============================================================================
// ThemeTogglePill
// ============================================================================
ThemeTogglePill::ThemeTogglePill(QWidget* parent)
    : QAbstractButton(parent), m_slideAnim(this, "knobPos") {
    setCursor(Qt::PointingHandCursor);
    setFixedHeight(34);
    setFont(ThemeManager::uiFont(12, QFont::Medium));
    m_knobPos = ThemeManager::instance().isDusk() ? 1.0 : 0.0;
    m_slideAnim.setDuration(ThemeManager::kTransitionMs);
    m_slideAnim.setEasingCurve(QEasingCurve::OutCubic);

    connect(this, &QAbstractButton::clicked, this, [this]() {
        const auto applySwitch = []() { ThemeManager::instance().toggleMode(false); };
        // Silky cross-fade over the host window; runCrossFade itself falls
        // back to a plain switch when the window can't host an overlay.
        if (QWidget* win = window()) {
            ThemeTransitionOverlay::runCrossFade(win, applySwitch);
        } else {
            applySwitch();
        }
    });
    connect(&ThemeManager::instance(), &ThemeManager::modeChanged, this, [this](ThemeMode m) {
        animateTo(m == ThemeMode::Dusk ? 1.0 : 0.0);
    });
    connect(&ThemeManager::instance(), &ThemeManager::microGlowChanged, this, [this](bool enabled) {
        if (!enabled) {
            // Honour the accessibility / reduced-motion contract: snap, don't slide.
            m_slideAnim.stop();
            setKnobPos(ThemeManager::instance().isDusk() ? 1.0 : 0.0);
        }
    });
    connect(&ThemeManager::instance(), &ThemeManager::paletteUpdated, this, [this]() {
        if (isVisible()) update();
    });
}

void ThemeTogglePill::animateTo(double target) {
    m_slideAnim.stop();
    if (!ThemeManager::instance().microGlowEnabled() || qApp->property("inkdeskSmokeMode").toBool()) {
        setKnobPos(target);
        return;
    }
    if (qFuzzyCompare(1.0 + m_knobPos, 1.0 + target)) {
        setKnobPos(target);
        return;
    }
    m_slideAnim.setStartValue(m_knobPos);
    m_slideAnim.setEndValue(target);
    m_slideAnim.start();
}

void ThemeTogglePill::setKnobPos(double v) {
    m_knobPos = std::clamp(v, 0.0, 1.0);
    update();
}

void ThemeTogglePill::paintEvent(QPaintEvent*) {
    const ThemePalette& p = ThemeManager::instance().palette();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const double pillR = r.height() / 2.0;

    QPainterPath pill;
    pill.addRoundedRect(r, pillR, pillR);
    painter.fillPath(pill, p.bgInput);
    painter.setPen(QPen(p.hairline, 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(pill);

    const double pad = 3.0;
    const double halfW = (r.width() - pad * 2.0) / 2.0;
    const QRectF knob(r.left() + pad + m_knobPos * halfW, r.top() + pad, halfW,
                      r.height() - pad * 2.0);
    QPainterPath knobPath;
    knobPath.addRoundedRect(knob, knob.height() / 2.0, knob.height() / 2.0);

    // MD3 selected-segment surface: elevated card with a soft tonal shadow.
    painter.setPen(Qt::NoPen);
    QColor shadow = p.isDark() ? QColor(0, 0, 0, 90) : QColor(38, 76, 88, 26);
    painter.setBrush(shadow);
    painter.drawRoundedRect(knob.translated(0, 1.0), knob.height() / 2.0, knob.height() / 2.0);
    painter.fillPath(knobPath, p.bgCard);
    painter.setPen(QPen(p.hairlineStrong, 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(knobPath);

    painter.setFont(font());
    const QFontMetrics fm(font());
    const int iconSz = 14;
    const int gap = 6;

    auto drawSegment = [&](const QRectF& seg, const QString& label, icons::IconId icon,
                           bool active) {
        const QColor fg = active ? p.accentPrimary : p.inkSecondary;
        const int textW = fm.horizontalAdvance(label);
        const int totalW = iconSz + gap + textW;
        const double sx = seg.center().x() - totalW / 2.0;
        const double iy = seg.center().y() - iconSz / 2.0;
        icons::paint(painter, icon, QRectF(sx, iy, iconSz, iconSz), fg, 1.6);
        painter.setPen(fg);
        painter.drawText(QRectF(sx + iconSz + gap, seg.top(), textW + 1.0, seg.height()),
                         Qt::AlignVCenter | Qt::AlignLeft, label);
    };

    const QRectF leftSeg(r.left() + pad, r.top(), halfW, r.height());
    const QRectF rightSeg(r.left() + pad + halfW, r.top(), halfW, r.height());

    drawSegment(leftSeg, QStringLiteral("晨纸"), icons::IconId::Sun, m_knobPos < 0.5);
    drawSegment(rightSeg, QStringLiteral("昏纸"), icons::IconId::Moon, m_knobPos >= 0.5);
}

// ============================================================================
// TagBadge — MD3 assist chip
// ============================================================================
TagBadge::TagBadge(const QString& text, Tone tone, QWidget* parent)
    : QWidget(parent), m_text(text), m_tone(tone) {
    setFont(ThemeManager::uiFont(11, QFont::Medium));
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(&ThemeManager::instance(), &ThemeManager::paletteUpdated, this, [this]() {
        if (isVisible()) update();
    });
}

void TagBadge::setBadge(const QString& text, Tone tone) {
    if (m_text == text && m_tone == tone) return;
    m_text = text;
    m_tone = tone;
    updateGeometry();
    update();
}

QSize TagBadge::sizeHint() const {
    const QFontMetrics fm(font());
    return {fm.horizontalAdvance(m_text) + 20, 22};
}

void TagBadge::paintEvent(QPaintEvent*) {
    const ThemePalette& p = ThemeManager::instance().palette();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    QColor bg = p.bgInput;
    QColor fg = p.textSecondary;
    QColor edge = p.hairline;

    switch (m_tone) {
    case Tone::Accent: bg = p.accentSoft; fg = p.accentPrimary; edge = withAlphaFactor(p.accentPrimary, 0.22); break;
    case Tone::Sage:   bg = p.accentSageSoft; fg = p.accentSage; edge = withAlphaFactor(p.accentSage, 0.24); break;
    case Tone::Warn:   bg = p.accentWarnSoft; fg = p.accentWarn; edge = withAlphaFactor(p.accentWarn, 0.24); break;
    case Tone::Danger: bg = QColor(p.accentDanger.red(), p.accentDanger.green(), p.accentDanger.blue(), 32);
                       fg = p.accentDanger;
                       edge = withAlphaFactor(p.accentDanger, 0.26);
                       break;
    case Tone::Neutral:
    default: break;
    }

    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const double rad = std::min(r.height() / 2.0, 8.0);
    QPainterPath path;
    path.addRoundedRect(r, rad, rad);
    painter.fillPath(path, bg);
    painter.setPen(QPen(edge, 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(path);

    painter.setPen(fg);
    painter.setFont(font());
    painter.drawText(r, Qt::AlignCenter, m_text);
}

// ============================================================================
// ToastBanner
// ============================================================================
ToastBanner::ToastBanner(QWidget* parent)
    : QWidget(parent), m_revealAnim(this, "revealProgress") {
    setObjectName(QStringLiteral("inkdeskToastBanner"));
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setFont(ThemeManager::uiFont(12, QFont::Medium));
    hide();

    m_holdTimer.setSingleShot(true);
    connect(&m_holdTimer, &QTimer::timeout, this, [this]() { startHide(); });

    m_revealAnim.setDuration(240);
    m_revealAnim.setEasingCurve(QEasingCurve::OutCubic);
    connect(&m_revealAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        setRevealProgress(v.toDouble());
    });
    connect(&m_revealAnim, &QVariantAnimation::finished, this, [this]() {
        if (m_revealProgress <= 0.001) hide();
    });

    connect(&ThemeManager::instance(), &ThemeManager::paletteUpdated, this, [this]() {
        if (isVisible()) update();
    });
}

ToastBanner::~ToastBanner() = default;

void ToastBanner::setRevealProgress(double v) {
    m_revealProgress = std::clamp(v, 0.0, 1.0);
    update();
}

QSize ToastBanner::sizeHint() const {
    const QFontMetrics fm(font());
    int textW = fm.horizontalAdvance(m_text);
    // Long messages wrap within the parent width; clamp to a comfortable snackbar.
    const int maxW = parentWidget() ? std::max(280, parentWidget()->width() - 120) : 560;
    textW = std::min(textW, maxW - 52);
    return {std::max(180, textW + 52), 42};
}

void ToastBanner::showMessage(const QString& text, bool isError, int durationMs) {
    m_text = text;
    m_isError = isError;
    m_durationMs = std::max(600, durationMs);

    resize(sizeHint());
    repositionInParent();
    show();
    raise();

    m_holdTimer.stop();
    m_revealAnim.stop();
    m_revealAnim.setDuration(m_revealProgress < 0.01 ? 240 : 160);
    m_revealAnim.setStartValue(m_revealProgress);
    m_revealAnim.setEndValue(1.0);
    m_revealAnim.start();

    m_holdTimer.start(m_durationMs);
}

void ToastBanner::dismiss() {
    startHide();
}

void ToastBanner::startHide() {
    m_holdTimer.stop();
    m_revealAnim.stop();
    m_revealAnim.setDuration(200);
    m_revealAnim.setStartValue(m_revealProgress);
    m_revealAnim.setEndValue(0.0);
    m_revealAnim.start();
}

void ToastBanner::repositionInParent() {
    QWidget* host = parentWidget();
    if (!host) return;
    const int margin = 26;
    const int y = host->height() - height() - margin;
    const int x = (host->width() - width()) / 2;
    move(std::max(margin, x), std::max(margin, y));
}

void ToastBanner::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    repositionInParent();
}

bool ToastBanner::eventFilter(QObject* watched, QEvent* event) {
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        if (isVisible()) {
            resize(sizeHint());
            repositionInParent();
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ToastBanner::paintEvent(QPaintEvent*) {
    if (m_revealProgress <= 0.001) return;

    const ThemePalette& p = ThemeManager::instance().palette();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setOpacity(std::clamp(m_revealProgress, 0.0, 1.0));

    // Slide-up: the surface travels the last 16px while it fades in.
    const double slide = (1.0 - m_revealProgress) * 16.0;
    const QRectF r = QRectF(rect()).translated(0.0, slide).adjusted(1.0, 1.0, -1.0, -1.0);
    if (r.width() <= 2.0 || r.height() <= 2.0) return;

    const double radius = std::min(12.0, r.height() / 2.0);
    QPainterPath path;
    path.addRoundedRect(r, radius, radius);

    // Soft ambient drop shadow (two low-alpha layers, no QGraphicsEffect).
    painter.setPen(Qt::NoPen);
    painter.setBrush(p.isDark() ? QColor(0, 0, 0, 110) : QColor(38, 76, 88, 26));
    painter.drawRoundedRect(r.translated(0, 2.5), radius, radius);

    painter.fillPath(path, p.bgCard);

    // Warm elevated top sheen.
    painter.save();
    painter.setClipPath(path);
    QLinearGradient sheen(0, r.top(), 0, r.bottom());
    const int hi = p.duskFactor > 0.5 ? 22 : 96;
    sheen.setColorAt(0.0, QColor(255, 255, 255, hi));
    sheen.setColorAt(0.55, QColor(255, 255, 255, 0));
    painter.fillRect(r, sheen);
    painter.restore();

    painter.setPen(QPen(p.hairlineStrong, 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(path);

    // Accent / danger indicator dot.
    const QColor dot = m_isError ? p.accentDanger : p.accentPrimary;
    const QPointF dotCenter(r.left() + 17.0, r.center().y());
    QColor halo = dot;
    halo.setAlphaF(0.2f);
    painter.setPen(Qt::NoPen);
    painter.setBrush(halo);
    painter.drawEllipse(dotCenter, 7.0, 7.0);
    painter.setBrush(dot);
    painter.drawEllipse(dotCenter, 3.6, 3.6);

    painter.setPen(m_isError ? p.accentDanger : p.textPrimary);
    painter.setFont(font());
    const QRectF textRect(r.left() + 30.0, r.top(), r.width() - 42.0, r.height());
    painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                     painter.fontMetrics().elidedText(m_text, Qt::ElideRight,
                                                      static_cast<int>(textRect.width())));
}

ToastBanner* ToastBanner::instanceFor(QWidget* anchor) {
    if (!anchor) return nullptr;
    QWidget* host = anchor->window() ? anchor->window() : anchor;

    if (auto* existing = host->findChild<ToastBanner*>(QStringLiteral("inkdeskToastBanner"))) {
        return existing;
    }
    auto* banner = new ToastBanner(host);
    host->installEventFilter(banner);
    banner->resize(banner->sizeHint());
    banner->repositionInParent();
    return banner;
}

void ToastBanner::post(QWidget* anchor, const QString& text, bool isError, int durationMs) {
    if (auto* banner = instanceFor(anchor)) {
        banner->showMessage(text, isError, durationMs);
    }
}

} // namespace inkdesk
