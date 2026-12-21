#pragma once

#include "theme/MdIcons.h"

#include <QAbstractButton>
#include <QEasingCurve>
#include <QFrame>
#include <QPointF>
#include <QPropertyAnimation>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>

namespace inkdesk {

// ---------------------------------------------------------------------------
// GlowCard — MD3 elevated surface (16px radius, bgCard, 1px hairline that
// transitions to hairlineStrong on hover) with a restrained warm micro-glow
// that follows the cursor and a subtle specular top inner highlight.
// ---------------------------------------------------------------------------
class GlowCard : public QWidget {
    Q_OBJECT
    Q_PROPERTY(double hoverProgress READ hoverProgress WRITE setHoverProgress)
public:
    explicit GlowCard(QWidget* parent = nullptr);

    void setRadius(int radiusPx);
    int radius() const { return m_radius; }
    void setInteractive(bool interactive);
    void setSelected(bool selected);
    bool isSelected() const { return m_selected; }
    void setDashedBorder(bool dashed);

    double hoverProgress() const { return m_hoverProgress; }
    void setHoverProgress(double v);

signals:
    void clicked();

protected:
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    int m_radius = 16;
    bool m_interactive = true;
    bool m_selected = false;
    bool m_dashed = false;
    double m_hoverProgress = 0.0;
    QPointF m_cursorPos{-1000, -1000};
    QPropertyAnimation m_hoverAnim;
};

// ---------------------------------------------------------------------------
// GlowButton — MD3 pill button (radius = min(18, height/2)) with an optional
// leading vector icon, a smooth hover state layer and a Material ripple that
// expands from the click point and fades out over 320ms (OutCubic).
// ---------------------------------------------------------------------------
class GlowButton : public QAbstractButton {
    Q_OBJECT
    Q_PROPERTY(double hoverProgress READ hoverProgress WRITE setHoverProgress)
    Q_PROPERTY(double rippleRadius READ rippleRadius WRITE setRippleRadius)
    Q_PROPERTY(double rippleOpacity READ rippleOpacity WRITE setRippleOpacity)
public:
    enum class Variant {
        Primary,
        Subtle,
        Ghost,
        Danger
    };

    explicit GlowButton(const QString& text = {}, Variant variant = Variant::Subtle,
                        QWidget* parent = nullptr);

    void setVariant(Variant v);
    Variant variant() const { return m_variant; }

    // Optional leading Material icon. Default IconId::None keeps old callers safe.
    void setIconId(icons::IconId id);
    icons::IconId iconId() const { return m_iconId; }
    void setIconSize(int px);

    double hoverProgress() const { return m_hoverProgress; }
    void setHoverProgress(double v);
    double rippleRadius() const { return m_rippleRadius; }
    void setRippleRadius(double v);
    double rippleOpacity() const { return m_rippleOpacity; }
    void setRippleOpacity(double v);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    void startRipple(const QPointF& origin);
    QRectF iconRect() const;
    int effectiveRadius() const;

    Variant m_variant = Variant::Subtle;
    icons::IconId m_iconId = icons::IconId::None;
    int m_iconSize = 16;
    double m_hoverProgress = 0.0;
    QPointF m_cursorPos{-1000, -1000};

    QPointF m_rippleCenter;
    double m_rippleRadius = 0.0;
    double m_rippleMaxRadius = 0.0;
    double m_rippleOpacity = 0.0;
    QPropertyAnimation m_hoverAnim;
    QVariantAnimation m_rippleAnim;
};

// ---------------------------------------------------------------------------
// LuminousProgressBar — 6px rounded MD3 track, animated fill, warm shimmer.
// ---------------------------------------------------------------------------
class LuminousProgressBar : public QWidget {
    Q_OBJECT
    Q_PROPERTY(double displayValue READ displayValue WRITE setDisplayValue)
public:
    explicit LuminousProgressBar(QWidget* parent = nullptr);

    void setValue(int percent); // 0..100
    int value() const { return m_value; }
    void setActive(bool active);
    void setBarHeight(int px);
    void setUseSageAccent(bool sage);

    double displayValue() const { return m_displayValue; }
    void setDisplayValue(double v);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    int m_value = 0;
    double m_displayValue = 0.0;
    int m_barHeight = 6;
    bool m_active = false;
    bool m_sageAccent = false;
    double m_sweepPhase = 0.0;
    QTimer m_timer;
    QPropertyAnimation m_valueAnim;
};

// ---------------------------------------------------------------------------
// BreathingDot — ambient status dot for KPW6 connection.
// ---------------------------------------------------------------------------
class BreathingDot : public QWidget {
    Q_OBJECT
public:
    explicit BreathingDot(QWidget* parent = nullptr);

    void setOnline(bool online);
    QSize sizeHint() const override { return {18, 18}; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    bool m_online = false;
    double m_phase = 0.0;
    QTimer m_timer;
};

// ---------------------------------------------------------------------------
// ThemeTogglePill — "晨纸" / "昏纸" pill with crisp vector sun/moon icons and a
// smooth sliding knob. Snaps instantly when micro-glow is disabled.
// ---------------------------------------------------------------------------
class ThemeTogglePill : public QAbstractButton {
    Q_OBJECT
    Q_PROPERTY(double knobPos READ knobPos WRITE setKnobPos)
public:
    explicit ThemeTogglePill(QWidget* parent = nullptr);

    double knobPos() const { return m_knobPos; }
    void setKnobPos(double v);
    QSize sizeHint() const override { return {176, 34}; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void animateTo(double target);

    double m_knobPos = 0.0;
    QPropertyAnimation m_slideAnim;
};

// ---------------------------------------------------------------------------
// TagBadge — MD3 assist chip: pill / 8px, soft semantic tonal tint.
// ---------------------------------------------------------------------------
class TagBadge : public QWidget {
    Q_OBJECT
public:
    enum class Tone { Neutral, Accent, Sage, Warn, Danger };
    explicit TagBadge(const QString& text = {}, Tone tone = Tone::Neutral,
                      QWidget* parent = nullptr);

    void setBadge(const QString& text, Tone tone);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QString m_text;
    Tone m_tone = Tone::Neutral;
};

// ---------------------------------------------------------------------------
// ToastBanner — floating bottom-center MD3 snackbar. Slide-up + fade-in/out is
// driven entirely by QVariantAnimation and a custom paintEvent opacity so no
// QGraphicsOpacityEffect is involved (no repaint glitches).
//
// ToastBanner::showMessage() is a convenience static that lazily creates a
// per-window singleton banner and forwards to it.
// ---------------------------------------------------------------------------
class ToastBanner : public QWidget {
    Q_OBJECT
    Q_PROPERTY(double revealProgress READ revealProgress WRITE setRevealProgress)
public:
    explicit ToastBanner(QWidget* parent = nullptr);
    ~ToastBanner() override;

    // isError == false -> accent indicator dot; true -> danger indicator dot.
    void showMessage(const QString& text, bool isError = false, int durationMs = 2800);
    void dismiss();

    double revealProgress() const { return m_revealProgress; }
    void setRevealProgress(double v);

    bool isErrorToast() const { return m_isError; }
    QString messageText() const { return m_text; }

    // Convenience: show on the banner attached to @p anchor's window.
    static ToastBanner* instanceFor(QWidget* anchor);
    static void post(QWidget* anchor, const QString& text, bool isError = false,
                     int durationMs = 2800);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void repositionInParent();
    void startHide();

    QString m_text;
    bool m_isError = false;
    double m_revealProgress = 0.0; // 0 = hidden, 1 = fully shown
    int m_durationMs = 2800;
    QTimer m_holdTimer;
    QPropertyAnimation m_revealAnim;
};

} // namespace inkdesk
