// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/island/island_view.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>

#include "shell/island/island_calendar.h"
#include "shell/island/island_theme.h"

#include "base/i18n.h"
#include "base/locale.h"
#include "base/url.h"
#include "shell/controlcenter/panel_style.h"
#include "ui/image_view.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"

namespace bayu::shell {

using bayu::i18n::tr;

namespace {

// The action pills' horizontal padding and the gap between them.
constexpr double kActionPadding = 12;
constexpr double kActionGap = 8;
// The title row's gap between the icon and the title.
constexpr double kIconGap = 10;
// The persistent clock chip's leading gap from the task content.
constexpr double kClockChipGap = 10;
// The collapsed pill's gap between the icon and the title.
constexpr double kCollapsedGap = 8;
// The close button's side and the title's right gap to it.
constexpr double kCloseSize = 26;
constexpr double kTitleCloseGap = 8;
// The subtitle line's height and the percent label's width.
constexpr double kSubtitleHeight = 16;
constexpr double kPercentWidth = 44;
// The collapsed privacy indicators: one 14 px icon per active sensor.
constexpr double kPrivacyIconSize = 14;
constexpr double kPrivacyIconGap = 2;
// The entrance/exit scale: 0.85 at presence 0, 1 at presence 1.
constexpr double kPresenceScaleMin = 0.85;
// The collapsed multi-task notch: chip inner padding, icon/text gaps and the
// clock chip's inner padding.
constexpr double kBarChipPadH = 8;
constexpr double kBarIconGap = 6;
constexpr double kBarTitleWaveGap = 6;
constexpr double kBarPercentGap = 5;
constexpr double kClockChipPadH = 10;
constexpr double kPlayRingStroke = 1.7;

// Theme-aware island palette: the shell follows Pitaloka's live theme tokens
// through the module-local island_theme.h extension. The surface stays an
// obsidian notch in both light and dark themes so it keeps AA contrast over
// transparent panels and bright wallpapers.
bool islandDark()
{
    return ui::Theme::current().darkMode;
}

ui::Color islandShellFill()
{
    return islandTheme().surface;
}

ui::Color islandText()
{
    return islandTheme().textPrimary;
}

ui::Color islandMutedText()
{
    return islandTheme().textMuted;
}

ui::Color islandSurfaceInk(double alpha)
{
    return ui::Color::rgb(0xFFFFFFu).withAlpha(alpha);
}

ui::Color islandAccent()
{
    return islandTheme().accent;
}

ui::Color withAlpha(const ui::Color &color, double alpha)
{
    // `alpha` scales the colour's own alpha (0–255) as a fraction; clamping
    // the raw byte product to [0, 1] snapped every translucent fill opaque.
    return color.withAlpha(std::clamp(color.a / 255.0 * alpha, 0.0, 1.0));
}

std::string percentText(double progress)
{
    char buffer[8];
    std::snprintf(buffer, sizeof buffer, "%d%%", int(std::lround(std::clamp(progress, 0.0, 100.0))));
    return buffer;
}

double hubFontScale()
{
    return std::clamp(ui::Theme::current().fontPointSize / 9.0, 0.85, 1.15);
}

double hubFont(double px)
{
    return std::round(px * hubFontScale());
}

bool privacyHasSensor(const IslandActivity &activity, const char *sensor)
{
    return activity.icon.find(sensor) != std::string::npos;
}

double privacyWidth(const IslandActivity &activity)
{
    const int count = (privacyHasSensor(activity, "camera") ? 1 : 0)
                     + (privacyHasSensor(activity, "microphone") ? 1 : 0);
    if (count == 0)
        return kPrivacyIconSize;
    return count * kPrivacyIconSize + (count - 1) * kPrivacyIconGap;
}

// Draws the active capture sensors' icons centred in `area`; `side` is each
// icon's side. Falls back to the old green dot if neither sensor is named.
void paintPrivacyIcons(ui::Painter &painter, const IslandActivity &activity, const ui::RectF &area,
                        double side, double alpha)
{
    const bool camera = privacyHasSensor(activity, "camera");
    const bool microphone = privacyHasSensor(activity, "microphone");
    if (!camera && !microphone) {
        const double d = std::min(6.0, area.width);
        const ui::RectF dot{area.x + (area.width - d) / 2.0, area.y + (area.height - d) / 2.0, d, d};
        painter.drawShadow(dot, d / 2.0, 4, ui::accent::green.withAlpha(0.45 * alpha));
        painter.fillEllipse(dot, ui::accent::green.withAlpha(0.95 * alpha));
        return;
    }
    const double gap = camera && microphone ? kPrivacyIconGap : 0;
    const double total = (camera ? side : 0) + (microphone ? side : 0) + gap;
    double x = area.x + (area.width - total) / 2.0;
    const double y = area.y + (area.height - side) / 2.0;
    auto draw = [&](const char *name, const ui::Color &color) {
        const std::string file = panel::artwork(name, islandDark());
        if (!file.empty())
            painter.drawSvg(file, ui::RectF{x, y, side, side}, color.withAlpha(alpha));
        x += side + gap;
    };
    if (camera)
        draw("camera", ui::accent::green);
    if (microphone)
        draw("microphone", ui::accent::orange);
}

// A Label that edge-fades its own glyphs while the marquee scrolls: when the
// mask is armed, the text renders into an offscreen layer which is then drawn
// back through a kDstIn horizontal alpha gradient — opaque in the centre,
// fading at the slot's edges — so the fade acts on the real text pixels, not
// a surface-coloured patch over them. When disarmed (the title fits its
// slot), the label paints directly with no layer.
} // namespace

class MarqueeLabel : public ui::Label
{
public:
    // The mask's slot bounds, in the label's own coordinates, and the
    // marquee's scroll offset (a left fade only once the text has scrolled
    // past the slot's leading edge).
    bool maskArmed = false;
    ui::RectF maskRect;
    double maskScrollOffset = 0;

protected:
    void paint(ui::Painter &painter) override
    {
        if (!maskArmed || maskRect.width <= 0 || maskRect.height <= 0) {
            Label::paint(painter);
            return;
        }
        // The text first, into the layer.
        painter.beginLayer(maskRect);
        Label::paint(painter);
        // Then the layer comes back with a kDstIn alpha gradient: opaque from
        // the leading fade's end on, fading to transparent at the leading
        // edge when the text has scrolled past the slot's start.
        const double fadeW = std::min(18.0, maskRect.width * 0.25);
        const bool fadeLeft = maskScrollOffset > 0.5;
        painter.endHorizontalAlphaFade(fadeLeft ? fadeW / maskRect.width : 1.0);
    }
};

namespace {

ui::RectF lerpRect(const ui::RectF &a, const ui::RectF &b, double t)
{
    return ui::RectF{a.x + (b.x - a.x) * t,
                     a.y + (b.y - a.y) * t,
                     a.width + (b.width - a.width) * t,
                     a.height + (b.height - a.height) * t};
}

IslandGeometry lerpGeometry(const IslandGeometry &a, const IslandGeometry &b, double t)
{
    return IslandGeometry{a.width + (b.width - a.width) * t,
                          a.height + (b.height - a.height) * t,
                          a.radius + (b.radius - a.radius) * t};
}

// A compact circular progress ring: muted track + Pitaloka accent arc.
void paintProgressRing(ui::Painter &painter, const ui::RectF &rect, double progress,
                        const IslandTheme &theme, double alpha)
{
    const double stroke = IslandMetrics::kBarRingStroke;
    const ui::RectF ring{rect.x + stroke / 2.0, rect.y + stroke / 2.0,
                          rect.width - stroke, rect.height - stroke};
    ui::Path track;
    track.addEllipse(ring);
    painter.strokePath(track, withAlpha(theme.track, alpha), stroke, ui::LineCap::Round,
                        ui::LineJoin::Round);
    const double fraction = std::clamp(progress / 100.0, 0.0, 1.0);
    if (fraction > 0.001) {
        ui::Path arc;
        arc.arcTo(ring, -90.0, 360.0 * fraction);
        painter.strokePath(arc, withAlpha(theme.accent, alpha), stroke, ui::LineCap::Round,
                            ui::LineJoin::Round);
    }
}

void paintDownloadIcon(ui::Painter &painter, const ui::RectF &rect, const ui::Color &ink)
{
    const double cx = rect.x + rect.width / 2.0;
    const double cy = rect.y + rect.height / 2.0;
    ui::Path arrow;
    arrow.moveTo(cx, cy - 3.6);
    arrow.lineTo(cx, cy + 3.6);
    arrow.moveTo(cx - 3.0, cy + 0.6);
    arrow.lineTo(cx, cy + 3.6);
    arrow.lineTo(cx + 3.0, cy + 0.6);
    painter.strokePath(arrow, ink, 1.6, ui::LineCap::Round, ui::LineJoin::Round);
}

void paintCopyIcon(ui::Painter &painter, const ui::RectF &rect, const ui::Color &ink)
{
    const double cx = rect.x + rect.width / 2.0;
    const double cy = rect.y + rect.height / 2.0;
    ui::Path back;
    back.addRoundedRect(ui::RectF{cx - 2.4, cy - 4.4, 6.4, 7.4}, 1.6, 1.6);
    ui::Path front;
    front.addRoundedRect(ui::RectF{cx - 4.0, cy - 2.0, 6.4, 7.4}, 1.6, 1.6);
    painter.strokePath(back, ink, 1.4, ui::LineCap::Round, ui::LineJoin::Round);
    painter.strokePath(front, ink, 1.4, ui::LineCap::Round, ui::LineJoin::Round);
}

// The idle pill's notification bell: a crisp 1.5 px outline (dome, lip and
// clapper), optically centred in its ~13 px slot, following paintDownloadIcon.
void paintBellIcon(ui::Painter &painter, const ui::RectF &rect, const ui::Color &ink)
{
    const double cx = rect.x + rect.width / 2.0;
    const double cy = rect.y + rect.height / 2.0;
    ui::Path bell;
    // The dome: flared shoulders down to the lip.
    bell.moveTo(cx - 5.2, cy + 3.6);
    bell.cubicTo(cx - 5.2, cy + 1.2, cx - 5.0, cy + 0.8, cx - 5.0, cy - 0.6);
    bell.cubicTo(cx - 5.0, cy - 4.4, cx - 2.8, cy - 6.4, cx, cy - 6.4);
    bell.cubicTo(cx + 2.8, cy - 6.4, cx + 5.0, cy - 4.4, cx + 5.0, cy - 0.6);
    bell.cubicTo(cx + 5.0, cy + 0.8, cx + 5.2, cy + 1.2, cx + 5.2, cy + 3.6);
    bell.close();
    painter.fillPath(bell.stroked(1.5, ui::LineCap::Round, ui::LineJoin::Round), ink);
    // The clapper: a small arc under the lip.
    ui::Path clapper;
    clapper.moveTo(cx - 1.8, cy + 6.0);
    clapper.cubicTo(cx - 1.0, cy + 6.8, cx + 1.0, cy + 6.8, cx + 1.8, cy + 6.0);
    painter.fillPath(clapper.stroked(1.5, ui::LineCap::Round, ui::LineJoin::Round), ink);
}

// The fallback icon when album art is missing, loading or failed: a rotating
// sweep-gradient accent play-ring, spring-damped to rest when paused.
void paintPlayRing(ui::Painter &painter, const ui::RectF &rect, const IslandTheme &theme,
                    double phase, double spin, double alpha)
{
    const ui::RectF ring{rect.x + kPlayRingStroke / 2.0, rect.y + kPlayRingStroke / 2.0,
                          rect.width - kPlayRingStroke, rect.height - kPlayRingStroke};
    ui::Path track;
    track.addEllipse(ring);
    painter.strokePath(track, withAlpha(theme.accent, 0.28 * alpha), 1.2, ui::LineCap::Round,
                        ui::LineJoin::Round);
    const double sweep = M_PI * 1.45;
    constexpr int kSegments = 3;
    for (int i = 0; i < kSegments; ++i) {
        ui::Path arc;
        arc.arcTo(ring, phase + sweep * double(i) / kSegments, sweep / kSegments + 0.06);
        painter.strokePath(arc, withAlpha(theme.accent, alpha * (0.95 - i * 0.28)),
                            kPlayRingStroke, ui::LineCap::Round, ui::LineJoin::Round);
    }
    const double cx = rect.x + rect.width / 2.0 + 0.6;
    const double cy = rect.y + rect.height / 2.0;
    const double half = std::min(rect.width, rect.height) * 0.22;
    ui::Path play;
    play.moveTo(cx - half * 0.75, cy - half);
    play.lineTo(cx + half * 0.95, cy);
    play.lineTo(cx - half * 0.75, cy + half);
    play.close();
    painter.fillPath(play, withAlpha(theme.accent, alpha * (0.6 + 0.4 * spin)));
}

// Four minimal vertical equalizer bars: animated in primary ink + accent
// while playing, flat and damped when paused.
void paintWaveform(ui::Painter &painter, const ui::RectF &rect, const IslandTheme &theme,
                     double phase, double energy, double alpha)
{
    const int bars = IslandMetrics::kBarWaveformBars;
    const double gap = 2.0;
    const double barW = std::max(1.5, (rect.width - gap * (bars - 1)) / bars);
    for (int i = 0; i < bars; ++i) {
        const double wobble = 0.5 + 0.5 * std::sin(phase * (5.0 + i * 0.7) + i * 1.1);
        const double level = 0.22 + 0.78 * wobble * std::clamp(energy, 0.0, 1.0);
        const double h = std::max(4.0, rect.height * level);
        const double x = rect.x + i * (barW + gap);
        const double y = rect.y + (rect.height - h) / 2.0;
        const ui::Color ink = i == bars / 2 ? withAlpha(theme.accent, alpha)
                                             : withAlpha(theme.textPrimary, alpha * 0.9);
        // A capped radius reads as a crisp vertical bar, never a tiny dot.
        painter.fillRoundedRect(ui::RectF{x, y, barW, h}, std::min(barW / 2.0, 1.5), ink);
    }
}

} // namespace

// --- IslandMorph ---

IslandMorph::IslandMorph(ui::Window *window)
    : ui::FrameClient(window)
{
}

void IslandMorph::morphTo(double progress)
{
    m_progress.setTarget(progress);
    if (!isTicking()) {
        // Re-anchored on the next tick, keeping the spring's place.
        m_lastNs = 0;
        startTicking();
    }
}

void IslandMorph::snap(double progress)
{
    m_progress.snap(progress);
    stopTicking();
    if (onUpdate)
        onUpdate(progress);
}

void IslandMorph::tick(uint64_t frameTimeNs)
{
    if (!m_lastNs) {
        m_lastNs = frameTimeNs;
        return;
    }
    const double dt = double(frameTimeNs - m_lastNs) / 1e9;
    m_lastNs = frameTimeNs;
    m_progress.step(dt);
    if (onUpdate)
        onUpdate(m_progress.position());
    if (m_progress.atRest()) {
        stopTicking();
        if (onSettled)
            onSettled();
    }
}

void IslandGap::kick(double from)
{
    // Start the spring at `from` with the rest as its target; it glides
    // there with the island's tuning (a soft overshoot at ~3 Hz).
    m_gap.snap(from);
    m_gap.setTarget(IslandMetrics::kElasticGap);
    if (!isTicking()) {
        // Re-anchored on the next tick, keeping the spring's place.
        m_lastNs = 0;
        startTicking();
    }
}

void IslandGap::tick(uint64_t frameTimeNs)
{
    if (!m_lastNs) {
        m_lastNs = frameTimeNs;
        return;
    }
    const double dt = double(frameTimeNs - m_lastNs) / 1e9;
    m_lastNs = frameTimeNs;
    m_gap.step(dt);
    if (onGap)
        onGap();
    if (m_gap.atRest())
        stopTicking();
}

IslandBreath::IslandBreath(ui::Window *window)
    : ui::FrameClient(window)
{
}

void IslandBreath::setHovered(bool hovered)
{
    const double target = hovered ? 1.0 : 0.0;
    if (m_breath.target() == target)
        return;
    m_breath.setTarget(target);
    if (!isTicking()) {
        m_lastNs = 0;
        startTicking();
    }
}

void IslandBreath::tick(uint64_t frameTimeNs)
{
    if (!m_lastNs) {
        m_lastNs = frameTimeNs;
        return;
    }
    const double dt = double(frameTimeNs - m_lastNs) / 1e9;
    m_lastNs = frameTimeNs;
    m_breath.step(dt);
    if (onBreath)
        onBreath();
    if (m_breath.atRest())
        stopTicking();
}

// --- IslandActionView ---

IslandActionView::IslandActionView(std::string label)
{
    // The skip controls show a subtle disc on hover, so track the pointer.
    setTracksHover(true);
    m_label = addChild<ui::Label>();
    m_label->setText(std::move(label));
    m_label->setFontSize(12);
    m_label->setTextAlignment(ui::Label::TextAlignment::Center);
    m_label->setVerticallyCentered(true);
    m_label->setElide(ui::Label::Elide::Right);
    // The pill crossfades with the morph's opacity; a disabled fade would
    // fight it.
    m_label->setFadesWhenDisabled(false);
    m_label->setColor(ui::ColorRecipe(islandText()));
}

void IslandActionView::setLabel(std::string label)
{
    m_label->setText(std::move(label));
    requestLayout();
}

void IslandActionView::setFill(uint32_t rgb)
{
    m_fill = rgb;
    // The pill always sits on the obsidian notch, in both themes: its ink is
    // the island's light-on-obsidian token (the fill itself is now also
    // dark-on-dark, so the contrast rule agrees with it).
    m_label->setColor(ui::ColorRecipe(islandText()));
    requestPaint();
}

void IslandActionView::setCircular(bool circular, double diameter)
{
    m_circular = circular;
    m_diameter = diameter;
    requestLayout();
    requestPaint();
}

void IslandActionView::setPrimary(bool primary)
{
    m_primary = primary;
    requestPaint();
}

void IslandActionView::setIconFile(std::string file)
{
    m_iconFile = std::move(file);
    // The icon stands in for the label's glyph; without one, the label shows.
    m_label->setVisible(m_iconFile.empty());
    requestPaint();
}

void IslandActionView::setStyle(Style style)
{
    m_style = style;
    // Restyle the label to suit the surface: the hub's Card and Toggle use a
    // left-aligned label (the vector icon is drawn beside it by the island),
    // the Ghost is a quiet centred text button, the Pill keeps the default.
    switch (style) {
    case Style::Card:
        m_label->setTextAlignment(ui::Label::TextAlignment::Left);
        m_label->setFontSize(13);
        m_label->setColor(ui::ColorRecipe(islandText()));
        break;
    case Style::Toggle:
        m_label->setTextAlignment(ui::Label::TextAlignment::Left);
        m_label->setFontSize(12);
        // Word-friendly wrapping as a fallback; the dynamic tile width keeps
        // typical labels on one line so words never break mid-string.
        m_label->setWrap(true);
        m_label->setColor(ui::ColorRecipe(islandText()));
        break;
    case Style::Ghost:
        m_label->setTextAlignment(ui::Label::TextAlignment::Center);
        m_label->setFontSize(12);
        m_label->setColor(ui::ColorRecipe(islandMutedText()));
        break;
    case Style::Pill:
    default:
        break;
    }
    requestLayout();
    requestPaint();
}

void IslandActionView::setActive(bool active)
{
    m_active = active;
    requestPaint();
}

void IslandActionView::setToggleIcon(ToggleIcon icon)
{
    m_toggleIcon = icon;
    requestPaint();
}

void IslandActionView::setChevron(int direction)
{
    m_chevron = direction < 0 ? -1 : (direction > 0 ? 1 : 0);
    requestPaint();
}

ui::SizeF IslandActionView::labelSize() const
{
    return m_label->preferredSize();
}

void IslandActionView::paintToggleIcon(ui::Painter &painter, double cx, double cy,
                                       const ui::Color &ink) const
{
    constexpr double kPi = 3.14159265358979323846;
    constexpr double kStroke = 1.5;
    switch (m_toggleIcon) {
    case ToggleIcon::Moon: {
        // Crescent: a disc with an offset disc cut out (even-odd).
        ui::Path moon;
        moon.setFillRule(ui::Path::FillRule::EvenOdd);
        moon.addEllipse(ui::RectF{cx - 7, cy - 7, 14, 14});
        moon.addEllipse(ui::RectF{cx - 3.5, cy - 9.5, 14, 14});
        painter.fillPath(moon, ink);
        break;
    }
    case ToggleIcon::Sun: {
        // Sun / warm light: a filled centre disc with eight short rays.
        painter.fillEllipse(ui::RectF{cx - 3.5, cy - 3.5, 7, 7}, ink);
        ui::Path rays;
        for (int a = 0; a < 8; ++a) {
            const double ang = a * kPi / 4.0;
            rays.moveTo(cx + 5.5 * std::cos(ang), cy + 5.5 * std::sin(ang));
            rays.lineTo(cx + 7.5 * std::cos(ang), cy + 7.5 * std::sin(ang));
        }
        painter.fillPath(rays.stroked(kStroke, ui::LineCap::Round, ui::LineJoin::Round), ink);
        break;
    }
    case ToggleIcon::Stopwatch: {
        // Stopwatch: a body ring, a stem button on top and a hand.
        ui::Path body;
        body.addEllipse(ui::RectF{cx - 6, cy - 4.5, 12, 12});
        painter.fillPath(body.stroked(kStroke, ui::LineCap::Round, ui::LineJoin::Round), ink);
        painter.fillRect(ui::RectF{cx - 1.5, cy - 8, 3, 3}, ink);
        ui::Path hand;
        hand.moveTo(cx, cy + 1.5);
        hand.lineTo(cx, cy - 1.5);
        painter.fillPath(hand.stroked(kStroke, ui::LineCap::Round, ui::LineJoin::Round), ink);
        break;
    }
    case ToggleIcon::Speaker: {
        // Speaker: a filled cone plus two sound-wave arcs.
        ui::Path spk;
        spk.moveTo(cx - 7, cy - 2.5);
        spk.lineTo(cx - 4, cy - 2.5);
        spk.lineTo(cx - 0.5, cy - 5.5);
        spk.lineTo(cx - 0.5, cy + 5.5);
        spk.lineTo(cx - 4, cy + 2.5);
        spk.lineTo(cx - 7, cy + 2.5);
        spk.close();
        painter.fillPath(spk, ink);
        ui::Path w1;
        w1.moveTo(cx + 2, cy - 3);
        w1.cubicTo(cx + 4.5, cy - 1.5, cx + 4.5, cy + 1.5, cx + 2, cy + 3);
        painter.fillPath(w1.stroked(kStroke, ui::LineCap::Round, ui::LineJoin::Round), ink);
        ui::Path w2;
        w2.moveTo(cx + 4, cy - 5);
        w2.cubicTo(cx + 7.5, cy - 2.5, cx + 7.5, cy + 2.5, cx + 4, cy + 5);
        painter.fillPath(w2.stroked(kStroke, ui::LineCap::Round, ui::LineJoin::Round), ink);
        break;
    }
    case ToggleIcon::None:
    default:
        break;
    }
}

void IslandActionView::hoverChanged()
{
    // The ghost button's label brightens over the subtle hover pill.
    if (m_style == Style::Ghost)
        m_label->setColor(ui::ColorRecipe(isHovered() ? islandText() : islandMutedText()));
    ui::View::hoverChanged();
}

ui::SizeF IslandActionView::sizeHint() const
{
    if (m_circular)
        return {m_diameter, m_diameter};
    const ui::SizeF label = m_label->preferredSize();
    return {label.width + 2 * kActionPadding, IslandMetrics::kActionHeight};
}

void IslandActionView::layout()
{
    const ui::RectF rect = localRect();
    // The hub's surfaces inset their label so the text never touches the edge:
    // the Card keeps a 10 px margin; the Toggle leaves room for the 16 px
    // vector icon (12 px padding + 16 px icon + 8 px gap) on the left and a
    // 10 px margin on the right.
    double left = 0, right = 0, top = 0, bottom = 0;
    if (m_style == Style::Card) {
        left = right = 10;
        top = bottom = 8;
    } else if (m_style == Style::Toggle) {
        left = 36;
        right = 10;
        top = bottom = 6;
    }
    m_label->setGeometry(ui::RectF{rect.x + left, rect.y + top, rect.width - left - right,
                                   rect.height - top - bottom});
}

void IslandActionView::paint(ui::Painter &painter)
{
    const ui::RectF rect = localRect();
    if (!m_circular) {
        // The style picks the surface; the label's ink was set in setStyle.
        switch (m_style) {
        case Style::Card: {
            // A translucent card surface with a hairline border, brightening
            // on hover and press.
            const double a = m_pressed ? 0.12 : (isHovered() ? 0.09 : 0.05);
            painter.drawRoundedRect(rect, ui::RoundedShape{10, 0, ui::Corners::Circular},
                                    islandSurfaceInk(a), 1,
                                    islandSurfaceInk(0.10));
            break;
        }
        case Style::Toggle: {
            // The quick controls: a 12 px rounded rectangle (never a capsule).
            // Resting it is a low ink surface with a hairline border; active
            // it lights with the theme accent.
            const bool lit = isHovered() || m_pressed;
            const ui::Color accent = islandAccent();
            const ui::Color fill = m_active
                ? accent.withAlpha(lit ? 0.24 : 0.18)
                : islandSurfaceInk(m_pressed ? 0.16 : (isHovered() ? 0.12 : 0.06));
            const ui::Color border = m_active
                ? accent.withAlpha(0.65)
                : islandSurfaceInk(0.12);
            painter.drawRoundedRect(rect, ui::RoundedShape{12, 0, ui::Corners::Circular}, fill, 1, border);
            if (m_toggleIcon != ToggleIcon::None)
                paintToggleIcon(painter, rect.x + 12 + 8, rect.y + rect.height / 2.0,
                                m_active ? islandText() : islandMutedText());
            break;
        }
        case Style::Ghost: {
            // A borderless text button: no surface until hovered or pressed,
            // when a subtle pill appears behind the label.
            if (isHovered() || m_pressed)
                painter.drawRoundedRect(rect, ui::RoundedShape{rect.height / 2, 0, ui::Corners::Circular},
                                        islandSurfaceInk(m_pressed ? 0.14 : 0.09));
            break;
        }
        case Style::Pill:
        default: {
            // The label-sized pill: a solid fill, the label's ink over it by
            // the island's contrast rule.
            const ui::Color fill = ui::Color::rgb(m_fill).withAlpha(m_pressed ? 0.7 : 1.0);
            painter.drawRoundedRect(rect, ui::RoundedShape{rect.height / 2, 0, ui::Corners::Circular}, fill);
            break;
        }
        }
        if (!m_iconFile.empty()) {
            const double side = std::min(rect.width, rect.height) * 0.56;
            painter.drawSvg(m_iconFile,
                            ui::RectF{rect.x + (rect.width - side) / 2.0,
                                      rect.y + (rect.height - side) / 2.0,
                                      side, side},
                            ui::Color::rgb(islandContrastInk(m_fill)));
        }
        if (hasVisibleFocus()) {
            const double radius = m_style == Style::Card ? 10.0
                                                           : (m_style == Style::Toggle ? 12.0 : rect.height / 2.0);
            painter.strokeRoundedRect(rect, radius, islandText(), 2);
        }
        return;
    }

    // The round media control, theme glass.
    if (m_primary) {
        // Play/pause: a translucent disc with a 2 px accent ring, the card's
        // centrepiece.
        painter.fillEllipse(rect, islandSurfaceInk(m_pressed ? 0.7 : 0.85));
        constexpr double kRing = 2;
        ui::Path ring;
        ring.setFillRule(ui::Path::FillRule::EvenOdd);
        ring.addEllipse(rect);
        ui::Path inner;
        inner.addEllipse(ui::RectF{rect.x + kRing, rect.y + kRing, rect.width - 2 * kRing, rect.height - 2 * kRing});
        ring.addPath(inner);
        ui::LinearGradient gradient;
        gradient.start = {rect.x, rect.y};
        gradient.end = {rect.x + rect.width, rect.y + rect.height};
        const ui::Color accent = islandAccent();
        gradient.stops = {{0.0, accent},
                          {0.5, accent.withAlpha(0.75)},
                          {1.0, accent}};
        painter.fillPath(ring, gradient);
    } else if (m_pressed || isHovered()) {
        // Skip: transparent, with a subtle hover/press disc.
        painter.fillEllipse(rect, islandSurfaceInk(m_pressed ? 0.14 : 0.10));
    }
    if (!m_iconFile.empty()) {
        const double side = std::min(rect.width, rect.height) * 0.56;
        painter.drawSvg(m_iconFile,
                        ui::RectF{rect.x + (rect.width - side) / 2.0,
                                  rect.y + (rect.height - side) / 2.0,
                                  side, side},
                        islandText());
    }
    // The hub's month navigation chevrons: crisp round-capped strokes, bright
    // on hover/press so the 24 px target reads as a button.
    if (m_chevron != 0) {
        const double cx = rect.x + rect.width / 2.0;
        const double cy = rect.y + rect.height / 2.0;
        const double dir = m_chevron < 0 ? -1.0 : 1.0;
        ui::Path chevron;
        chevron.moveTo(cx - dir * 2.2, cy - 4.2);
        chevron.lineTo(cx + dir * 2.2, cy);
        chevron.lineTo(cx - dir * 2.2, cy + 4.2);
        const ui::Color ink = isHovered() || m_pressed ? islandText() : islandMutedText();
        painter.fillPath(chevron.stroked(1.6, ui::LineCap::Round, ui::LineJoin::Round), ink);
    }
    if (hasVisibleFocus())
        painter.strokeRoundedRect(rect, rect.width / 2.0, islandText(), 2);
}

void IslandActionView::focusIn(ui::FocusReason)
{
    requestPaint();
}

void IslandActionView::focusOut()
{
    requestPaint();
}

bool IslandActionView::keyPress(const ui::KeyEvent &event)
{
    if (event.key == ui::key::Return || event.key == ui::key::Space
        || event.key == ui::key::KeypadEnter) {
        if (onTaken)
            onTaken();
        return true;
    }
    return false;
}

void IslandActionView::pointerPress(const ui::PointerEvent &)
{
    m_pressed = true;
    requestPaint();
}

void IslandActionView::pointerRelease(const ui::PointerEvent &)
{
    if (m_pressed && onTaken)
        onTaken();
    m_pressed = false;
    requestPaint();
}

// --- IslandView ---

IslandView::IslandView()
{
    setTracksHover(true);
    // Content clips to the morphing card, so the expanded-only rows are
    // revealed as the island grows instead of overflowing it.
    setClipsChildren(true);
    // The Dynamic Island look: a dark pill in both themes, so the content is
    // light over it — white title, a slightly dimmer subtitle and percent.
    // The album art: a rounded square covering its box, as Apple's cover art.
    // Shown when the activity carries an artUrl; otherwise the icon is drawn
    // as a tinted circle in paint().
    m_art = addChild<ui::ImageView>();
    m_art->setFillMode(ui::ImageView::FillMode::PreserveAspectCrop);
    m_art->setCornerRadius(10);
    // The eyebrow: a small tracked uppercase line above the title (e.g.
    // "NOW PLAYING"), giving the card its typographic hierarchy.
    m_eyebrow = addChild<ui::Label>();
    m_eyebrow->setFontSize(11);
    m_eyebrow->setWeight(600);
    m_eyebrow->setElide(ui::Label::Elide::Right);
    m_eyebrow->setColor(ui::ColorRecipe(islandMutedText()));
    // The title's viewport clips the sliding label, so a long title scrolls
    // inside its slot instead of eliding or escaping into neighbouring zones.
    m_titleClip = addChild<ui::View>();
    m_titleClip->setClipsChildren(true);
    m_title = m_titleClip->addChild<MarqueeLabel>();
    m_title->setFontSize(13);
    m_title->setWeight(600);
    // No ellipsis: the clip viewport hides the overflow while scrolling.
    m_title->setElide(ui::Label::Elide::None);
    // Tabular numerals so the idle clock's digits never jitter as they tick.
    m_title->setFontFeatures({{"tnum", 1}});
    m_title->setColor(ui::ColorRecipe(islandText()));
    m_subtitle = addChild<ui::Label>();
    m_subtitle->setFontSize(IslandMetrics::kExpandedArtistSize);
    m_subtitle->setElide(ui::Label::Elide::Right);
    m_subtitle->setColor(ui::ColorRecipe(islandMutedText()));
    m_progress = addChild<ui::Label>();
    m_progress->setFontSize(11);
    m_progress->setTextAlignment(ui::Label::TextAlignment::Right);
    m_progress->setFontFeatures({{"tnum", 1}});
    m_progress->setColor(ui::ColorRecipe(islandText()));
    // The scrubber's total-time timestamp, right of the track.
    m_progressRemaining = addChild<ui::Label>();
    m_progressRemaining->setFontSize(11);
    m_progressRemaining->setFontFeatures({{"tnum", 1}});
    m_progressRemaining->setTextAlignment(ui::Label::TextAlignment::Right);
    m_progressRemaining->setColor(ui::ColorRecipe(islandMutedText()));
    m_close = addChild<IslandActionView>("×");
    m_close->onTaken = [this] {
        if (onActionTaken)
            onActionTaken("close");
    };
    for (size_t i = 0; i < IslandActivity::kMaxActions; ++i)
        m_actions.push_back(addChild<IslandActionView>());
    // The collapsed bar's secondary bubble (a compact label) and overflow
    // cluster (a round button carrying the +N badge).
    m_secondary = addChild<ui::Label>();
    m_secondary->setFontSize(13);
    m_secondary->setWeight(600);
    m_secondary->setTextAlignment(ui::Label::TextAlignment::Center);
    m_secondary->setVerticallyCentered(true);
    m_secondary->setElide(ui::Label::Elide::Right);
    m_secondary->setColor(ui::ColorRecipe(islandText()));
    m_overflow = addChild<IslandActionView>();
    m_overflow->setCircular(true, IslandMetrics::kCollapsedHeight);
    m_overflow->setPrimary(true);
    m_overflow->setFill(0x141826u);
    m_overflow->onTaken = [this] {
        if (onOverflowTaken)
            onOverflowTaken();
    };
    m_overflow->setVisible(false);
    // The collapsed multi-task notch's labels: one per item slot (a media
    // slot leaves its label empty) plus the overflow "+N" label.
    for (int i = 0; i < int(IslandMetrics::kMaxCollapsedTasks) + 1; ++i) {
        ui::Label *label = addChild<ui::Label>();
        label->setFontSize(12);
        label->setWeight(600);
        label->setFontFeatures({{"tnum", 1}});
        label->setElide(ui::Label::Elide::None);
        label->setVerticallyCentered(true);
        label->setColor(ui::ColorRecipe(islandText()));
        label->setVisible(false);
        m_barLabels.push_back(label);
    }
    // The expanded media card's compact active-task rows: one title and one
    // tabular percentage per row (download / file-copy stacked under controls).
    for (int i = 0; i < IslandMetrics::kMaxExpandedTaskRows; ++i) {
        ui::Label *title = addChild<ui::Label>();
        title->setFontSize(12);
        title->setWeight(600);
        title->setElide(ui::Label::Elide::Right);
        title->setColor(ui::ColorRecipe(islandText()));
        title->setVisible(false);
        m_taskTitles.push_back(title);
        ui::Label *percent = addChild<ui::Label>();
        percent->setFontSize(12);
        percent->setWeight(600);
        percent->setFontFeatures({{"tnum", 1}});
        percent->setTextAlignment(ui::Label::TextAlignment::Right);
        percent->setColor(ui::ColorRecipe(islandAccent()));
        percent->setVisible(false);
        m_taskPercents.push_back(percent);
    }
    // The persistent clock+date chip: small, tabular, never elided.
    m_clock = addChild<ui::Label>();
    m_clock->setFontSize(12);
    m_clock->setWeight(600);
    m_clock->setFontFeatures({{"tnum", 1}});
    m_clock->setElide(ui::Label::Elide::None);
    m_clock->setVerticallyCentered(true);
    m_clock->setColor(ui::ColorRecipe(islandText()));
    m_clock->setVisible(false);
    // The idle pill's two-tier clock: the date (small, muted) above the
    // time (larger, semibold), both tabular.
    m_idleDate = addChild<ui::Label>();
    m_idleDate->setFontSize(11);
    m_idleDate->setWeight(400);
    m_idleDate->setFontFeatures({{"tnum", 1}});
    m_idleDate->setElide(ui::Label::Elide::None);
    m_idleDate->setColor(ui::ColorRecipe(islandText().withAlpha(0.68)));
    m_idleDate->setVisible(false);
    m_idleTime = addChild<ui::Label>();
    m_idleTime->setFontSize(14);
    m_idleTime->setWeight(600);
    m_idleTime->setFontFeatures({{"tnum", 1}});
    m_idleTime->setElide(ui::Label::Elide::None);
    m_idleTime->setColor(ui::ColorRecipe(islandText().withAlpha(0.94)));
    m_idleTime->setVisible(false);
    // The Quick Status Drawer's rows: one label per overflow task.
    for (int i = 0; i < 6; ++i) {
        ui::Label *row = addChild<ui::Label>();
        row->setFontSize(13);
        row->setElide(ui::Label::Elide::Right);
        row->setColor(ui::ColorRecipe(islandText()));
        row->setVisible(false);
        m_drawerRows.push_back(row);
    }
    // The idle hub's views (State 02): a mini calendar, a notification stack
    // and quick toggles + a battery row. Created once, hidden until the hub
    // is laid out; their text is filled by setIdleHubData.
    //
    // Column 1 — the mini calendar. The month nav are 24 px circular hit
    // targets; their chevrons are crisp vector strokes drawn in paint(), not
    // font glyphs whose coverage varies.
    m_hubMonth = addChild<ui::Label>();
    m_hubMonth->setFontSize(hubFont(13));
    m_hubMonth->setWeight(700);
    m_hubMonth->setTextAlignment(ui::Label::TextAlignment::Center);
    m_hubMonth->setFontFeatures({{"tnum", 1}});
    m_hubMonth->setColor(ui::ColorRecipe(islandText()));
    m_hubMonth->setVisible(false);
    m_hubCalPrev = addChild<IslandActionView>();
    m_hubCalPrev->setCircular(true, 24);
    m_hubCalPrev->setChevron(-1);
    m_hubCalPrev->setVisible(false);
    m_hubCalPrev->onTaken = [this] {
        if (onCalendarPrev)
            onCalendarPrev();
    };
    m_hubCalNext = addChild<IslandActionView>();
    m_hubCalNext->setCircular(true, 24);
    m_hubCalNext->setChevron(1);
    m_hubCalNext->setVisible(false);
    m_hubCalNext->onTaken = [this] {
        if (onCalendarNext)
            onCalendarNext();
    };
    for (int i = 0; i < 7; ++i) { // weekday headers
        ui::Label *wd = addChild<ui::Label>();
        wd->setFontSize(hubFont(11));
        wd->setWeight(600);
        wd->setTextAlignment(ui::Label::TextAlignment::Center);
        wd->setColor(ui::ColorRecipe(islandMutedText()));
        wd->setVisible(false);
        m_hubWeekdays.push_back(wd);
    }
    for (int i = 0; i < 42; ++i) { // date cells, tabular numerals
        ui::Label *d = addChild<ui::Label>();
        d->setFontSize(hubFont(12));
        d->setFontFeatures({{"tnum", 1}});
        d->setTextAlignment(ui::Label::TextAlignment::Center);
        d->setVerticallyCentered(true);
        d->setColor(ui::ColorRecipe(islandText()));
        d->setVisible(false);
        m_hubDates.push_back(d);
    }
    m_hubFooter = addChild<ui::Label>();
    m_hubFooter->setFontSize(hubFont(12));
    m_hubFooter->setColor(ui::ColorRecipe(islandMutedText()));
    m_hubFooter->setVisible(false);
    // The unified section eyebrows: 10.5 px, semibold, tracked (0.06 em),
    // muted #8E95A8 — identical across all three columns.
    m_hubNotifHeader = addChild<ui::Label>();
    m_hubNotifHeader->setFontSize(hubFont(11));
    m_hubNotifHeader->setWeight(600);
    m_hubNotifHeader->setLetterSpacing(0.6);
    m_hubNotifHeader->setFontFeatures({{"tnum", 1}});
    m_hubNotifHeader->setColor(ui::ColorRecipe(islandMutedText()));
    m_hubNotifHeader->setVisible(false);
    m_hubQuickHeader = addChild<ui::Label>();
    m_hubQuickHeader->setFontSize(hubFont(11));
    m_hubQuickHeader->setWeight(600);
    m_hubQuickHeader->setLetterSpacing(0.6);
    m_hubQuickHeader->setColor(ui::ColorRecipe(islandMutedText()));
    m_hubQuickHeader->setVisible(false);
    // "Hapus Semua": a clean ghost text button, no heavy dark pill.
    m_hubClearAll = addChild<IslandActionView>();
    m_hubClearAll->setStyle(IslandActionView::Style::Ghost);
    m_hubClearAll->setVisible(false);
    m_hubClearAll->onTaken = [this] {
        if (onNotificationTaken)
            onNotificationTaken("clear");
    };
    // Column 2 — three notification cards: a translucent card surface with the
    // app icon, bold title, tabular time and body preview over it.
    for (int i = 0; i < 3; ++i) {
        IslandActionView *row = addChild<IslandActionView>();
        row->setStyle(IslandActionView::Style::Card);
        row->setVisible(false);
        const std::string id = std::to_string(i);
        row->onTaken = [this, id] {
            if (onNotificationTaken)
                onNotificationTaken(id);
        };
        m_hubNotifRows.push_back(row);
        ui::ImageView *icon = addChild<ui::ImageView>();
        icon->setFillMode(ui::ImageView::FillMode::PreserveAspectCrop);
        icon->setCornerRadius(8);
        icon->setVisible(false);
        m_hubNotifIcons.push_back(icon);
        ui::Label *title = addChild<ui::Label>();
        title->setFontSize(hubFont(13.5));
        title->setWeight(700);
        title->setElide(ui::Label::Elide::Right);
        title->setColor(ui::ColorRecipe(islandText()));
        title->setVisible(false);
        m_hubNotifTitles.push_back(title);
        ui::Label *time = addChild<ui::Label>();
        time->setFontSize(hubFont(12));
        time->setFontFeatures({{"tnum", 1}});
        time->setTextAlignment(ui::Label::TextAlignment::Right);
        time->setColor(ui::ColorRecipe(islandMutedText()));
        time->setVisible(false);
        m_hubNotifTimes.push_back(time);
        ui::Label *body = addChild<ui::Label>();
        body->setFontSize(hubFont(12.5));
        body->setElide(ui::Label::Elide::Right);
        body->setColor(ui::ColorRecipe(islandMutedText()));
        body->setVisible(false);
        m_hubNotifBodies.push_back(body);
    }
    m_hubNotifEmpty = addChild<ui::Label>();
    m_hubNotifEmpty->setFontSize(hubFont(13));
    m_hubNotifEmpty->setTextAlignment(ui::Label::TextAlignment::Center);
    m_hubNotifEmpty->setColor(ui::ColorRecipe(islandMutedText()));
    m_hubNotifEmpty->setVisible(false);
    // Column 3 — the 2x2 quick toggles: 12 px rounded rectangles, each with a
    // crisp vector icon (set in setIdleHubData) and a lit active state.
    for (int i = 0; i < 4; ++i) {
        IslandActionView *toggle = addChild<IslandActionView>();
        toggle->setStyle(IslandActionView::Style::Toggle);
        toggle->setVisible(false);
        m_hubToggles.push_back(toggle);
    }
    m_hubBattery = addChild<ui::Label>();
    m_hubBattery->setFontSize(hubFont(12));
    m_hubBattery->setFontFeatures({{"tnum", 1}});
    m_hubBattery->setColor(ui::ColorRecipe(islandMutedText()));
    m_hubBattery->setVisible(false);
    // The collapsed pill's badge count, over the amber disc painted in paint().
    m_hubBadgeLabel = addChild<ui::Label>();
    m_hubBadgeLabel->setFontSize(9);
    m_hubBadgeLabel->setWeight(700);
    m_hubBadgeLabel->setTextAlignment(ui::Label::TextAlignment::Center);
    m_hubBadgeLabel->setVerticallyCentered(true);
    m_hubBadgeLabel->setFontFeatures({{"tnum", 1}});
    m_hubBadgeLabel->setColor(ui::ColorRecipe(ui::Color::rgb(0x0E101Au)));
    m_hubBadgeLabel->setVisible(false);
    // An empty activity snaps to the pill's minimum, so the first frame is
    // never zero-sized.
    updateGeometry(false);
}

IslandView::~IslandView() = default;

void IslandView::setAvailableWidth(double width)
{
    if (width == m_availableWidth)
        return;
    m_availableWidth = width;
    refreshBarPlan();
    computeGeometry();
    m_drawn = lerpGeometry(m_collapsedGeometry, m_expandedGeometry, m_morphProgress);
    if (onGeometryChanged)
        onGeometryChanged(m_drawn);
    requestLayout();
    requestPaint();
}

double IslandView::barChipWidth(const IslandBarItem &item) const
{
    if (!item.activity)
        return 0;
    if (item.role == IslandBarRole::Media) {
        const double natural = m_barTitleSize.width > 0 ? m_barTitleSize.width : m_titleSize.width;
        const double titleW = m_collapsedTitleWidth > 0
                ? m_collapsedTitleWidth
                : std::min(natural, IslandMetrics::kBarTitleMaxWidth);
        return 2 * kBarChipPadH + IslandMetrics::kCollapsedIconSize + kBarIconGap + titleW
             + kBarTitleWaveGap + IslandMetrics::kBarWaveformWidth;
    }
    double labelW = 26.0;
    for (size_t i = 0; i < m_barPlan.items.size(); ++i) {
        if (m_barPlan.items[i].activity == item.activity) {
            if (i < m_barLabelWidths.size())
                labelW = std::max(26.0, m_barLabelWidths[i]);
            break;
        }
    }
    return 2 * kBarChipPadH + IslandMetrics::kBarRingSize + kBarPercentGap + labelW;
}

void IslandView::refreshBarPlan()
{
    // Rule of 2 + Overflow: at most three task chips; lower-priority tasks
    // fold into the +N pill with a combined progress arc. The horizontal
    // budget may fold more tasks when the screen is narrow.
    const double gap = IslandMetrics::kModuleGap;
    const double budget = m_availableWidth > 0
            ? std::max(IslandMetrics::kMinCollapsedWidth, m_availableWidth - 24.0)
            : IslandMetrics::kMaxCollapsedWidth;
    m_barPlan = islandPlanBar(m_slots, IslandMetrics::kMaxCollapsedTasks);
    m_barLabelWidths.assign(m_barPlan.items.size() + 1, 0.0);
    auto refreshLabels = [this] {
        for (size_t i = 0; i < m_barLabels.size(); ++i) {
            std::string text;
            if (i < m_barPlan.items.size()) {
                const IslandBarItem &item = m_barPlan.items[i];
                if (item.role != IslandBarRole::Media && item.activity)
                    text = percentText(item.activity->progress);
            } else if (i == m_barPlan.items.size() && m_barPlan.overflowCount > 0) {
                text = "+" + std::to_string(m_barPlan.overflowCount);
            }
            m_barLabels[i]->setText(text);
            m_barLabels[i]->setVisible(!text.empty());
        }
        m_barLabelWidths.assign(m_barPlan.items.size() + 1, 0.0);
        for (size_t i = 0; i < m_barLabels.size() && i < m_barLabelWidths.size(); ++i) {
            if (!m_barLabels[i]->text().empty())
                m_barLabelWidths[i] = m_barLabels[i]->preferredSize().width;
        }
        m_overflow->setLabel(m_barPlan.overflowCount > 0
                                      ? "+" + std::to_string(m_barPlan.overflowCount)
                                      : std::string());
    };
    refreshLabels();
    auto estimated = [this, gap] {
        double w = 2 * (IslandMetrics::kCollapsedPaddingH + IslandMetrics::kShoulderInset);
        int modules = 0;
        for (const IslandBarItem &item : m_barPlan.items) {
            w += barChipWidth(item);
            ++modules;
        }
        if (m_barPlan.overflowCount > 0) {
            const double labelW = m_barLabelWidths.size() > m_barPlan.items.size()
                    ? std::max(18.0, m_barLabelWidths[m_barPlan.items.size()])
                    : 18.0;
            w += 2 * kBarChipPadH + IslandMetrics::kBarRingSize + kBarPercentGap + labelW;
            ++modules;
        }
        if (!m_clockText.empty()) {
            w += 2 * kClockChipPadH + m_clockSize.width;
            ++modules;
        }
        if (m_slots.privacy)
            w += privacyWidth(*m_slots.privacy);
        if (modules > 1)
            w += gap * (modules - 1);
        return w;
    };
    while (m_barPlan.items.size() > 1 && estimated() > budget) {
        const IslandActivity *dropped = m_barPlan.items.back().activity;
        m_barPlan.items.pop_back();
        ++m_barPlan.overflowCount;
        const double droppedProgress = dropped ? std::clamp(dropped->progress, 0.0, 100.0) : 0.0;
        m_barPlan.overflowProgress = (m_barPlan.overflowProgress * (m_barPlan.overflowCount - 1)
                                       + droppedProgress) / m_barPlan.overflowCount;
    }
    refreshLabels();
    {
        size_t row = 0;
        for (const IslandBarItem &item : m_barPlan.items) {
            if (item.role == IslandBarRole::Media || !item.activity)
                continue;
            if (row >= m_taskTitles.size())
                break;
            const std::string title = item.activity->title.empty() ? item.activity->id
                                                                    : item.activity->title;
            m_taskTitles[row]->setText(title);
            m_taskPercents[row]->setText(percentText(item.activity->progress));
            ++row;
        }
        for (; row < m_taskTitles.size(); ++row) {
            m_taskTitles[row]->setText({});
            m_taskPercents[row]->setText({});
        }
    }
    // The collapsed bar shows the media item's title wherever it sits in the
    // priority order; the expanded card shows the focused activity's.
    std::string desiredTitle = m_activity.title;
    if (!m_expanded) {
        for (const IslandBarItem &item : m_barPlan.items) {
            if (item.role == IslandBarRole::Media && item.activity)
                desiredTitle = item.activity->title.empty() ? item.activity->id : item.activity->title;
        }
    }
    if (m_title->text() != desiredTitle) {
        m_title->setText(desiredTitle);
        m_marqueeText = desiredTitle;
        m_marqueeViewport = -1;
        m_marqueeOffset = 0;
        m_marqueeHold = 0;
        m_title->setGeometry({0, 0, m_titleSize.width, m_titleSize.height});
    }
    // Keep the 13 px notch metrics current without disturbing the expanded
    // title's 15 px type while a morph is in progress.
    m_title->setFontSize(13);
    m_title->setWeight(600);
    m_barTitleSize = m_title->preferredSize();
    m_title->setFontSize(m_titleCompact ? 13 : IslandMetrics::kExpandedTitleSize);
    m_title->setWeight(600);
}

size_t IslandView::expandedTaskCount() const
{
    size_t count = 0;
    for (const IslandBarItem &item : m_barPlan.items) {
        if (item.role != IslandBarRole::Media && item.activity)
            ++count;
    }
    return std::min(count, size_t(IslandMetrics::kMaxExpandedTaskRows));
}

void IslandView::setActivity(const IslandActivity &activity, bool animate)
{
    m_activity = activity;
    rebuildContent();
    updateGeometry(animate);
}

void IslandView::updateScrubber(double position, double length)
{
    // Only a media card carries the elapsed/remaining scrubber; other
    // activities keep their percent.
    if (m_activity.category != IslandActivity::Category::Media)
        return;
    m_activity.position = position;
    m_activity.length = length;
    m_activity.progress = length > 0 ? IslandActivity::clampPercent(position / length * 100.0) : 0.0;
    // The timestamps are normally set in rebuildContent; refresh them here so
    // the scrubber advances without a full content rebuild.
    m_progress->setText(islandFormatTime(m_activity.position));
    if (length > 0) {
        m_progressRemaining->setText(islandFormatTime(length));
        m_progressRemaining->setVisible(true);
    } else {
        m_progressRemaining->setVisible(false);
    }
    requestPaint();
}

void IslandView::setClockText(const std::string &text)
{
    if (text == m_clockText)
        return;
    m_clockText = text;
    m_clock->setText(text);
    // The idle pill splits the same text into its two tiers: date over time.
    std::string date, time;
    islandSplitClockTitle(text, date, time);
    m_idleDate->setText(date);
    m_idleTime->setText(time);
    m_idleDateSize = date.empty() ? ui::SizeF{} : m_idleDate->preferredSize();
    m_idleTimeSize = time.empty() ? ui::SizeF{} : m_idleTime->preferredSize();
    m_clockSize = text.empty() ? ui::SizeF{} : m_clock->preferredSize();
    refreshBarPlan();
    computeGeometry();
    m_drawn = lerpGeometry(m_collapsedGeometry, m_expandedGeometry, m_morphProgress);
    if (onGeometryChanged)
        onGeometryChanged(m_drawn);
    requestLayout();
    requestPaint();
}

void IslandView::setExpanded(bool expanded, bool animate)
{
    if (expanded == m_expanded)
        return;
    m_expanded = expanded;
    if (expanded && m_breath)
        m_breath->setHovered(false);
    if (!expanded) {
        m_adjustingLevel = false;
        m_lastLevelFraction = -1;
    }
    updateGeometry(animate);
}

void IslandView::setExpansion(IslandExpansion expansion)
{
    if (expansion == m_expansion)
        return;
    m_expansion = expansion;
    // Both the content's styling and the geometry follow the expansion mode,
    // so a switch rebuilds them; updateGeometry(false) snaps to the new
    // shape, and the caller's setExpanded(true) animates from there.
    rebuildContent();
    updateGeometry(false);
}

void IslandView::setSlots(const IslandSlots &slots)
{
    m_slots = slots;
    // The secondary bubble names the second activity; the overflow cluster
    // carries the +N badge.
    if (m_slots.secondary) {
        const std::string &title = m_slots.secondary->title;
        m_secondary->setText(title.empty() ? m_slots.secondary->id : title);
        m_secondarySize = m_secondary->preferredSize();
    } else {
        m_secondary->setText({});
        m_secondarySize = ui::SizeF{};
    }
    m_overflow->setLabel(m_barPlan.overflowCount > 0
                                  ? "+" + std::to_string(m_barPlan.overflowCount)
                                  : std::string());
    // The Quick Status Drawer's rows: one per overflow task.
    for (size_t i = 0; i < m_drawerRows.size(); ++i) {
        if (i < m_slots.overflow.size()) {
            const IslandActivity &a = *m_slots.overflow[i];
            m_drawerRows[i]->setText(a.title.empty() ? a.id : a.title);
        } else {
            m_drawerRows[i]->setText({});
        }
    }
    // Kick the elastic gap when the bar's composition changes: a task joins
    // and the slots spring apart from a compressed gap, or one leaves and
    // they spring together from a stretched one. The bar's width is built
    // from the gap, so the whole bar breathes with it.
    int shown = 0;
    if (m_slots.primary)
        ++shown;
    if (m_slots.secondary && m_secondarySize.width > 0)
        ++shown;
    if (m_slots.privacy)
        ++shown;
    if (!m_slots.overflow.empty())
        ++shown;
    if (shown != m_shownCount) {
        const double from = shown > m_shownCount ? IslandMetrics::kElasticGap * 0.5
                                                 : IslandMetrics::kElasticGap * 1.5;
        m_shownCount = shown;
        if (window()) {
            if (!m_gap)
                m_gap = std::make_unique<IslandGap>(window());
            m_gap->onGap = [this] {
                computeGeometry();
                m_drawn = lerpGeometry(m_collapsedGeometry, m_expandedGeometry, m_morphProgress);
                if (onGeometryChanged)
                    onGeometryChanged(m_drawn);
                requestLayout();
                requestPaint();
            };
            m_gap->kick(from);
        }
    }
    updateGeometry(true);
}

void IslandView::setIdleBadge(int unreadCount, bool dndActive)
{
    if (unreadCount == m_unreadCount && dndActive == m_dndActive)
        return;
    m_unreadCount = unreadCount;
    m_dndActive = dndActive;
    // The crisp count over the amber badge disc; two digits fit the 14 px disc,
    // larger counts collapse to "99+".
    if (m_hubBadgeLabel)
        m_hubBadgeLabel->setText(unreadCount > 99 ? "99+" : std::to_string(unreadCount));
    requestLayout();
    requestPaint();
}

void IslandView::setIdleHubData(const IslandIdleHubData &data)
{
    m_hubData = data;
    const base::Locale &loc = base::Locale::system();

    // Column 1 — the mini calendar: the month header and the weekday headers.
    std::string month = loc.monthName(data.calMonth, base::Locale::FormatType::Long);
    for (char &c : month)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    m_hubMonth->setText(month + " " + std::to_string(data.calYear));
    for (int i = 0; i < 7; ++i) {
        // The grid is Sunday-first; dayName is 1-based with Sunday = 7.
        const int dayIndex = (i == 0) ? 7 : i;
        m_hubWeekdays[i]->setText(loc.standaloneDayName(dayIndex, base::Locale::FormatType::Narrow));
    }
    const int64_t nowSec = std::chrono::duration_cast<std::chrono::seconds>(
                               std::chrono::system_clock::now().time_since_epoch())
                               .count();
    m_hubFooter->setText(tr("Today: ") +
                         loc.toString(base::DateTime::fromSecondsSinceEpoch(nowSec),
                                      base::Locale::FormatType::Short));

    // Column 2 — the notification stack. The eyebrow is uppercased to match
    // the unified section-header style.
    std::string notifHeader = std::string(tr("Notifications")) + " (" + std::to_string(data.unreadCount) + ")";
    for (char &c : notifHeader)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    m_hubNotifHeader->setText(notifHeader);
    m_hubClearAll->setLabel(tr("Clear all"));
    const size_t shown = std::min(m_hubNotifTitles.size(), data.notifications.size());
    for (size_t i = 0; i < m_hubNotifTitles.size(); ++i) {
        const bool has = i < shown;
        m_hubNotifRows[i]->setVisible(has);
        m_hubNotifTitles[i]->setVisible(has);
        m_hubNotifTimes[i]->setVisible(has);
        m_hubNotifBodies[i]->setVisible(has && !data.notifications[i].body.empty());
        if (has) {
            m_hubNotifTitles[i]->setText(data.notifications[i].title);
            m_hubNotifTimes[i]->setText(data.notifications[i].timeText);
            m_hubNotifBodies[i]->setText(data.notifications[i].body);
            // The app icon is an icon name or a local file; only a resolvable
            // path is shown — a bare icon name falls back to the vector bell
            // the island paints, so the left edge is never a blank gap.
            std::string icon = data.notifications[i].appIcon;
            if (base::url::isLocalFile(icon))
                icon = base::url::toLocalFile(icon).value_or(icon);
            else if (!icon.starts_with("/"))
                icon.clear();
            m_hubNotifIcons[i]->setSource(icon);
            m_hubNotifIcons[i]->setVisible(!icon.empty());
        } else {
            m_hubNotifIcons[i]->setVisible(false);
        }
    }
    m_hubNotifEmpty->setText(tr("No notifications"));
    m_hubNotifEmpty->setVisible(data.notifications.empty());

    // Column 3 — the quick toggles and the battery row. Each toggle is a
    // 12 px rounded rectangle with a crisp vector icon; the two stateful ones
    // light up (active) while their feature is on. Each label is a tr()
    // literal so xgettext extracts it.
    std::string quickHeader = tr("Quick controls");
    for (char &c : quickHeader)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    m_hubQuickHeader->setText(quickHeader);
    static const char *const kToggleIds[] = {"dnd", "nightlight", "timer", "audio"};
    const bool toggleStates[] = {data.doNotDisturb, data.nightLight, data.timerActive,
                                  data.audioOutputs.size() > 1};
    for (size_t i = 0; i < m_hubToggles.size() && i < 4; ++i) {
        const char *label = nullptr;
        IslandActionView::ToggleIcon icon = IslandActionView::ToggleIcon::None;
        switch (i) {
        case 0:
            label = tr("Do Not Disturb");
            icon = IslandActionView::ToggleIcon::Moon;
            break;
        case 1:
            label = tr("Night Light");
            icon = IslandActionView::ToggleIcon::Sun;
            break;
        case 2:
            label = data.timerActive ? tr("Stop timer") : tr("Start timer");
            icon = IslandActionView::ToggleIcon::Stopwatch;
            break;
        default:
            label = tr("Audio output");
            icon = IslandActionView::ToggleIcon::Speaker;
            break;
        }
        m_hubToggles[i]->setLabel(label);
        m_hubToggles[i]->setToggleIcon(icon);
        m_hubToggles[i]->setActive(toggleStates[i]);
        const std::string id = kToggleIds[i];
        m_hubToggles[i]->onTaken = [this, id] {
            if (onHubToggle)
                onHubToggle(id);
        };
    }
    std::string battery = std::string(tr("Battery")) + ": " + std::to_string(data.batteryPercent) + "%";
    if (!data.batteryStatus.empty())
        battery += " (" + data.batteryStatus + ")";
    m_hubBattery->setText(battery);

    requestLayout();
    requestPaint();
}

void IslandView::idleHubColumnWidths(double &col1W, double &col2W, double &col3W) const
{
    // The calendar and the notification stack take comfortable fixed columns;
    // the quick controls size to their longest label so each tile's text fits
    // on one line (icon + 12 px lead + 8 px gap + label + 10 px trail). Before
    // the labels are set, a sensible estimate keeps the hub from collapsing.
    col1W = 210;
    col2W = 236;
    double maxLabel = 0;
    for (const IslandActionView *toggle : m_hubToggles)
        maxLabel = std::max(maxLabel, toggle->labelSize().width);
    if (maxLabel <= 0)
        maxLabel = 92;
    // 46 = 12 + 16 (icon) + 8 (gap) + 10 (trail). The floor keeps a typical
    // label on one line (no mid-word break); the cap stops one very long
    // label from stretching the hub unreasonably.
    double tileW = std::clamp(46.0 + maxLabel, 130.0, 195.0) * hubFontScale();
    col3W = 2 * tileW + 8; // two tiles per row with an 8 px gap
    col1W *= hubFontScale();
    col2W *= hubFontScale();
    islandFitIdleHubColumns(m_availableWidth, col1W, col2W, col3W);
}

double IslandView::idleHubWidth() const
{
    double col1W, col2W, col3W;
    idleHubColumnWidths(col1W, col2W, col3W);
    return col1W + col2W + col3W + 2 * IslandMetrics::kIdleHubColGap
        + 2 * IslandMetrics::kContentPaddingH;
}

void IslandView::layoutIdleHub(double p)
{
    const ui::RectF rect = localRect();
    const double pad = IslandMetrics::kContentPaddingH;
    const double padV = IslandMetrics::kContentPaddingV;
    const double gap = IslandMetrics::kIdleHubColGap;
    // The columns size to their content: the calendar and the stack are fixed,
    // the quick controls grow with their labels (the card's width follows).
    double col1W, col2W, col3W;
    idleHubColumnWidths(col1W, col2W, col3W);
    const double col1X = pad;
    const double col2X = pad + col1W + gap;
    const double col3X = col2X + col2W + gap;
    const double topY = padV;

    // Show the hub's views; the card/drawer views fade out (cardFade = 0).
    m_hubMonth->setVisible(true);
    m_hubCalPrev->setVisible(true);
    m_hubCalNext->setVisible(true);
    for (ui::Label *wd : m_hubWeekdays)
        wd->setVisible(true);
    for (ui::Label *d : m_hubDates)
        d->setVisible(true);
    m_hubFooter->setVisible(true);
    m_hubNotifHeader->setVisible(true);
    m_hubClearAll->setVisible(!m_hubData.notifications.empty());
    for (size_t i = 0; i < m_hubNotifRows.size(); ++i) {
        // Show a row whenever the notification exists, even if its summary is
        // empty (body/time still carry information) rather than silently
        // dropping it while the count says it is there.
        const bool has = i < m_hubData.notifications.size();
        m_hubNotifRows[i]->setVisible(has);
        // The icon shows when it resolved to a source; otherwise paint() draws
        // the vector-bell fallback, so the left edge is never blank.
        m_hubNotifIcons[i]->setVisible(has && !m_hubNotifIcons[i]->source().empty());
        m_hubNotifTitles[i]->setVisible(has);
        m_hubNotifTimes[i]->setVisible(has);
        m_hubNotifBodies[i]->setVisible(has && !m_hubData.notifications[i].body.empty());
    }
    m_hubNotifEmpty->setVisible(m_hubData.notifications.empty());
    for (IslandActionView *tg : m_hubToggles)
        tg->setVisible(true);
    m_hubBattery->setVisible(true);

    // Column 1 — the calendar: a header row (< month >), the weekday row, the
    // 6×7 date grid, and the footer on the same baseline as column 3's battery.
    const double headerH = 24; // the 24 px circular nav buttons
    const double navW = 24;
    m_hubCalPrev->setGeometry({col1X, topY, navW, navW});
    m_hubCalNext->setGeometry({col1X + col1W - navW, topY, navW, navW});
    m_hubMonth->setGeometry({col1X + navW, topY, col1W - 2 * navW, headerH});

    const double weekdayY = topY + headerH + 6;
    const double cellW = col1W / 7.0;
    const double cellH = 24;
    for (int i = 0; i < 7; ++i)
        m_hubWeekdays[i]->setGeometry({col1X + i * cellW, weekdayY, cellW, 16});

    const auto grid = islandCalendarMonth(m_hubData.calYear, m_hubData.calMonth, m_hubData.todayYear,
                                          m_hubData.todayMonth, m_hubData.todayDay);
    const double gridY = weekdayY + 18;
    m_hubTodayCell = -1;
    for (int i = 0; i < 42; ++i) {
        const int row = i / 7;
        const int col = i % 7;
        const IslandCalendarDay &day = grid.days[i];
        m_hubDates[i]->setGeometry({col1X + col * cellW, gridY + row * cellH, cellW, cellH});
        m_hubDates[i]->setText(day.isBlank() ? std::string() : std::to_string(day.day));
        // Today: a 26 px cyan -> violet gradient disc behind bold white text
        // (the disc is painted in paint()); the rest the muted body colour.
        m_hubDates[i]->setColor(ui::ColorRecipe(day.isToday ? ui::Color::rgb(0xFFFFFFu)
                                                           : islandText()));
        m_hubDates[i]->setWeight(day.isToday ? 700 : 400);
        if (day.isToday)
            m_hubTodayCell = i;
    }
    // The footer sits on the same bottom baseline as the battery row.
    m_hubFooter->setGeometry({col1X, rect.height - padV - 16, col1W, 16});

    // Column 2 — the notifications: the eyebrow with the ghost "clear all" on
    // its right, then three cards. Each card: a 28 px app icon at the left
    // (10 px in), the bold title with the tabular time at its right, the body
    // preview 3 px below; 10 px internal padding, 8 px between cards.
    m_hubNotifHeader->setGeometry({col2X, topY + 3, col2W * 0.55, 16});
    m_hubClearAll->setGeometry({col2X + col2W - 88, topY - 1, 88, 22});
    const double rowY = topY + 27;
    const double rowH = 48;
    const double rowGap = 8;
    for (size_t i = 0; i < m_hubNotifRows.size(); ++i) {
        if (!m_hubNotifRows[i]->isVisible())
            continue;
        const double y = rowY + i * (rowH + rowGap);
        m_hubNotifRows[i]->setGeometry({col2X, y, col2W, rowH});
        // The 28 px icon, 10 px in, vertically centred in the card.
        m_hubNotifIcons[i]->setGeometry({col2X + 10, y + (rowH - 28) / 2.0, 28, 28});
        // The text stack, 10 px right of the icon: title + tabular time on the
        // first line, body preview 3 px below.
        m_hubNotifTitles[i]->setGeometry({col2X + 48, y + 8, col2W - 48 - 44, 16});
        m_hubNotifTimes[i]->setGeometry({col2X + col2W - 44, y + 8, 36, 16});
        m_hubNotifBodies[i]->setGeometry({col2X + 48, y + 27, col2W - 48 - 10, 14});
    }
    m_hubNotifEmpty->setGeometry({col2X, rowY + 20, col2W, 20});

    // Column 3 — the quick controls header, the 2×2 toggles (46 px minimum,
    // 8 px gaps, 12 px corners) and the battery row with its vector glyph 8 px
    // left of the label.
    m_hubQuickHeader->setVisible(true);
    m_hubQuickHeader->setGeometry({col3X, topY + 3, col3W, 16});
    const double toggleW = (col3W - 8) / 2.0;
    const double toggleH = 46;
    const double togglesY = topY + 27;
    for (size_t i = 0; i < m_hubToggles.size() && i < 4; ++i) {
        const int tx = i % 2;
        const int ty = i / 2;
        m_hubToggles[i]->setGeometry({col3X + tx * (toggleW + 8), togglesY + ty * (toggleH + 8), toggleW, toggleH});
    }
    // The battery glyph (18×10) sits 8 px left of the label, which starts at
    // col3X + 26.
    m_hubBattery->setGeometry({col3X + 26, rect.height - padV - 16, col3W - 26, 16});

    // The header labels' tracked-uppercase styling.
    m_hubNotifHeader->setWeight(600);
}

void IslandView::setPresence(double presence)
{
    presence = std::clamp(presence, 0.0, 1.0);
    setOpacity(presence);
    ui::Transform transform;
    transform.scale = kPresenceScaleMin + (1.0 - kPresenceScaleMin) * presence;
    setTransform(transform);
}

void IslandView::rebuildContent()
{
    // The album art: resolve the activity's artUrl to a local file, as the
    // control centre's media tile does — file:// URLs and bare paths become a
    // path; remote (http) art is skipped, leaving the drawn icon.
    std::string art;
    if (base::url::isLocalFile(m_activity.artUrl))
        art = base::url::toLocalFile(m_activity.artUrl).value_or(std::string());
    else if (m_activity.artUrl.starts_with("/"))
        art = m_activity.artUrl;
    m_art->setSource(art);
    // The eyebrow: a small tracked uppercase line naming the activity's kind.
    std::string eyebrow;
    switch (m_activity.category) {
    case IslandActivity::Category::Media:
        eyebrow = tr("Now playing");
        break;
    case IslandActivity::Category::LiveProgress:
        eyebrow = tr("In progress");
        break;
    case IslandActivity::Category::ActiveCallRecording:
        eyebrow = tr("Recording");
        break;
    case IslandActivity::Category::CriticalAlert:
        eyebrow = tr("Alert");
        break;
    case IslandActivity::Category::TransientHUD:
    case IslandActivity::Category::Idle:
        break;
    }
    for (char &c : eyebrow)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    m_eyebrow->setText(eyebrow);
    m_title->setText(m_activity.title);
    m_subtitle->setText(m_activity.subtitle);
    // The scrubber: the media card shows elapsed (and, when the player reports
    // its track length, remaining) timestamps; the other activities show a
    // percent.
    if (m_activity.category == IslandActivity::Category::Media) {
        m_progress->setText(islandFormatTime(m_activity.position));
        m_progress->setTextAlignment(ui::Label::TextAlignment::Left);
        m_progress->setColor(ui::ColorRecipe(islandMutedText()));
        if (m_activity.length > 0) {
            m_progressRemaining->setText(islandFormatTime(m_activity.length));
            m_progressRemaining->setVisible(true);
        } else {
            m_progressRemaining->setVisible(false);
        }
    } else if (m_activity.kind == IslandActivity::Kind::Progress) {
        char percent[8];
        std::snprintf(percent, sizeof percent, "%d%%", int(std::lround(m_activity.progress)));
        m_progress->setText(percent);
        m_progress->setTextAlignment(ui::Label::TextAlignment::Right);
        m_progress->setColor(ui::ColorRecipe(islandText()));
        m_progressRemaining->setVisible(false);
    } else {
        m_progress->setText({});
        m_progress->setColor(ui::ColorRecipe(islandMutedText()));
        m_progressRemaining->setVisible(false);
    }
    // Every pill inside the obsidian notch is dark-on-dark in both themes:
    // a translucent white surface with a hairline, never a Light-Mode white
    // plate over the obsidian shell.
    constexpr uint32_t kPillFill = 0x1B1E28u; // ~7% white over the obsidian shell
    m_overflow->setFill(kPillFill);
    m_close->setFill(kPillFill);
    m_actionWidths.clear();
    m_actionHeights.clear();
    for (size_t i = 0; i < m_actions.size(); ++i) {
        if (i < m_activity.actions.size()) {
            const IslandActivity::Action &action = m_activity.actions[i];
            m_actions[i]->setLabel(action.label);
            m_actions[i]->setFill(kPillFill);
            if (m_activity.category == IslandActivity::Category::Media
                && m_expansion != IslandExpansion::Compact) {
                // The media controls are round dark glass: the middle one
                // (play/pause) is the primary with the luminous ring, the
                // skips flank it, transparent.
                const bool primary = m_activity.actions.size() == 3 && i == 1;
                m_actions[i]->setCircular(true, primary ? IslandMetrics::kMediaActionHeight
                                                        : IslandMetrics::kMediaActionSmall);
                m_actions[i]->setPrimary(primary);
            } else {
                m_actions[i]->setCircular(false);
                m_actions[i]->setPrimary(false);
            }
            // The shell's symbolic icons rather than font glyphs, whose
            // coverage varies by font (the play/pause/skip glyphs are missing
            // from many); the icon stands in for the label.
            m_actions[i]->setIconFile(action.icon.empty() ? std::string()
                                        : panel::artwork(action.icon, islandDark()));
            m_actions[i]->onTaken = [this, id = action.id] {
                if (onActionTaken)
                    onActionTaken(id);
            };
            m_actionWidths.push_back(m_actions[i]->preferredSize().width);
            m_actionHeights.push_back(m_actions[i]->preferredSize().height);
        } else {
            m_actions[i]->onTaken = nullptr;
            m_actionWidths.push_back(0);
            m_actionHeights.push_back(0);
        }
    }
    // Cache the measurements layout() needs every morph tick, so a morph
    // costs no text measuring. Measure the notch title (13 px medium) and the
    // expanded title (16 px bold) separately, then restore the live state.
    m_title->setFontSize(13);
    m_title->setWeight(600);
    m_barTitleSize = m_title->preferredSize();
    m_title->setFontSize(IslandMetrics::kExpandedTitleSize);
    m_title->setWeight(600);
    m_titleSize = m_title->preferredSize();
    m_title->setFontSize(m_titleCompact ? 13 : IslandMetrics::kExpandedTitleSize);
    m_title->setWeight(600);
    m_eyebrowSize = m_eyebrow->preferredSize();
    resetMarquee();
    // The media visualizer pulses while the activity wants continuous frames
    // (an animated visualizer or equalizer); otherwise it stays idle. The
    // play-ring spring keeps ticking through the pause transition too, so the
    // ring eases its glow and spin to rest instead of freezing.
    if (!m_ringSpring)
        m_ringSpring = std::make_unique<IslandSpring>(m_activity.wantsFrames ? 1.0 : 0.0);
    else
        m_ringSpring->setTarget(m_activity.wantsFrames ? 1.0 : 0.0);
    if ((m_activity.wants_frame_callback() || !m_ringSpring->atRest()) && window()) {
        if (!m_pulse)
            m_pulse = std::make_unique<IslandPulse>(window());
        m_pulse->onPulse = [this](double dt) {
            m_visualizerPhase += dt;
            if (m_ringSpring) {
                m_ringSpring->step(dt);
                m_ringPhase += dt * m_ringSpring->position();
            }
            requestPaint();
            // Once the ring has settled and the activity wants no frames, stop
            // pulsing so an idle island costs nothing.
            if (m_pulse && !m_activity.wants_frame_callback() && m_ringSpring && m_ringSpring->atRest())
                m_pulse->stop();
        };
        m_pulse->start();
    } else if (m_pulse) {
        m_pulse->stop();
    }
    requestPaint();
}

void IslandView::resetMarquee()
{
    // A new title (or a new measurement): restore the full text at rest and
    // force layout() to re-decide the viewport and whether it needs to scroll.
    m_marqueeText = m_activity.title;
    m_title->setText(m_marqueeText);
    m_marqueeViewport = -1;
    m_marqueeOffset = 0;
    m_marqueeHold = 0;
    m_marqueeActive = false;
    m_marqueeTimer.stop();
}

void IslandView::updateMarquee(double viewportWidth)
{
    if (viewportWidth < 0)
        viewportWidth = 0;
    // The viewport is fixed for a state; only re-evaluate when the state or
    // the layout changes it (e.g. collapse/expand or a new title).
    if (std::abs(viewportWidth - m_marqueeViewport) < 0.5)
        return;
    m_marqueeViewport = viewportWidth;
    const double fullWidth = m_titleCompact ? m_barTitleSize.width : m_titleSize.width;
    const double distance = fullWidth - viewportWidth;
    if (distance <= 1.0) {
        // The whole title fits its slot: no scrolling, no timer.
        m_marqueeActive = false;
        m_marqueeTimer.stop();
        m_marqueeOffset = 0;
        m_title->setGeometry({0, 0, fullWidth, m_title->geometry().height});
        return;
    }
    // Scroll smoothly across the full title inside the clip viewport: pause
    // briefly at the start, slide, hold at the end, then loop. The label is
    // full title width; only its x offset changes, so the measured text never
    // feeds back into the pill or card width.
    m_marqueeActive = true;
    m_marqueeOffset = 0;
    m_marqueeHold = 36; // ~0.6 s pause at the start (16 ms ticks)
    m_marqueeTimer.setSingleShot(false);
    m_marqueeTimer.setInterval(std::chrono::milliseconds(16));
    m_marqueeTimer.onTimeout = [this] {
        if (!m_marqueeActive)
            return;
        // A paused track's title rests; playback resumes the scroll.
        if (m_activity.category == IslandActivity::Category::Media && !m_activity.wantsFrames)
            return;
        const double distance = std::max(0.0, m_titleSize.width - m_marqueeViewport);
        if (distance <= 0.0)
            return;
        if (m_marqueeHold > 0) {
            --m_marqueeHold;
            // Finished holding at the end: loop back to the start with the
            // same brief pause.
            if (m_marqueeHold == 0 && m_marqueeOffset >= distance - 0.5) {
                m_marqueeOffset = 0;
                m_marqueeHold = 36;
            }
        } else {
            m_marqueeOffset += 0.55; // ~34 px/s at 60 Hz
            if (m_marqueeOffset >= distance) {
                m_marqueeOffset = distance;
                m_marqueeHold = 90; // ~1.5 s hold at the end
            }
        }
        m_title->setGeometry({-m_marqueeOffset, 0, m_titleSize.width, m_titleSize.height});
        requestPaint();
    };
    m_marqueeTimer.start();
    m_title->setGeometry({0, 0, m_titleSize.width, m_titleSize.height});
}

void IslandView::computeGeometry()
{
    const double titleWidth = m_titleSize.width;
    const double barTitleWidth = m_barTitleSize.width > 0 ? m_barTitleSize.width : titleWidth;
    // The shoulder inset keeps the end modules (the clock chip in particular)
    // clear of the notch's concave fillets at both ends.
    const double pad = IslandMetrics::kCollapsedPaddingH + IslandMetrics::kShoulderInset;
    const double gap = m_gap ? m_gap->position() : IslandMetrics::kModuleGap;
    const double breath = m_breathValue * 1.5;
    const double budget = m_availableWidth > 0 ? m_availableWidth - 24.0
                                                : IslandMetrics::kMaxCollapsedWidth;
    double barWidth = 2 * pad;
    double collapsedTitleW = 0;
    if (m_barPlan.items.empty()) {
        // Idle: the inline clock pill (date + time side by side, plus the bell).
        if (m_slots.primary && m_slots.primary->id == "clock") {
            const double clockW = m_idleDateSize.width + 8.0 + m_idleTimeSize.width;
            collapsedTitleW = clockW;
            barWidth = 2 * pad + clockW + 10 + 24;
        }
        if (m_slots.privacy)
            barWidth += gap + privacyWidth(*m_slots.privacy);
    } else {
        const size_t itemCount = m_barPlan.items.size();
        const bool hasOverflow = m_barPlan.overflowCount > 0;
        const bool hasClock = !m_clockText.empty() && m_clockSize.width > 0;
        bool hasMedia = false;
        double fixed = 2 * pad;
        int modules = 0;
        for (size_t i = 0; i < itemCount; ++i) {
            const IslandBarItem &item = m_barPlan.items[i];
            if (item.role == IslandBarRole::Media) {
                hasMedia = true;
            } else {
                const double labelW = i < m_barLabelWidths.size()
                        ? std::max(26.0, m_barLabelWidths[i]) : 26.0;
                fixed += 2 * kBarChipPadH + IslandMetrics::kBarRingSize + kBarPercentGap + labelW;
            }
            ++modules;
        }
        if (m_slots.privacy) {
            fixed += privacyWidth(*m_slots.privacy);
            ++modules;
        }
        if (hasOverflow) {
            const double overflowLabelW = itemCount < m_barLabelWidths.size()
                    ? std::max(18.0, m_barLabelWidths[itemCount]) : 18.0;
            fixed += 2 * kBarChipPadH + IslandMetrics::kBarRingSize + kBarPercentGap
                   + overflowLabelW;
            ++modules;
        }
        if (hasClock) {
            fixed += 2 * kClockChipPadH + m_clockSize.width;
            ++modules;
        }
        if (modules > 1)
            fixed += gap * (modules - 1);
        if (hasMedia) {
            const double chipFixed = 2 * kBarChipPadH + IslandMetrics::kCollapsedIconSize
                                    + kBarIconGap + kBarTitleWaveGap
                                    + IslandMetrics::kBarWaveformWidth;
            const double available = std::max(0.0, budget - fixed - chipFixed);
            const double natural = std::min(barTitleWidth, IslandMetrics::kBarTitleMaxWidth);
            if (available >= IslandMetrics::kBarTitleMinWidth)
                collapsedTitleW = std::min(natural, available);
            else
                collapsedTitleW = std::max(0.0, available);
            barWidth = fixed + chipFixed + collapsedTitleW;
        } else {
            barWidth = fixed;
        }
    }
    m_collapsedTitleWidth = collapsedTitleW;
    const double collapsedHeight = IslandMetrics::kCollapsedHeight + breath;
    m_collapsedGeometry = IslandGeometry{std::max(barWidth + 2 * breath,
                                                  IslandMetrics::kMinCollapsedWidth),
                                          collapsedHeight, IslandMetrics::kCollapsedBottomRadius};
    // Expanded: the focused card, the idle hub, or the Quick Status Drawer.
    if (m_expansion == IslandExpansion::Drawer) {
        m_expandedGeometry = islandDrawerGeometry(m_slots);
    } else if (m_expansion == IslandExpansion::IdleHub) {
        // The idle hub: a dynamically-wide calendar / notifications /
        // quick-controls card. Its columns shrink to fit the output on narrow
        // displays rather than overflowing the screen.
        const double maxHubW = m_availableWidth > 0 ? std::max(360.0, m_availableWidth - 24.0) : 940.0;
        const double hubW = std::clamp(idleHubWidth(), std::min(640.0, maxHubW), maxHubW);
        m_expandedGeometry = IslandGeometry{hubW, IslandMetrics::kIdleHubHeight,
                                            IslandMetrics::kExpandedBottomRadius};
    } else if (m_expansion == IslandExpansion::Compact) {
        // The compact card: the narrow, stacked layout. The stacked height
        // formula applies even to media activities.
        IslandActivity compact = m_activity;
        compact.compact = true;
        if (compact.category == IslandActivity::Category::Media)
            compact.category = IslandActivity::Category::LiveProgress;
        m_expandedGeometry = islandGeometryFor(compact, true, titleWidth);
    } else {
        m_expandedGeometry = islandGeometryFor(m_activity, true, titleWidth, expandedTaskCount());
    }
}

void IslandView::updateGeometry(bool animate)
{
    // Collapsed titles use the 13 px medium notch type; expanded cards keep
    // the 16 px bold title.
    const bool compactTitle = !m_expanded;
    if (compactTitle != m_titleCompact) {
        m_titleCompact = compactTitle;
        m_title->setFontSize(compactTitle ? 13 : IslandMetrics::kExpandedTitleSize);
        m_title->setWeight(600);
    }
    refreshBarPlan();
    computeGeometry();
    const double target = m_expanded ? 1.0 : 0.0;
    if (!animate || !window()) {
        m_morphProgress = target;
        m_drawn = lerpGeometry(m_collapsedGeometry, m_expandedGeometry, m_morphProgress);
        if (onGeometryChanged)
            onGeometryChanged(m_drawn);
        requestLayout();
        requestPaint();
        return;
    }
    if (!m_morph) {
        m_morph = std::make_unique<IslandMorph>(window());
        m_morph->onUpdate = [this](double progress) {
            m_morphProgress = progress;
            m_drawn = lerpGeometry(m_collapsedGeometry, m_expandedGeometry, progress);
            if (onGeometryChanged)
                onGeometryChanged(m_drawn);
            requestLayout();
            requestPaint();
        };
        m_morph->onSettled = [this] {
            requestLayout();
            requestPaint();
        };
    }
    // Report the geometry synchronously so callers that place() right after
    // updateGeometry (the island's show path) use the real size, not a stale
    // default; the morph then animates from here.
    m_morphProgress = m_morph->progress();
    m_drawn = lerpGeometry(m_collapsedGeometry, m_expandedGeometry, m_morphProgress);
    if (onGeometryChanged)
        onGeometryChanged(m_drawn);
    m_morph->morphTo(target);
}

void IslandView::layout()
{
    const ui::RectF rect = localRect();
    const double p = m_morphProgress;
    const double pad = IslandMetrics::kPadding;
    const double titleWidth = m_titleSize.width;
    const double titleHeight = m_titleSize.height;
    const double barTitleHeight = m_barTitleSize.height > 0 ? m_barTitleSize.height : titleHeight;
    // Collapsed uses the capped visible title viewport, expanded uses the
    // title slot's full width; both scroll via the same clipped marquee.
    const double collapsedTitleW = m_collapsedTitleWidth > 0 ? m_collapsedTitleWidth : titleWidth;

    // Collapsed multi-task notch: media chip | download ring | copy ring |
    // overflow pill | persistent clock chip, laid out left to right with the
    // notch's module gap. Every rect is in the view's own coordinates.
    const double cIcon = IslandMetrics::kCollapsedIconSize;
    // The live spring gap, so layout keeps pace with computeGeometry during
    // elastic kicks instead of freezing at the static module gap.
    const double gap = m_gap ? m_gap->position() : IslandMetrics::kModuleGap;
    const bool idleClock = m_slots.primary && m_slots.primary->id == "clock";
    const bool hasTasks = !m_barPlan.items.empty();
    const bool showClockChip = hasTasks && !m_clockText.empty() && m_clockSize.width > 0
                              && m_expansion != IslandExpansion::Drawer
                              && m_expansion != IslandExpansion::IdleHub;
    const double chipH = std::min(IslandMetrics::kBarChipHeight, std::max(16.0, rect.height - 6.0));
    const double chipY = (rect.height - chipH) / 2.0;
    const double ring = IslandMetrics::kBarRingSize;
    ui::RectF cIconRect, cTitleRect, cSecondaryRect, cPrivacyRect, cOverflowRect, cClockRect;
    m_barChips.clear();
    m_barIcons.clear();
    m_barRings.clear();
    m_barWaveRect = ui::RectF{};
    m_barOverflowRect = ui::RectF{};
    m_miniVisRect = ui::RectF{};
    double bx = IslandMetrics::kCollapsedPaddingH + IslandMetrics::kShoulderInset;
    const bool collapsedMedia = hasTasks
                               && m_barPlan.items.front().role == IslandBarRole::Media;
    if (idleClock && !hasTasks) {
        // Idle: the inline clock — the date (muted, small) and the time
        // (semibold) side by side, baseline-aligned, with the bell past them.
        const double clockW = m_idleDateSize.width + 8.0 + m_idleTimeSize.width;
        m_idleDate->setGeometry({bx, (rect.height - m_idleDateSize.height) / 2.0 - 1.0,
                                 m_idleDateSize.width, m_idleDateSize.height});
        m_idleTime->setGeometry({bx + m_idleDateSize.width + 8.0,
                                 (rect.height - m_idleTimeSize.height) / 2.0,
                                 m_idleTimeSize.width, m_idleTimeSize.height});
        m_idleDate->setVisible(m_morphProgress < 0.5);
        m_idleTime->setVisible(m_morphProgress < 0.5);
        m_idleDate->setOpacity(1.0 - m_morphProgress);
        m_idleTime->setOpacity(1.0 - m_morphProgress);
        cTitleRect = {bx, (rect.height - barTitleHeight) / 2.0, clockW, barTitleHeight};
        bx += clockW + 10.0 + 24.0 + gap;
        if (m_hubBadgeLabel) {
            if (m_unreadCount > 0 && !m_dndActive) {
                const double bellY = (rect.height - 13) / 2.0;
                m_hubBadgeLabel->setGeometry({cTitleRect.x + cTitleRect.width + 7 + 10, bellY - 5, 14, 14});
                m_hubBadgeLabel->setVisible(true);
                m_hubBadgeLabel->setOpacity(1.0 - m_morphProgress);
            } else {
                m_hubBadgeLabel->setVisible(false);
            }
        }
    } else {
        m_idleDate->setVisible(false);
        m_idleTime->setVisible(false);
        if (m_hubBadgeLabel)
            m_hubBadgeLabel->setVisible(false);
        for (size_t i = 0; i < m_barPlan.items.size(); ++i) {
            const IslandBarItem &item = m_barPlan.items[i];
            if (!item.activity)
                continue;
            if (item.role == IslandBarRole::Media) {
                const double chipW = 2 * kBarChipPadH + cIcon + kBarIconGap + collapsedTitleW
                                    + (collapsedTitleW > 0 ? kBarTitleWaveGap : 0)
                                    + IslandMetrics::kBarWaveformWidth;
                const ui::RectF chip{bx, chipY, chipW, chipH};
                cIconRect = {chip.x + kBarChipPadH, chip.y + (chipH - cIcon) / 2.0, cIcon, cIcon};
                cTitleRect = {cIconRect.x + cIcon + kBarIconGap,
                               chip.y + (chipH - barTitleHeight) / 2.0,
                               collapsedTitleW, barTitleHeight};
                m_barChips.push_back(chip);
                m_barIcons.push_back(cIconRect);
                m_barRings.push_back(ui::RectF{});
                m_barWaveRect = {cTitleRect.x + cTitleRect.width + kBarTitleWaveGap,
                                  chip.y + (chipH - IslandMetrics::kBarWaveformHeight) / 2.0,
                                  IslandMetrics::kBarWaveformWidth,
                                  IslandMetrics::kBarWaveformHeight};
                bx += chipW + gap;
            } else {
                const double labelW = i < m_barLabelWidths.size()
                        ? std::max(22.0, m_barLabelWidths[i]) : 22.0;
                const double chipW = 2 * kBarChipPadH + ring + kBarPercentGap + labelW;
                const ui::RectF chip{bx, chipY, chipW, chipH};
                const ui::RectF ringRect{chip.x + kBarChipPadH, chip.y + (chipH - ring) / 2.0, ring, ring};
                m_barChips.push_back(chip);
                m_barIcons.push_back(ui::RectF{});
                m_barRings.push_back(ringRect);
                if (i < m_barLabels.size())
                    m_barLabels[i]->setGeometry({ringRect.x + ring + kBarPercentGap, chip.y, labelW, chipH});
                bx += chipW + gap;
            }
        }
        if (m_barPlan.overflowCount > 0) {
            const size_t labelIndex = m_barPlan.items.size();
            const double labelW = labelIndex < m_barLabelWidths.size()
                    ? std::max(18.0, m_barLabelWidths[labelIndex]) : 18.0;
            const double chipW = 2 * kBarChipPadH + ring + kBarPercentGap + labelW;
            const ui::RectF chip{bx, chipY, chipW, chipH};
            m_barOverflowRect = chip;
            cOverflowRect = chip;
            const ui::RectF ringRect{chip.x + kBarChipPadH, chip.y + (chipH - ring) / 2.0, ring, ring};
            if (labelIndex < m_barLabels.size())
                m_barLabels[labelIndex]->setGeometry({ringRect.x + ring + kBarPercentGap, chip.y, labelW, chipH});
            bx += chipW + gap;
        }
        if (m_slots.privacy) {
            const double privacyW = privacyWidth(*m_slots.privacy);
            cPrivacyRect = {bx, (rect.height - kPrivacyIconSize) / 2.0, privacyW, kPrivacyIconSize};
            bx += privacyW + gap;
        }
        if (showClockChip) {
            const double clockH = m_clockSize.height > 0 ? m_clockSize.height : 14;
            const double chipW = 2 * kClockChipPadH + m_clockSize.width;
            cClockRect = {bx + kClockChipPadH, (rect.height - clockH) / 2.0, m_clockSize.width, clockH};
            bx += chipW;
        }
    }

    const bool hasSubtitle = !m_activity.subtitle.empty();
    const bool hasProgress = m_activity.kind == IslandActivity::Kind::Progress;
    const bool hasEyebrow = m_eyebrowSize.width > 0;
    const bool hud = m_activity.levelHud;
    const bool mediaCard = m_activity.category == IslandActivity::Category::Media
                           && m_expansion != IslandExpansion::Compact;
    const bool showEyebrow = hasEyebrow && !mediaCard;

    // The expanded arrangement's rectangles, computed per layout below and
    // crossfaded in with the morph.
    ui::RectF eIconRect, eTitleRect, eEyebrowRect, eSubtitleRect, eCloseRect, eProgressRect, eElapsedRect,
        eRemainingRect, eClockRect;
    std::vector<ui::RectF> eActionRects;
    m_expandedTaskItems.clear();
    m_expandedTaskRings.clear();
    m_expandedTaskBars.clear();
    m_expandedTaskDivider = {};

    if (mediaCard) {
        // The editorial horizontal card: album art + title/artist on the top
        // row, a thin scrubber flanked by elapsed/total time, centered 32 px
        // controls, and compact active-task rows stacked under a hairline.
        const double padH = IslandMetrics::kContentPaddingH;
        const double padV = IslandMetrics::kContentPaddingV;
        const double contentW = rect.width - 2 * padH;
        const double topY = padV;
        const double eIcon = IslandMetrics::kExpandedIconSize;

        // Top row: album art, title (15 px medium) + artist (12 px), with the
        // persistent clock chip and close button anchored at the right.
        const double artistH = hasSubtitle ? kSubtitleHeight : 0;
        const double textStack = titleHeight + (hasSubtitle ? 4 : 0) + artistH;
        const double topRowH = std::max(eIcon, textStack);
        eIconRect = {padH, topY + (topRowH - eIcon) / 2.0, eIcon, eIcon};
        eCloseRect = {rect.width - padH - kCloseSize, topY + (topRowH - kCloseSize) / 2.0,
                       kCloseSize, kCloseSize};
        double rightReserved = kCloseSize + kTitleCloseGap;
        if (showClockChip) {
            const double clockH = m_clockSize.height > 0 ? m_clockSize.height : 14;
            eClockRect = {eCloseRect.x - kTitleCloseGap - m_clockSize.width,
                           topY + (topRowH - clockH) / 2.0, m_clockSize.width, clockH};
            rightReserved += m_clockSize.width + kTitleCloseGap;
        }
        const double textX = padH + eIcon + 12;
        const double textW = std::max(0.0, rect.width - padH - textX - rightReserved);
        double ty = topY + (topRowH - textStack) / 2.0;
        eTitleRect = {textX, ty, textW, titleHeight};
        ty += titleHeight + (hasSubtitle ? 4 : 0);
        eSubtitleRect = {textX, ty, textW, artistH};
        eEyebrowRect = ui::RectF{};

        // Middle row: thin 4 px scrubber flanked by tabular elapsed/total time.
        const double scrubRowY = topY + topRowH + 12;
        eElapsedRect = {padH, scrubRowY, kPercentWidth, kSubtitleHeight};
        eProgressRect = {padH + kPercentWidth + 8,
                          scrubRowY + (kSubtitleHeight - IslandMetrics::kProgressHeight) / 2.0,
                          std::max(0.0, contentW - 2 * (kPercentWidth + 8)),
                          IslandMetrics::kProgressHeight};
        eRemainingRect = {rect.width - padH - kPercentWidth, scrubRowY,
                           kPercentWidth, kSubtitleHeight};

        // Controls row: 32 px hit targets, centered as a group.
        double controlsW = 0;
        for (size_t i = 0; i < m_actions.size(); ++i)
            if (m_actionWidths[i] > 0)
                controlsW += m_actionWidths[i] + kActionGap;
        if (controlsW > 0)
            controlsW -= kActionGap;
        double cx = padH + (contentW - controlsW) / 2.0;
        const double controlsY = scrubRowY + kSubtitleHeight + 10;
        for (size_t i = 0; i < m_actions.size(); ++i) {
            if (m_actionWidths[i] > 0) {
                const double h = m_actionHeights[i];
                eActionRects.push_back({cx, controlsY + (IslandMetrics::kMediaActionHeight - h) / 2.0,
                                        m_actionWidths[i], h});
                cx += m_actionWidths[i] + kActionGap;
            }
        }

        // Compact active-task rows under a hairline: 18 px ring with icon,
        // title, tabular percent and a thin progress bar.
        for (const IslandBarItem &item : m_barPlan.items) {
            if (item.role == IslandBarRole::Media || !item.activity)
                continue;
            if (m_expandedTaskItems.size() >= size_t(IslandMetrics::kMaxExpandedTaskRows))
                break;
            m_expandedTaskItems.push_back(item);
        }
        if (!m_expandedTaskItems.empty()) {
            const double controlsBottom = controlsY + IslandMetrics::kMediaActionHeight;
            m_expandedTaskDivider = {padH, controlsBottom + 6, contentW, 1};
            double rowY = controlsBottom + 6 + 1 + 6;
            constexpr double kTaskRing = 18;
            constexpr double kTaskPercentW = 40;
            constexpr double kTaskIconGap = 10;
            for (size_t i = 0; i < m_expandedTaskItems.size(); ++i) {
                const ui::RectF ringRect{padH, rowY + (IslandMetrics::kExpandedTaskRowHeight - kTaskRing) / 2.0,
                                          kTaskRing, kTaskRing};
                m_expandedTaskRings.push_back(ringRect);
                m_expandedTaskBars.push_back({ringRect.x + kTaskRing + kTaskIconGap,
                                               rowY + IslandMetrics::kExpandedTaskRowHeight - 12,
                                               std::max(0.0, contentW - kTaskRing - kTaskIconGap), 2});
                rowY += IslandMetrics::kExpandedTaskRowHeight + IslandMetrics::kExpandedTaskRowGap;
            }
        }
    } else {
        // The row layout: title row, subtitle, progress, actions — each row
        // reserved only when the activity has it, so the card is exactly as
        // tall as its content (islandExpandedHeight).
        const double eIcon = IslandMetrics::kExpandedIconSize;
        const double eyebrowH = showEyebrow ? m_eyebrowSize.height : 0;
        const double textStack = eyebrowH + (showEyebrow ? 2 : 0) + titleHeight;
        const double rowHeight = std::max({eIcon, textStack, kCloseSize});
        double y = pad;
        eIconRect = {pad, y + (rowHeight - eIcon) / 2.0, eIcon, eIcon};
        const double textX = pad + eIcon + kIconGap;
        const bool closeable = m_expansion != IslandExpansion::Drawer
                             && m_expansion != IslandExpansion::IdleHub && !hud;
        const double clockReserve = showClockChip ? m_clockSize.width + kTitleCloseGap : 0;
        const double closeReserve = closeable ? kCloseSize + kTitleCloseGap : 0;
        const double textWidth = rect.width - 2 * pad - eIcon - kIconGap - closeReserve - clockReserve;
        const double stackTop = y + (rowHeight - textStack) / 2.0;
        eEyebrowRect = {textX, stackTop, textWidth, eyebrowH};
        eTitleRect = {textX, stackTop + eyebrowH + (showEyebrow ? 2 : 0), textWidth, titleHeight};
        eCloseRect = {rect.width - pad - kCloseSize, y + (rowHeight - kCloseSize) / 2.0, kCloseSize, kCloseSize};
        if (showClockChip) {
            const double clockH = m_clockSize.height > 0 ? m_clockSize.height : 14;
            eClockRect = {rect.width - pad - closeReserve - m_clockSize.width,
                           y + (rowHeight - clockH) / 2.0, m_clockSize.width, clockH};
        }
        y += rowHeight + IslandMetrics::kRowSpacing;

        eSubtitleRect = {pad, y, rect.width - 2 * pad, kSubtitleHeight};
        if (hasSubtitle)
            y += kSubtitleHeight + IslandMetrics::kRowSpacing;

        const double trackWidth = rect.width - 2 * pad - kPercentWidth - kActionGap;
        eProgressRect = {pad, y + (kSubtitleHeight - IslandMetrics::kProgressHeight) / 2.0,
                         trackWidth, IslandMetrics::kProgressHeight};
        eElapsedRect = {rect.width - pad - kPercentWidth, y, kPercentWidth, kSubtitleHeight};
        if (hasProgress)
            y += kSubtitleHeight + IslandMetrics::kRowSpacing;

        double x = pad;
        for (size_t i = 0; i < m_actions.size(); ++i) {
            if (m_actionWidths[i] > 0) {
                eActionRects.push_back({x, y, m_actionWidths[i], IslandMetrics::kActionHeight});
                x += m_actionWidths[i] + kActionGap;
            }
        }
    }

    // The icon and the title glide between the two arrangements; the album art
    // takes the icon's place, resizing with the morph. On the drawer they fade
    // out as the stacked rows fade in.
    const bool drawer = m_expansion == IslandExpansion::Drawer;
    const bool idleHub = m_expansion == IslandExpansion::IdleHub;
    // The card's own views fade out for the drawer and the idle hub, which
    // replace them with their own content.
    const double cardFade = (drawer || idleHub) ? 0 : p;
    const double barOpacity = 1 - p;
    const bool hasMediaChip = std::any_of(m_barPlan.items.begin(), m_barPlan.items.end(),
                                            [](const IslandBarItem &item) {
                                                return item.role == IslandBarRole::Media;
                                            });
    // The idle pill shows the two-tier clock labels instead of the marquee
    // title; the card and the media chip keep the title.
    const bool showTitle = hasTasks ? idleClock || hasMediaChip : false;
    const bool titleFadeOut = drawer || idleHub;
    m_iconRect = lerpRect(cIconRect, eIconRect, p);
    m_art->setGeometry(m_iconRect);
    m_art->setSourceSize({m_iconRect.width, m_iconRect.height});
    m_art->setOpacity(titleFadeOut ? 1 - p : 1);
    m_titleClip->setVisible(showTitle);
    m_titleClip->setOpacity(showTitle ? (titleFadeOut ? 1 - p : 1) : 0);
    m_titleClip->setGeometry(lerpRect(cTitleRect, eTitleRect, p));
    // The title scrolls only when its visible slot is narrower than the text.
    // The drawer, the idle hub and the idle pill (two-tier clock labels) hide
    // the card's marquee, so it rests there.
    if (drawer || idleHub || !showTitle || (!m_expanded && hasTasks && !hasMediaChip)) {
        if (m_marqueeActive) {
            m_marqueeActive = false;
            m_marqueeTimer.stop();
            m_marqueeOffset = 0;
            m_marqueeViewport = -1;
        }
    } else {
        updateMarquee(m_expanded ? eTitleRect.width : collapsedTitleW);
    }
    const double activeTitleHeight = m_titleCompact ? barTitleHeight : titleHeight;
    m_title->setGeometry({-m_marqueeOffset, 0, titleWidth, activeTitleHeight});
    // The edge fade lives inside the label now: armed only while the marquee
    // actually scrolls (a static title skips the layer entirely), over the
    // clip slot's bounds.
    const bool fade = m_marqueeActive && showTitle && !drawer && !idleHub;
    m_title->maskArmed = fade && m_morphProgress < 0.5;
    m_title->maskRect = ui::RectF{m_marqueeOffset, 0,
                                  m_titleClip->geometry().width, activeTitleHeight};
    m_title->maskScrollOffset = m_marqueeOffset;

    // Bar labels (percent / +N) fade with the collapsed bar.
    for (ui::Label *label : m_barLabels) {
        const bool has = !label->text().empty() && p < 0.5;
        label->setVisible(has);
        label->setOpacity(has ? barOpacity : 0);
    }
    // The collapsed media chip's play-ring and every non-media chip's ring
    // are painted by paint(); the old secondary bubble and action view stay
    // hidden, with m_barOverflowRect carrying the overflow hit area.
    m_secondary->setVisible(false);
    m_overflow->setVisible(false);
    m_overflow->setEnabled(false);
    m_overflow->setGeometry(cOverflowRect);

    // The expanded-only content crossfades in with the morph.
    m_eyebrow->setVisible(showEyebrow);
    m_eyebrow->setOpacity(showEyebrow ? cardFade : 0);
    m_eyebrow->setGeometry(eEyebrowRect);
    m_subtitle->setVisible(hasSubtitle);
    m_subtitle->setOpacity(hasSubtitle ? cardFade : 0);
    m_subtitle->setGeometry(eSubtitleRect);

    m_progress->setVisible(hasProgress);
    m_progress->setOpacity(hasProgress ? cardFade : 0);
    m_progress->setGeometry(eElapsedRect);
    // On the media card, the remaining-time timestamp sits right of elapsed;
    // the visualizer's clip zone is column 2.
    const bool showRemaining = hasProgress && mediaCard;
    m_progressRemaining->setVisible(showRemaining);
    m_progressRemaining->setOpacity(showRemaining ? cardFade : 0);
    m_progressRemaining->setGeometry(eRemainingRect);
    m_progressRect = hasProgress ? eProgressRect : ui::RectF{};
    // The expanded media card is now an editorial horizontal stack: the old
    // 3-column sine visualizer and utility speaker icon are removed.
    m_visualizerRect = ui::RectF{};
    m_clock->setVisible(showClockChip);
    m_clock->setOpacity(showClockChip ? 1.0 : 0.0);
    m_clock->setGeometry(showClockChip ? lerpRect(cClockRect, eClockRect, p) : ui::RectF{});
    m_clockRect = showClockChip ? m_clock->geometry() : ui::RectF{};
    // Compact active-task row labels inside the expanded media card.
    for (size_t i = 0; i < m_taskTitles.size(); ++i) {
        const bool shown = mediaCard && i < m_expandedTaskRings.size();
        m_taskTitles[i]->setVisible(shown);
        m_taskTitles[i]->setOpacity(shown ? cardFade : 0);
        m_taskPercents[i]->setVisible(shown);
        m_taskPercents[i]->setOpacity(shown ? cardFade : 0);
        if (shown) {
            const ui::RectF ring = m_expandedTaskRings[i];
            constexpr double kTaskPercentW = 40;
            constexpr double kTaskIconGap = 10;
            const double contentW = rect.width - 2 * IslandMetrics::kContentPaddingH;
            const double titleX = ring.x + ring.width + kTaskIconGap;
            const double titleW = std::max(0.0, contentW - ring.width - kTaskIconGap - kTaskPercentW - 4);
            const double textY = ring.y + (ring.height - kSubtitleHeight) / 2.0;
            m_taskTitles[i]->setGeometry({titleX, textY, titleW, kSubtitleHeight});
            m_taskPercents[i]->setGeometry({rect.width - IslandMetrics::kContentPaddingH - kTaskPercentW,
                                              textY, kTaskPercentW, kSubtitleHeight});
        }
    }

    // The close button belongs to the card only: hidden and inert in the
    // drawer, the idle hub and the level HUD, so no invisible hit target sits
    // at their corner.
    const bool closeable = !drawer && !idleHub && !hud;
    m_close->setVisible(closeable);
    m_close->setOpacity(closeable ? cardFade : 0);
    m_close->setEnabled(closeable && p > 0.5);
    m_close->setGeometry(eCloseRect);

    for (size_t i = 0; i < m_actions.size(); ++i) {
        const bool has = i < eActionRects.size();
        m_actions[i]->setVisible(has);
        m_actions[i]->setOpacity(has ? cardFade : 0);
        m_actions[i]->setEnabled(has && !drawer && p > 0.5);
        if (has)
            m_actions[i]->setGeometry(eActionRects[i]);
    }

    // The Quick Status Drawer: a stacked list of the overflow tasks, shown in
    // place of the card when the overflow cluster is focused.
    constexpr double kDrawerRowHeight = 32;
    double ry = IslandMetrics::kPadding;
    for (size_t i = 0; i < m_drawerRows.size(); ++i) {
        const bool hasText = !m_drawerRows[i]->text().empty();
        m_drawerRows[i]->setVisible(drawer && hasText);
        m_drawerRows[i]->setOpacity(drawer && hasText ? p : 0);
        if (drawer && hasText) {
            m_drawerRows[i]->setGeometry({IslandMetrics::kPadding, ry,
                                          rect.width - 2 * IslandMetrics::kPadding, kDrawerRowHeight - 8});
            ry += kDrawerRowHeight;
        }
    }

    // The idle hub: lay out its three columns when it is the expansion mode;
    // otherwise hide its views so they never linger over the card or drawer.
    if (idleHub) {
        layoutIdleHub(p);
    } else {
        for (ui::Label *v : {m_hubMonth, m_hubFooter, m_hubNotifHeader, m_hubQuickHeader, m_hubNotifEmpty,
                             m_hubBattery})
            v->setVisible(false);
        for (ui::Label *v : m_hubWeekdays)
            v->setVisible(false);
        for (ui::Label *v : m_hubDates)
            v->setVisible(false);
        for (ui::Label *v : m_hubNotifTitles)
            v->setVisible(false);
        for (ui::Label *v : m_hubNotifTimes)
            v->setVisible(false);
        for (ui::Label *v : m_hubNotifBodies)
            v->setVisible(false);
        for (IslandActionView *v : m_hubNotifRows)
            v->setVisible(false);
        for (ui::ImageView *v : m_hubNotifIcons)
            v->setVisible(false);
        m_hubCalPrev->setVisible(false);
        m_hubCalNext->setVisible(false);
        m_hubClearAll->setVisible(false);
        for (IslandActionView *v : m_hubToggles)
            v->setVisible(false);
    }

    m_clock->setVisible(showClockChip);
    m_clock->setOpacity(showClockChip ? 1.0 : 0.0);
    m_clock->setGeometry(showClockChip ? lerpRect(cClockRect, eClockRect, p) : ui::RectF{});
    m_clockRect = showClockChip ? m_clock->geometry() : ui::RectF{};
    // The privacy dot is drawn in paint() at this rect.
    m_privacyRect = m_slots.privacy ? cPrivacyRect : ui::RectF{};
}

void IslandView::paint(ui::Painter &painter)
{
    const ui::RectF bounds = localRect();

    // The docked glassmorphism shell: a deep translucent dark tint over the
    // window's backdrop blur, in the docked container shape — a flush pill
    // inside the top panel, or a card springing down out of it — with a
    // luminous gradient border.
    const bool mediaCard = m_activity.category == IslandActivity::Category::Media
                           && m_expansion != IslandExpansion::Compact;
    const ui::Path shell = buildDockedIslandPath(bounds.width, bounds.height, IslandMetrics::kDockPanelHeight,
                                                 m_drawn.radius, IslandMetrics::kExpandedShoulderRadius);
    // No drop shadow: the docked card is flush with the top panel, and a
    // rounded-rect shadow bloomed outside the top corners and below the
    // silhouette as a muddy halo. The translucent glass tint, backdrop blur
    // and luminous border define the card on their own.
    painter.fillPath(shell, islandShellFill());

    // A crisp 1 px subtle inner hairline border so the obsidian notch stays
    // legible over bright and dark wallpapers without a neon outline.
    constexpr double kBorderWidth = 1.0;
    ui::Path ring;
    ring.setFillRule(ui::Path::FillRule::EvenOdd);
    ring.addPath(shell);
    ui::Path inner = buildDockedIslandPath(bounds.width - 2 * kBorderWidth, bounds.height - 2 * kBorderWidth,
                                           IslandMetrics::kDockPanelHeight,
                                           std::max(m_drawn.radius - kBorderWidth, 0.0),
                                           std::max(IslandMetrics::kExpandedShoulderRadius - kBorderWidth, 0.0));
    inner.translate(kBorderWidth, kBorderWidth);
    ring.addPath(inner);
    painter.fillPath(ring, islandSurfaceInk(0.10));

    const double barFade = 1 - m_morphProgress;
    // The collapsed multi-task notch: each module sits on a subtle chip, with
    // the media chip's animated play-ring fallback and live waveform, and the
    // download / file-copy chips' compact progress rings. Fades out with the
    // morph into the expanded card.
    const bool barIdleClock = m_slots.primary && m_slots.primary->id == "clock";
    const bool hasBarTasks = !m_barPlan.items.empty();
    if (barFade > 0.02 && hasBarTasks) {
        const IslandTheme theme = islandTheme();
        const bool hoveredNow = isHovered() && m_morphProgress < 0.5;
        const ui::Color chipFill = hoveredNow ? theme.chipHover : theme.chip;
        for (const ui::RectF &chip : m_barChips) {
            painter.drawRoundedRect(chip, ui::RoundedShape{theme.chipRadius, 0, ui::Corners::Circular},
                                     withAlpha(chipFill, barFade), 1,
                                     withAlpha(theme.hairline, barFade));
        }
        if (m_clockRect.width > 0) {
            const ui::RectF clockChip{m_clockRect.x - kClockChipPadH,
                                       (bounds.height - theme.chipHeight) / 2.0,
                                       m_clockRect.width + 2 * kClockChipPadH,
                                       theme.chipHeight};
            painter.drawRoundedRect(clockChip, ui::RoundedShape{theme.chipRadius, 0, ui::Corners::Circular},
                                     withAlpha(chipFill, barFade), 1,
                                     withAlpha(theme.hairline, barFade));
        }
        const double ringPhaseDegrees = m_ringPhase * 180.0 / 3.14159265358979323846;
        const bool artReady = !m_art->source().empty()
                            && m_art->status() == ui::ImageView::Status::Ready;
        const double mediaEnergy = m_ringSpring
                ? std::clamp(m_ringSpring->position(), 0.0, 1.0)
                : (m_activity.wantsFrames ? 1.0 : 0.0);
        for (size_t i = 0; i < m_barPlan.items.size() && i < m_barIcons.size(); ++i) {
            const IslandBarItem &item = m_barPlan.items[i];
            if (!item.activity)
                continue;
            if (item.role == IslandBarRole::Media) {
                if (!artReady)
                    paintPlayRing(painter, m_barIcons[i], theme, ringPhaseDegrees, mediaEnergy, barFade);
            } else if (i < m_barRings.size() && m_barRings[i].width > 0) {
                paintProgressRing(painter, m_barRings[i], item.activity->progress, theme, barFade);
                const ui::Color ink = withAlpha(theme.textPrimary, barFade);
                if (item.role == IslandBarRole::Download)
                    paintDownloadIcon(painter, m_barRings[i], ink);
                else
                    paintCopyIcon(painter, m_barRings[i], ink);
            }
        }
        if (m_barWaveRect.width > 0)
            paintWaveform(painter, m_barWaveRect, theme, m_visualizerPhase, mediaEnergy, barFade);
        if (m_barPlan.overflowCount > 0 && m_barOverflowRect.width > 0) {
            const ui::RectF ringRect{
                    m_barOverflowRect.x + kBarChipPadH,
                    m_barOverflowRect.y
                            + (m_barOverflowRect.height - IslandMetrics::kBarRingSize) / 2.0,
                    IslandMetrics::kBarRingSize, IslandMetrics::kBarRingSize};
            paintProgressRing(painter, ringRect, m_barPlan.overflowProgress, theme, barFade * 0.9);
        }
    }

    // The idle hub's furniture: a hairline down each column seam, the today
    // cell's 26 px gradient disc, a vector-bell fallback for notification cards
    // without an icon, and the battery glyph beside the status row. All fade in
    // with the morph, so none sits on the collapsed bar.
    if (m_expansion == IslandExpansion::IdleHub && m_morphProgress > 0.5) {
        const double hubFade = (m_morphProgress - 0.5) * 2.0;
        // The same content-driven column widths the layout uses, so the seams
        // fall exactly between the columns.
        double col1W, col2W, col3W;
        idleHubColumnWidths(col1W, col2W, col3W);
        const double seamY = IslandMetrics::kContentPaddingV;
        const double seamH = bounds.height - 2 * IslandMetrics::kContentPaddingV;
        const double seam1 = IslandMetrics::kContentPaddingH + col1W + IslandMetrics::kIdleHubColGap / 2.0;
        const double seam2 = seam1 + IslandMetrics::kIdleHubColGap + col2W;
        for (double seamX : {seam1, seam2}) {
            painter.fillRoundedRect(ui::RectF{seamX - 0.5, seamY, 1, seamH}, 0.5,
                                    islandSurfaceInk(0.08 * hubFade));
        }

        // Today: a 26 px accent disc behind the bold date.
        if (m_hubTodayCell >= 0 && m_hubTodayCell < 42) {
            const ui::RectF cell = m_hubDates[size_t(m_hubTodayCell)]->geometry();
            const double d = 26;
            const ui::RectF disc{cell.x + (cell.width - d) / 2.0, cell.y + (cell.height - d) / 2.0, d, d};
            painter.fillRoundedRect(disc, d / 2.0, islandAccent().withAlpha(hubFade));
        }

        // The notification fallback: where a card's app icon did not resolve, a
        // 28 px rounded square with a crisp vector bell stands in, so the left
        // edge is never a blank gap.
        for (size_t i = 0; i < m_hubNotifRows.size(); ++i) {
            if (!m_hubNotifRows[i]->isVisible() || !m_hubNotifIcons[i]->source().empty())
                continue;
            const ui::RectF r = m_hubNotifRows[i]->geometry();
            const double side = 28;
            const ui::RectF box{r.x + 10, r.y + (r.height - side) / 2.0, side, side};
            painter.drawRoundedRect(box, ui::RoundedShape{8, 0, ui::Corners::Circular},
                                    islandSurfaceInk(0.08 * hubFade), 1,
                                    islandSurfaceInk(0.10 * hubFade));
            // A small bell centred in the box.
            const double bcx = box.x + side / 2.0;
            const double bcy = box.y + side / 2.0;
            ui::Path bell;
            bell.moveTo(bcx - 5, bcy + 3);
            bell.cubicTo(bcx - 5, bcy - 1, bcx - 5, bcy - 6, bcx, bcy - 6);
            bell.cubicTo(bcx + 5, bcy - 6, bcx + 5, bcy - 1, bcx + 5, bcy + 3);
            bell.lineTo(bcx - 5, bcy + 3);
            bell.close();
            painter.fillPath(bell, islandMutedText().withAlpha(hubFade));
            painter.fillEllipse(ui::RectF{bcx - 1.5, bcy + 3.5, 3, 3},
                                islandMutedText().withAlpha(hubFade));
        }

        // The battery: an 18x10 rounded outline with a terminal nub, a dynamic
        // fill bar and a tiny lightning bolt while charging — 8 px left of the
        // status label.
        if (m_hubBattery->isVisible()) {
            const ui::RectF label = m_hubBattery->geometry();
            const ui::RectF bat{label.x - 8 - 18, label.y + (label.height - 10) / 2.0, 18, 10};
            const ui::Color batInk = islandMutedText().withAlpha(hubFade);
            ui::Path outline;
            outline.addRoundedRect(bat, 2.5, 2.5);
            painter.fillPath(outline.stroked(1.2, ui::LineCap::Round, ui::LineJoin::Round), batInk);
            // The terminal nub.
            painter.fillRect(ui::RectF{bat.x + bat.width, bat.y + 3, 1.5, 4}, batInk);
            // The dynamic fill bar: green when healthy, amber when low.
            const double fillW = (bat.width - 3) * std::clamp(m_hubData.batteryPercent / 100.0, 0.0, 1.0);
            const ui::Color fillInk = ui::Color::rgb(m_hubData.batteryPercent <= 20 ? 0xF59E0Bu : 0x4ADE80u)
                                          .withAlpha(hubFade);
            painter.fillRoundedRect(ui::RectF{bat.x + 1.5, bat.y + 1.5, fillW, bat.height - 3}, 1, fillInk);
            // A tiny lightning bolt while charging.
            if (m_hubData.charging) {
                const double cx = bat.x + bat.width / 2.0;
                const double cy = bat.y + bat.height / 2.0;
                ui::Path bolt;
                bolt.moveTo(cx + 1, cy - 3.5);
                bolt.lineTo(cx - 1.5, cy + 0.5);
                bolt.lineTo(cx, cy + 0.5);
                bolt.lineTo(cx - 1, cy + 3.5);
                bolt.lineTo(cx + 1.5, cy - 0.5);
                bolt.lineTo(cx, cy - 0.5);
                bolt.close();
                painter.fillPath(bolt, islandShellFill().withAlpha(hubFade));
            }
        }
    }

    // The collapsed bar's privacy micro-dot, drawn behind its views; it fades
    // out as the expanded card fades in.
    if (barFade > 0.05) {
        if (m_slots.privacy && m_privacyRect.width > 0)
            paintPrivacyIcons(painter, *m_slots.privacy, m_privacyRect, kPrivacyIconSize, barFade);
        // The idle pill's notification furniture (State 01): the bell with its
        // compact glowing unread badge, or the crescent moon while Do Not
        // Disturb is on. It sits just past the clock's title.
        if (m_slots.primary && m_slots.primary->id == "clock") {
            const ui::RectF title = m_titleClip->geometry();
            const double side = 13;
            const double bx = title.x + title.width + 7;
            const double by = (bounds.height - side) / 2.0;
            if (m_dndActive) {
                // The crescent moon: a disc with an offset disc cut out.
                ui::Path moon;
                moon.setFillRule(ui::Path::FillRule::EvenOdd);
                moon.addEllipse(ui::RectF{bx, by, side, side});
                moon.addEllipse(ui::RectF{bx + side * 0.35, by - side * 0.25, side, side});
                painter.fillPath(moon, islandText().withAlpha(0.92 * barFade));
            } else {
                // Muted ink when idle; the accent badge is reserved for unread.
                const ui::Color bellInk = m_unreadCount > 0
                        ? islandText().withAlpha(0.9 * barFade)
                        : islandMutedText().withAlpha(0.9 * barFade);
                paintBellIcon(painter, {bx, by, side, side}, bellInk);
                if (m_unreadCount > 0) {
                    // One clean badge: a 14 px warm-amber disc with a 1.5 px
                    // dark cutout ring at the bell's top-right. The crisp count
                    // label (positioned in layout) sits over it; the badge is
                    // hidden entirely when the count is zero.
                    const ui::RectF badge{bx + side - 3, by - 5, 14, 14};
                    painter.drawRoundedRect(badge, ui::RoundedShape{7, 0, ui::Corners::Circular},
                                            ui::Color::rgb(0xF59E0Bu).withAlpha(barFade), 1.5,
                                            islandShellFill().withAlpha(barFade));
                }
            }
        }
    }

    // The media card's compact active-task rows (download / file-copy): a
    // subtle hairline divider, then each row's ring + crisp vector icon and
    // thin progress bar.
    if (mediaCard && m_morphProgress > 0.05 && !m_expandedTaskItems.empty()) {
        const IslandTheme theme = islandTheme();
        painter.save();
        painter.multiplyOpacity(m_morphProgress);
        painter.fillRect(m_expandedTaskDivider, islandSurfaceInk(0.10));
        for (size_t i = 0; i < m_expandedTaskItems.size() && i < m_expandedTaskRings.size(); ++i) {
            const IslandBarItem &item = m_expandedTaskItems[i];
            if (!item.activity)
                continue;
            const ui::RectF ringRect = m_expandedTaskRings[i];
            paintProgressRing(painter, ringRect, item.activity->progress, theme, 1.0);
            const ui::Color ink = theme.textPrimary;
            if (item.role == IslandBarRole::Download)
                paintDownloadIcon(painter, ringRect, ink);
            else
                paintCopyIcon(painter, ringRect, ink);
            if (i < m_expandedTaskBars.size() && m_expandedTaskBars[i].width > 0) {
                const ui::RectF bar = m_expandedTaskBars[i];
                painter.fillRoundedRect(bar, bar.height / 2.0, islandSurfaceInk(0.16));
                const double fill = std::clamp(item.activity->progress / 100.0, 0.0, 1.0);
                if (fill > 0) {
                    painter.fillRoundedRect({bar.x, bar.y, bar.width * fill, bar.height},
                                             bar.height / 2.0, islandAccent());
                }
            }
        }
        painter.restore();
    }

    // The icon fallback: for media, a prominent cyan -> violet gradient
    // placeholder is always painted — the ImageView paints the cover art over
    // it when there is one, and it shows through when the art is absent or has
    // not loaded. The other activities get a tinted circle. The idle clock has
    // no art and no task indicator, so its orphaned icon layer is skipped
    // entirely — no stray disc on the pill or behind the hub.
    const bool idleClock = m_activity.id == "clock";
    const ui::Color icon = m_activity.accent ? ui::Color::rgb(*m_activity.accent) : ui::accent::blue;
    if (m_iconRect.width > 0 && !idleClock && m_morphProgress > 0.05) {
        if (m_activity.levelHud) {
            // The level HUD's icon: the shell's own SVG, white over the dark
            // glass, centred in the icon box.
            if (!m_activity.icon.empty()) {
                const double side = std::min(m_iconRect.width, m_iconRect.height) * 0.6;
                const ui::RectF iconRect{m_iconRect.x + (m_iconRect.width - side) / 2.0,
                                          m_iconRect.y + (m_iconRect.height - side) / 2.0,
                                          side, side};
                painter.drawSvg(m_activity.icon, iconRect, islandText());
            }
        } else if (m_activity.id.rfind("privacy", 0) == 0) {
            // The privacy card: the active sensors' icons over a subtle disc.
            painter.fillEllipse(m_iconRect, islandSurfaceInk(0.08));
            const bool both = privacyHasSensor(m_activity, "camera")
                            && privacyHasSensor(m_activity, "microphone");
            const double side = std::min(m_iconRect.width, m_iconRect.height) * (both ? 0.42 : 0.56);
            paintPrivacyIcons(painter, m_activity, m_iconRect, side, 1.0);
        } else if (mediaCard) {
            // The media art fallback while the cover is absent or still
            // loading: a rounded glass tile carrying a music-note icon. It
            // deliberately carries no play/pause glyph, since the card's
            // primary button already shows that state.
            const ui::RectF tile = m_iconRect;
            painter.save();
            painter.multiplyOpacity(m_morphProgress);
            const ui::Color tileFill = ui::Color::rgb(0x161A28u).withAlpha(0.92);
            painter.fillRoundedRect(tile, 10, tileFill);
            painter.strokeRoundedRect(tile, 10, islandSurfaceInk(0.10), 1);
            const std::string note = panel::artwork("media-cover", islandDark());
            if (!note.empty()) {
                const double side = std::min(tile.width, tile.height) * 0.58;
                const ui::RectF noteRect{tile.x + (tile.width - side) / 2.0,
                                          tile.y + (tile.height - side) / 2.0, side, side};
                painter.drawSvg(note, noteRect, islandAccent());
            }
            painter.restore();
        } else if (m_art->source().empty()) {
            painter.fillEllipse(m_iconRect, icon);
        }
    }

    // The scrubber: the track and its fill, fading in with the morph. The
    // media card's fill is a cyan -> violet gradient; the others a solid accent.
    if (m_activity.kind == IslandActivity::Kind::Progress && m_progressRect.width > 0 && m_morphProgress > 0.05) {
        painter.save();
        painter.multiplyOpacity(m_morphProgress);
        const double r = IslandMetrics::kProgressHeight / 2.0;
        // The track follows the theme's surface ink so it stays visible in
        // both light and dark themes.
        const ui::Color track = islandSurfaceInk(0.18);
        painter.drawRoundedRect(m_progressRect, ui::RoundedShape{r, 0, ui::Corners::Circular}, track);
        const double fill = std::clamp(m_activity.progress / 100.0, 0.0, 1.0);
        const ui::RectF fillRect{m_progressRect.x, m_progressRect.y, m_progressRect.width * fill,
                                 m_progressRect.height};
        if (mediaCard || m_activity.levelHud) {
            const ui::Color accent = islandAccent();
            ui::LinearGradient grad;
            grad.start = {m_progressRect.x, 0};
            grad.end = {m_progressRect.x + m_progressRect.width, 0};
            grad.stops = {{0.0, accent}, {1.0, accent.withAlpha(0.65)}};
            painter.fillRoundedRect(fillRect, r, grad);
        } else {
            painter.drawRoundedRect(fillRect, ui::RoundedShape{r, 0, ui::Corners::Circular}, icon);
        }
        painter.restore();
    }
}

void IslandView::pointerPress(const ui::PointerEvent &event)
{
    const auto inRect = [](const ui::RectF &r, const ui::PointF &pt) {
        return pt.x >= r.x && pt.x < r.x + r.width && pt.y >= r.y && pt.y < r.y + r.height;
    };
    if (onScrubber(event)) {
        m_seeking = true;
        m_lastSeekFraction = -1;
        seekAt(event);
        return;
    } else if (onLevelHud(event)) {
        m_adjustingLevel = true;
        m_lastLevelFraction = -1;
        levelAt(event);
        return;
    } else if (m_morphProgress < 0.5 && m_slots.privacy && inRect(m_privacyRect, event.position)) {
        if (onPrivacyTaken)
            onPrivacyTaken();
    } else if (m_morphProgress < 0.5 && m_barOverflowRect.width > 0
               && inRect(m_barOverflowRect, event.position)) {
        if (onOverflowTaken)
            onOverflowTaken();
    } else if (onPressed) {
        // While the expanded card is still morphing open, its controls are
        // faded out and disabled; a press that lands between them must not
        // toggle the card shut before the user can reach a button. Once open,
        // a background press collapses it as usual.
        const bool stillOpening = m_expanded && m_morphProgress < 0.5;
        if (!stillOpening)
            onPressed();
    }
}

void IslandView::pointerRelease(const ui::PointerEvent &event)
{
    if (m_seeking) {
        seekAt(event);
        m_seeking = false;
    }
    if (m_adjustingLevel) {
        levelAt(event);
        m_adjustingLevel = false;
    }
}

void IslandView::pointerMove(const ui::PointerEvent &event)
{
    // Scrubbing: the seek follows the pointer while the press is down.
    if (m_seeking)
        seekAt(event);
    // The level HUD follows the drag too.
    if (m_adjustingLevel)
        levelAt(event);
}

bool IslandView::onScrubber(const ui::PointerEvent &event) const
{
    // A generous vertical band around the thin track, so a near miss still
    // seeks; horizontally it is strictly the scrubber itself (column 1), so
    // the visualizer and controls beside it never start a seek.
    const double left = m_progressRect.x - 2;
    const double right = m_progressRect.x + m_progressRect.width + 2;
    return m_activity.category == IslandActivity::Category::Media && m_activity.length > 0 &&
           m_progressRect.width > 0 && m_morphProgress >= 0.5 &&
           event.position.x >= left && event.position.x <= right &&
           event.position.y >= m_progressRect.y - 12 && event.position.y <= m_progressRect.y + m_progressRect.height + 12;
}

void IslandView::seekAt(const ui::PointerEvent &event)
{
    if (m_progressRect.width <= 0)
        return;
    const double fraction = std::clamp((event.position.x - m_progressRect.x) / m_progressRect.width, 0.0, 1.0);
    if (std::abs(fraction - m_lastSeekFraction) < 0.001)
        return;
    m_lastSeekFraction = fraction;
    if (onSeek)
        onSeek(fraction);
}

bool IslandView::onLevelHud(const ui::PointerEvent &event) const
{
    // The level HUD's track: the same generous vertical band as the media
    // scrubber, horizontally strictly its own track.
    if (!m_activity.levelHud || !m_activity.levelHudInteractive || m_progressRect.width <= 0
        || m_morphProgress < 0.5)
        return false;
    const double left = m_progressRect.x - 2;
    const double right = m_progressRect.x + m_progressRect.width + 2;
    return event.position.x >= left && event.position.x <= right
           && event.position.y >= m_progressRect.y - 12
           && event.position.y <= m_progressRect.y + m_progressRect.height + 12;
}

void IslandView::levelAt(const ui::PointerEvent &event)
{
    if (!m_activity.levelHud || m_progressRect.width <= 0)
        return;
    const double fraction = std::clamp((event.position.x - m_progressRect.x) / m_progressRect.width, 0.0, 1.0);
    if (!m_activity.levelHudInteractive || std::abs(fraction - m_lastLevelFraction) < 0.001)
        return;
    m_lastLevelFraction = fraction;
    // Follow the pointer right away; the Island writes the level and refreshes
    // the icon and text.
    m_activity.progress = IslandActivity::clampPercent(fraction * 100.0);
    char percent[8];
    std::snprintf(percent, sizeof percent, "%d%%", int(std::lround(m_activity.progress)));
    m_progress->setText(percent);
    requestPaint();
    if (onLevelChanged)
        onLevelChanged(fraction);
}

void IslandView::hoverChanged()
{
    const bool hovered = isHovered();
    if (window()) {
        if (!m_breath) {
            m_breath = std::make_unique<IslandBreath>(window());
            m_breath->onBreath = [this] {
                m_breathValue = m_breath ? m_breath->position() : 0.0;
                computeGeometry();
                m_drawn = lerpGeometry(m_collapsedGeometry, m_expandedGeometry, m_morphProgress);
                if (onGeometryChanged)
                    onGeometryChanged(m_drawn);
                requestLayout();
                requestPaint();
            };
        }
        // Hover only breathes the collapsed notch; an expanded island ignores
        // pointer overshoot so it never twitches while the card is open.
        m_breath->setHovered(!m_expanded && hovered);
    }
    if (onHoverChanged)
        onHoverChanged(hovered);
}

} // namespace bayu::shell