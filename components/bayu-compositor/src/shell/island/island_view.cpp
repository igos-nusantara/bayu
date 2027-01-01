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

// Theme-aware island palette: the shell follows Pitaloka's light/dark tokens
// instead of staying a dark pill with a hardcoded cyan/violet gradient.
bool islandDark()
{
    return ui::Theme::current().darkMode;
}

ui::Color islandShellFill()
{
    return islandDark() ? ui::Color::rgb(0x0E101Au).withAlpha(0.88)
                         : ui::Color::rgb(0xFAFAFCu).withAlpha(0.95);
}

ui::Color islandText()
{
    return ui::Theme::current().text;
}

ui::Color islandMutedText()
{
    return ui::Theme::current().disabledText;
}

ui::Color islandSurfaceInk(double alpha)
{
    return islandDark() ? ui::Color::rgb(0xFFFFFFu).withAlpha(alpha)
                         : ui::Color::rgb(0x000000u).withAlpha(alpha * 0.6);
}

ui::Color islandAccent()
{
    return ui::Theme::current().highlight;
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

// A transparent overlay over the clipped title, fading its edges while the
// marquee scrolls so text does not hard-cut at the slot boundary.
class IslandTitleFade : public ui::View
{
public:
    bool acceptsPointer() const override { return false; }

protected:
    void paint(ui::Painter &painter) override
    {
        const ui::RectF r = localRect();
        const double fadeW = std::min(18.0, r.width * 0.25);
        if (fadeW <= 0)
            return;
        const ui::Color edge = islandShellFill();
        ui::LinearGradient left;
        left.start = {r.x, 0};
        left.end = {r.x + fadeW, 0};
        left.stops = {{0.0, edge}, {1.0, edge.withAlpha(0.0)}};
        painter.fillRoundedRect({r.x, r.y, fadeW, r.height}, 0, left);
        ui::LinearGradient right;
        right.start = {r.x + r.width - fadeW, 0};
        right.end = {r.x + r.width, 0};
        right.stops = {{0.0, edge.withAlpha(0.0)}, {1.0, edge}};
        painter.fillRoundedRect({r.x + r.width - fadeW, r.y, fadeW, r.height}, 0, right);
    }
};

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

// The media card's utility audio-output icon: the shell's symbolic speaker,
// resolved once (paint() tints it, so the file's own colour does not matter).
const std::string audioIconFile()
{
    return panel::artwork("audio-volume-high-symbolic", islandDark());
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
}

void IslandActionView::setLabel(std::string label)
{
    m_label->setText(std::move(label));
    requestLayout();
}

void IslandActionView::setFill(uint32_t rgb)
{
    m_fill = rgb;
    m_label->setColor(ui::ColorRecipe(ui::Color::rgb(islandContrastInk(rgb))));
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
                                m_active ? ui::Theme::current().highlightedText : islandMutedText());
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
        // Skip: transparent, with a subtle disc on hover or press.
        painter.fillEllipse(rect, islandSurfaceInk(m_pressed ? 0.14 : 0.08));
    }
    if (!m_iconFile.empty()) {
        const double side = std::min(rect.width, rect.height) * 0.5;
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
    m_title = m_titleClip->addChild<ui::Label>();
    m_titleFade = addChild<IslandTitleFade>();
    m_titleFade->setVisible(false);
    m_title->setFontSize(16);
    m_title->setWeight(700);
    // No ellipsis: the clip viewport hides the overflow while scrolling.
    m_title->setElide(ui::Label::Elide::None);
    // Tabular numerals so the idle clock's digits never jitter as they tick.
    m_title->setFontFeatures({{"tnum", 1}});
    m_title->setColor(ui::ColorRecipe(islandText()));
    m_subtitle = addChild<ui::Label>();
    m_subtitle->setFontSize(13);
    m_subtitle->setElide(ui::Label::Elide::Right);
    m_subtitle->setColor(ui::ColorRecipe(islandMutedText()));
    m_progress = addChild<ui::Label>();
    m_progress->setFontSize(12);
    m_progress->setTextAlignment(ui::Label::TextAlignment::Right);
    m_progress->setFontFeatures({{"tnum", 1}});
    m_progress->setColor(ui::ColorRecipe(islandText()));
    // The scrubber's remaining-time timestamp, right of the elapsed one.
    m_progressRemaining = addChild<ui::Label>();
    m_progressRemaining->setFontSize(12);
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
    // The persistent clock+date chip: small, tabular, muted, never elided.
    m_clock = addChild<ui::Label>();
    m_clock->setFontSize(12);
    m_clock->setWeight(600);
    m_clock->setFontFeatures({{"tnum", 1}});
    m_clock->setElide(ui::Label::Elide::None);
    m_clock->setColor(ui::ColorRecipe(islandMutedText()));
    m_clock->setVisible(false);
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
        m_progressRemaining->setText("-" + islandFormatTime(length - position));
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
    m_clockSize = text.empty() ? ui::SizeF{} : m_clock->preferredSize();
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
    m_overflow->setLabel("+" + std::to_string(m_slots.overflow.size()));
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
        if (m_activity.length > 0) {
            m_progressRemaining->setText("-" + islandFormatTime(m_activity.length - m_activity.position));
            m_progressRemaining->setVisible(true);
        } else {
            m_progressRemaining->setVisible(false);
        }
    } else if (m_activity.kind == IslandActivity::Kind::Progress) {
        char percent[8];
        std::snprintf(percent, sizeof percent, "%d%%", int(std::lround(m_activity.progress)));
        m_progress->setText(percent);
        m_progress->setTextAlignment(ui::Label::TextAlignment::Right);
        m_progressRemaining->setVisible(false);
    } else {
        m_progress->setText({});
        m_progressRemaining->setVisible(false);
    }
    const bool mediaCard = m_activity.category == IslandActivity::Category::Media
                           && m_expansion != IslandExpansion::Compact;
    m_overflow->setFill(islandDark() ? 0x141826u : 0xE9ECF4u);
    // The media controls are dark glass; the other activities' pills are
    // light with dark ink by the island's contrast rule.
    const uint32_t fill = mediaCard ? (islandDark() ? 0x141826u : 0xECEFF5u)
                                     : (islandDark() ? 0xF2F2F2u : 0xE6E9F0u);
    m_close->setFill(fill);
    m_actionWidths.clear();
    m_actionHeights.clear();
    for (size_t i = 0; i < m_actions.size(); ++i) {
        if (i < m_activity.actions.size()) {
            const IslandActivity::Action &action = m_activity.actions[i];
            m_actions[i]->setLabel(action.label);
            m_actions[i]->setFill(fill);
            if (mediaCard) {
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
    // costs no text measuring.
    m_titleSize = m_title->preferredSize();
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
    const double distance = m_titleSize.width - viewportWidth;
    if (distance <= 1.0) {
        // The whole title fits its slot: no scrolling, no timer.
        m_marqueeActive = false;
        m_marqueeTimer.stop();
        m_marqueeOffset = 0;
        m_title->setGeometry({0, 0, m_titleSize.width, m_titleSize.height});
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
    // Collapsed: the multi-activity bar — the primary pill, the secondary
    // bubble, the privacy dot and the overflow cluster, with elastic gaps.
    const double pad = IslandMetrics::kPadding;
    // The gap springs while the bar's composition changes; without a window
    // (and thus no IslandGap) it rests at the elastic value.
    const double gap = m_gap ? m_gap->position() : IslandMetrics::kElasticGap;
    double barWidth = 2 * pad;
    int shown = 0;
    if (m_slots.primary) {
        const bool isClock = m_slots.primary->id == "clock";
        // The idle clock has no art and no task indicator, so it reserves no
        // icon slot; other primaries do. The clock's bell (or the DND moon)
        // and its badge sit just past the title, so reserve their width.
        if (!isClock)
            barWidth += IslandMetrics::kCollapsedIconSize + kCollapsedGap;
        barWidth += titleWidth + 2 * pad;
        if (isClock)
            barWidth += 24;
        ++shown;
    }
    if (m_slots.secondary && m_secondarySize.width > 0) {
        barWidth += m_secondarySize.width + 2 * pad;
        ++shown;
    }
    if (m_slots.privacy) {
        barWidth += privacyWidth(*m_slots.privacy);
        ++shown;
    }
    if (!m_slots.overflow.empty()) {
        barWidth += IslandMetrics::kCollapsedHeight; // the overflow cluster
        ++shown;
    }
    // While a task runs the clock chip stays pinned at the bar's trailing edge.
    if (m_slots.primary && m_slots.primary->id != "clock" && !m_clockText.empty())
        barWidth += kClockChipGap + m_clockSize.width;
    // A media pill carries a mini visualizer beside its title: reserve its
    // width (10 px lead + 42 px wave) so the pill does not crowd the text.
    if (m_slots.primary && m_slots.primary->id == "media")
        barWidth += 52;
    if (shown > 1)
        barWidth += gap * (shown - 1);
    // The bar is capped at kMaxCollapsedWidth: when the title pushes it past
    // that, the title's visible viewport narrows to whatever room is left and
    // the remainder scrolls as a marquee (layout() uses this same viewport).
    double collapsedTitleW = titleWidth;
    if (m_slots.primary) {
        const double withoutTitle = barWidth - titleWidth;
        const double room = IslandMetrics::kMaxCollapsedWidth - withoutTitle;
        if (room < titleWidth) {
            collapsedTitleW = std::max(room, 48.0);
            barWidth = withoutTitle + collapsedTitleW;
        }
    }
    m_collapsedTitleWidth = collapsedTitleW;
    m_collapsedGeometry = IslandGeometry{std::max(barWidth, IslandMetrics::kMinCollapsedWidth),
                                         IslandMetrics::kCollapsedHeight, IslandMetrics::kCollapsedHeight / 2};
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
        // formula applies even to media activities, which the rich card gives
        // a fixed 3-column height.
        IslandActivity compact = m_activity;
        compact.compact = true;
        if (compact.category == IslandActivity::Category::Media)
            compact.category = IslandActivity::Category::LiveProgress;
        m_expandedGeometry = islandGeometryFor(compact, true, titleWidth);
    } else {
        m_expandedGeometry = islandGeometryFor(m_activity, true, titleWidth);
    }
}

void IslandView::updateGeometry(bool animate)
{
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
    // Collapsed uses the capped visible title viewport, expanded uses the
    // title slot's full width; both scroll via the same clipped marquee.
    const double collapsedTitleW = m_collapsedTitleWidth > 0 ? m_collapsedTitleWidth : titleWidth;

    // The collapsed bar: the primary pill (art + title), the secondary
    // bubble, the privacy dot and the overflow cluster, laid out left to
    // right with elastic gaps. Only the slots that exist take space.
    const double cIcon = IslandMetrics::kCollapsedIconSize;
    const double gap = m_gap ? m_gap->position() : IslandMetrics::kElasticGap;
    const bool hasClockChip = m_slots.primary && m_slots.primary->id != "clock"
                              && !m_clockText.empty() && m_clockSize.width > 0;
    const bool showClockChip = hasClockChip && m_expansion != IslandExpansion::Drawer
                              && m_expansion != IslandExpansion::IdleHub;
    ui::RectF cIconRect, cTitleRect, cSecondaryRect, cPrivacyRect, cOverflowRect, cClockRect;
    double bx = pad;
    if (m_slots.primary) {
        const bool isClock = m_slots.primary->id == "clock";
        if (isClock) {
            // The idle clock: no icon slot, the title sits at the left padding.
            cTitleRect = {bx + pad, (rect.height - titleHeight) / 2.0, collapsedTitleW, titleHeight};
            bx += pad + collapsedTitleW + pad + gap;
        } else {
            cIconRect = {bx + pad, (rect.height - cIcon) / 2.0, cIcon, cIcon};
            cTitleRect = {bx + pad + cIcon + kCollapsedGap,
                          (rect.height - titleHeight) / 2.0,
                          collapsedTitleW,
                          titleHeight};
            bx += 2 * pad + cIcon + kCollapsedGap + collapsedTitleW + gap;
            // A media pill carries a mini visualizer after its title; advance
            // past it so the secondary bubble and the privacy dot do not
            // overlap it, leaving the bar's right side properly filled.
            if (m_slots.primary->id == "media")
                bx += 52;
        }
        // The badge count label, over the amber disc paint() draws at the
        // bell's top-right; it fades out as the island expands.
        if (m_hubBadgeLabel) {
            // While Do Not Disturb is on the bell is replaced by the moon, so
            // the count label must not linger over it as a stray artifact.
            if (isClock && m_unreadCount > 0 && !m_dndActive) {
                const double bellY = (rect.height - 13) / 2.0;
                m_hubBadgeLabel->setGeometry({cTitleRect.x + cTitleRect.width + 7 + 10, bellY - 5, 14, 14});
                m_hubBadgeLabel->setVisible(true);
                m_hubBadgeLabel->setOpacity(1.0 - m_morphProgress);
            } else {
                m_hubBadgeLabel->setVisible(false);
            }
        }
    }
    // The mini visualizer: a compact waveform beside a media pill's title,
    // resting at its collapsed position (paint() fades it out as the island
    // expands into the card).
    m_miniVisRect = m_slots.primary && m_slots.primary->id == "media"
                        ? ui::RectF{cTitleRect.x + cTitleRect.width + 10, (rect.height - 14) / 2.0, 42, 14}
                        : ui::RectF{};
    if (m_slots.secondary && m_secondarySize.width > 0) {
        cSecondaryRect = {bx, (rect.height - kSubtitleHeight) / 2.0, m_secondarySize.width, kSubtitleHeight};
        bx += m_secondarySize.width + gap;
    }
    if (m_slots.privacy) {
        const double privacyW = privacyWidth(*m_slots.privacy);
        cPrivacyRect = {bx, (rect.height - kPrivacyIconSize) / 2.0, privacyW, kPrivacyIconSize};
        bx += privacyW + gap;
    }
    if (!m_slots.overflow.empty()) {
        cOverflowRect = {bx, (rect.height - IslandMetrics::kCollapsedHeight) / 2.0,
                         IslandMetrics::kCollapsedHeight, IslandMetrics::kCollapsedHeight};
    }
    if (showClockChip) {
        const double clockH = m_clockSize.height > 0 ? m_clockSize.height : 14;
        const double clockX = bx
                + (m_slots.overflow.empty() ? 0 : IslandMetrics::kCollapsedHeight)
                + kClockChipGap;
        cClockRect = {clockX, (rect.height - clockH) / 2.0, m_clockSize.width, clockH};
    }

    const bool hasSubtitle = !m_activity.subtitle.empty();
    const bool hasProgress = m_activity.kind == IslandActivity::Kind::Progress;
    const bool hasEyebrow = m_eyebrowSize.width > 0;
    const bool hud = m_activity.levelHud;
    const bool mediaCard = m_activity.category == IslandActivity::Category::Media
                           && m_expansion != IslandExpansion::Compact;

    // The expanded arrangement's rectangles, computed per layout below and
    // crossfaded in with the morph.
    ui::RectF eIconRect, eTitleRect, eEyebrowRect, eSubtitleRect, eCloseRect, eProgressRect, eElapsedRect,
        eRemainingRect, visualizerRect, eAudioRect, eClockRect;
    std::vector<ui::RectF> eActionRects;

    if (mediaCard) {
        // The 3-column card: track info & scrubber | visualizer | controls,
        // inside the padded content area. Explicit, disjoint zones — nothing
        // is drawn at a hardcoded offset that could overlap.
        const double padH = IslandMetrics::kContentPaddingH;
        const double padV = IslandMetrics::kContentPaddingV;
        const double contentW = rect.width - 2 * padH;
        const double contentH = rect.height - 2 * padV;
        const double col1W = contentW * 0.42;
        const double col2W = contentW * 0.28;
        const double col3W = contentW - col1W - col2W;
        const double col1X = padH;
        const double col2X = padH + col1W;
        const double col3X = padH + col1W + col2W;
        const double topY = padV;

        // Column 1, top row: the album art beside the eyebrow / title / artist
        // stack, vertically centred together.
        const double eIcon = IslandMetrics::kExpandedIconSize;
        const double eyebrowH = hasEyebrow ? m_eyebrowSize.height : 0;
        const double artistH = hasSubtitle ? kSubtitleHeight : 0;
        const double textStack = eyebrowH + (hasEyebrow ? 2 : 0) + titleHeight + (hasSubtitle ? 4 : 0) + artistH;
        const double topRowH = std::max(eIcon, textStack);
        eIconRect = {col1X, topY + (topRowH - eIcon) / 2.0, eIcon, eIcon};
        const double textX = col1X + eIcon + 12;
        const double textW = col1W - eIcon - 12;
        const double stackTop = topY + (topRowH - textStack) / 2.0;
        double ty = stackTop;
        eEyebrowRect = {textX, ty, textW, eyebrowH};
        ty += eyebrowH + (hasEyebrow ? 2 : 0);
        eTitleRect = {textX, ty, textW, titleHeight};
        ty += titleHeight + (hasSubtitle ? 4 : 0);
        eSubtitleRect = {textX, ty, textW, artistH};

        // Column 1, bottom row: the gradient scrubber with its timestamps —
        // elapsed left, remaining right.
        const double trackY = topY + topRowH + 14;
        eProgressRect = {col1X, trackY, col1W, IslandMetrics::kProgressHeight};
        const double tsY = trackY + IslandMetrics::kProgressHeight + 4;
        eElapsedRect = {col1X, tsY, col1W / 2.0, kSubtitleHeight};
        eRemainingRect = {col1X + col1W / 2.0, tsY, col1W / 2.0, kSubtitleHeight};

        // Column 2: the visualizer's clip zone, so the waves never bleed into
        // the text or the controls.
        visualizerRect = {col2X, topY, col2W, contentH};

        // Column 3: the controls, centred as a group (skip, play, skip).
        double controlsW = 0;
        for (size_t i = 0; i < m_actions.size(); ++i)
            if (m_actionWidths[i] > 0)
                controlsW += m_actionWidths[i] + kActionGap;
        if (controlsW > 0)
            controlsW -= kActionGap;
        double cx = col3X + (col3W - controlsW) / 2.0;
        const double cy = topY + (contentH - IslandMetrics::kMediaActionHeight) / 2.0;
        for (size_t i = 0; i < m_actions.size(); ++i) {
            if (m_actionWidths[i] > 0) {
                const double h = m_actionHeights[i];
                eActionRects.push_back({cx, cy + (IslandMetrics::kMediaActionHeight - h) / 2.0,
                                        m_actionWidths[i], h});
                cx += m_actionWidths[i] + kActionGap;
            }
        }

        // The utility audio-output icon: a small speaker below the playback
        // controls, centred in column 3, marking the audio output the card
        // controls.
        constexpr double kAudioIcon = 16;
        eAudioRect = {col3X + (col3W - kAudioIcon) / 2.0,
                      cy + IslandMetrics::kMediaActionHeight + 8,
                      kAudioIcon, kAudioIcon};

        // The close button, top-right of the card, with the clock chip to its
        // left.
        eCloseRect = {rect.width - padH - kCloseSize, topY, kCloseSize, kCloseSize};
        if (showClockChip) {
            const double clockH = m_clockSize.height > 0 ? m_clockSize.height : 14;
            eClockRect = {eCloseRect.x - kTitleCloseGap - m_clockSize.width,
                           topY + (kCloseSize - clockH) / 2.0, m_clockSize.width, clockH};
        }
    } else {
        // The row layout: title row, subtitle, progress, actions — each row
        // reserved only when the activity has it, so the card is exactly as
        // tall as its content (islandExpandedHeight).
        const double eIcon = IslandMetrics::kExpandedIconSize;
        const double eyebrowH = hasEyebrow ? m_eyebrowSize.height : 0;
        const double textStack = eyebrowH + (hasEyebrow ? 2 : 0) + titleHeight;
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
        eTitleRect = {textX, stackTop + eyebrowH + (hasEyebrow ? 2 : 0), textWidth, titleHeight};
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
    m_iconRect = lerpRect(cIconRect, eIconRect, p);
    m_art->setGeometry(m_iconRect);
    m_art->setSourceSize({m_iconRect.width, m_iconRect.height});
    m_art->setOpacity((drawer || idleHub) ? 1 - p : 1);
    m_titleClip->setGeometry(lerpRect(cTitleRect, eTitleRect, p));
    m_titleClip->setOpacity((drawer || idleHub) ? 1 - p : 1);
    // The title scrolls only when its visible slot is narrower than the text.
    // The drawer and idle hub hide the card, so the marquee rests there.
    if (drawer || idleHub) {
        if (m_marqueeActive) {
            m_marqueeActive = false;
            m_marqueeTimer.stop();
            m_marqueeOffset = 0;
            m_marqueeViewport = -1;
        }
    } else {
        updateMarquee(m_expanded ? eTitleRect.width : collapsedTitleW);
    }
    m_title->setGeometry({-m_marqueeOffset, 0, titleWidth, titleHeight});
    if (m_titleFade) {
        const bool fade = m_marqueeActive && !drawer && !idleHub && m_morphProgress < 0.5;
        m_titleFade->setVisible(fade);
        m_titleFade->setOpacity((drawer || idleHub) ? 1 - p : 1);
        m_titleFade->setGeometry(m_titleClip->geometry());
    }

    // The expanded-only content crossfades in with the morph.
    m_eyebrow->setVisible(hasEyebrow);
    m_eyebrow->setOpacity(hasEyebrow ? cardFade : 0);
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
    m_visualizerRect = mediaCard ? visualizerRect : ui::RectF{};
    m_audioRect = mediaCard ? eAudioRect : ui::RectF{};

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

    // The collapsed bar's secondary bubble, privacy dot and overflow cluster
    // fade out as the expanded card fades in.
    const double barOpacity = 1 - p;
    const bool hasSecondary = m_slots.secondary && m_secondarySize.width > 0;
    const bool hasOverflow = !m_slots.overflow.empty();
    m_secondary->setVisible(hasSecondary);
    m_secondary->setOpacity(hasSecondary ? barOpacity : 0);
    m_secondary->setGeometry(cSecondaryRect);
    m_overflow->setVisible(hasOverflow);
    m_overflow->setOpacity(hasOverflow ? barOpacity : 0);
    m_overflow->setEnabled(hasOverflow && p < 0.5);
    m_overflow->setGeometry(cOverflowRect);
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

    // The luminous border: a thin 1 px ring (the outer and inner outlines,
    // even-odd) filled with the cyan -> violet -> magenta accent gradient at
    // 35 % alpha, fading toward the panel seam so the island melts into the
    // top panel instead of sitting on it as a detached card.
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
    // The colour sweeps left-to-right while the alpha eases down toward the
    // seam, so the border is strongest at the flush top and dissolves into
    // the panel.
    const double seamFade = std::clamp(IslandMetrics::kDockPanelHeight / std::max(bounds.height, 1.0), 0.0, 1.0);
    ui::LinearGradient border;
    border.start = {0, 0};
    border.end = {bounds.width, 0};
    const ui::Color accent = islandAccent();
    border.stops = {{0.0, accent.withAlpha(0.35)},
                    {0.5, accent.withAlpha(0.35 * (1.0 - seamFade * 0.4))},
                    {1.0, accent.withAlpha(0.35 * (1.0 - seamFade * 0.7))}};
    painter.fillPath(ring, border);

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
            painter.fillRoundedRect(disc, d / 2.0, accent.withAlpha(hubFade));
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

    // The collapsed bar's secondary bubble and privacy micro-dot, drawn behind
    // their views; they fade out as the expanded card fades in.
    const double barFade = 1 - m_morphProgress;
    if (barFade > 0.05) {
        if (m_slots.secondary && m_secondarySize.width > 0) {
            const ui::RectF g = m_secondary->geometry();
            const ui::RectF bubble{g.x - 10, g.y - 5, g.width + 20, g.height + 10};
            painter.fillRoundedRect(bubble, bubble.height / 2,
                                    islandSurfaceInk(0.12 * barFade));
        }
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
                painter.drawSvg(panel::artwork("bell-symbolic", islandDark()), ui::RectF{bx, by, side, side},
                                islandText().withAlpha(0.9 * barFade));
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

    // The media visualizer: layered sine-wave ribbons clipped to column 2, so
    // they never bleed into the text or the controls. They drift while the
    // activity wants frames and sit flatter (damped) when it does not. The
    // sine fades to zero amplitude at the column's left and right edges.
    if (mediaCard && m_visualizerRect.width > 0 && bounds.height > IslandMetrics::kCollapsedHeight + 8) {
        constexpr double kPi = 3.14159265358979323846;
        const ui::RectF zone = m_visualizerRect;
        const double midY = zone.y + zone.height * 0.5;
        const double baseAmp = zone.height * (m_activity.wants_frame_callback() ? 0.30 : 0.10);
        const ui::Color accent = islandAccent();
        painter.save();
        painter.clipRoundedRect(zone, 8);
        for (int i = 0; i < 5; ++i) {
            ui::Path wave;
            const double amp = baseAmp * (1.0 - i * 0.12);
            const double freq = 1.6 + i * 0.5;
            const double phase = m_visualizerPhase * (1.0 + i * 0.25) + i * 1.1;
            constexpr int kSteps = 48;
            for (int s = 0; s <= kSteps; ++s) {
                const double t = double(s) / kSteps;
                const double x = zone.x + t * zone.width;
                const double y = midY + std::sin(t * freq * 2.0 * kPi + phase) * amp * std::sin(t * kPi);
                if (s == 0)
                    wave.moveTo(x, y);
                else
                    wave.lineTo(x, y);
            }
            painter.strokePath(wave, accent.withAlpha(0.5 - i * 0.07), 1.6);
        }
        painter.restore();
    }

    // The collapsed pill's mini visualizer: a compact pair of sine ribbons
    // beside a media pill's title, drifting while the track plays and damping
    // to a still line when it does not. It fades out as the island expands
    // into the card, where the full visualizer takes over.
    if (m_miniVisRect.width > 0 && m_morphProgress < 0.9) {
        constexpr double kPi = 3.14159265358979323846;
        const ui::RectF zone = m_miniVisRect;
        const double midY = zone.y + zone.height / 2.0;
        const double amp = zone.height * 0.36 * (1.0 - m_morphProgress)
            * (m_activity.wants_frame_callback() ? 1.0 : 0.35);
        painter.save();
        painter.clipRoundedRect(zone, 7);
        for (int i = 0; i < 2; ++i) {
            ui::Path wave;
            const double freq = 1.8 + i * 0.7;
            const double phase = m_visualizerPhase * (1.2 + i * 0.3) + i * 1.4;
            constexpr int kSteps = 24;
            for (int s = 0; s <= kSteps; ++s) {
                const double t = double(s) / kSteps;
                const double x = zone.x + t * zone.width;
                const double y = midY + std::sin(t * freq * 2.0 * kPi + phase) * amp * std::sin(t * kPi);
                if (s == 0)
                    wave.moveTo(x, y);
                else
                    wave.lineTo(x, y);
            }
            painter.strokePath(wave, islandAccent().withAlpha(i == 0 ? 0.55 : 0.36), 1.4);
        }
        painter.restore();
    }

    // The utility audio-output icon: a small speaker tinted #A0A8BE below the
    // media card's controls, marking the audio output they drive.
    if (mediaCard && m_audioRect.width > 0) {
        painter.drawSvg(audioIconFile(), m_audioRect, islandMutedText());
    }

    // The icon fallback: for media, a prominent cyan -> violet gradient
    // placeholder is always painted — the ImageView paints the cover art over
    // it when there is one, and it shows through when the art is absent or has
    // not loaded. The other activities get a tinted circle. The idle clock has
    // no art and no task indicator, so its orphaned icon layer is skipped
    // entirely — no stray disc on the pill or behind the hub.
    const bool idleClock = m_activity.id == "clock";
    const ui::Color icon = m_activity.accent ? ui::Color::rgb(*m_activity.accent) : ui::accent::blue;
    if (m_iconRect.width > 0 && !idleClock) {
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
            const ui::Color tileFill = islandDark() ? ui::Color::rgb(0x161A28u).withAlpha(0.92)
                                                     : ui::Color::rgb(0xE9ECF4u).withAlpha(0.95);
            painter.fillRoundedRect(tile, 10, tileFill);
            painter.strokeRoundedRect(tile, 10, islandSurfaceInk(0.10), 1);
            const std::string note = panel::artwork("media-cover", islandDark());
            if (!note.empty()) {
                const double side = std::min(tile.width, tile.height) * 0.58;
                const ui::RectF noteRect{tile.x + (tile.width - side) / 2.0,
                                          tile.y + (tile.height - side) / 2.0, side, side};
                painter.drawSvg(note, noteRect, islandAccent());
            }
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
    } else if (m_expanded && m_visualizerRect.width > 0 && inRect(m_visualizerRect, event.position)) {
        // The waveform is a decorative visualizer, not a scrubber: dragging
        // over it must neither seek nor collapse the card.
        return;
    } else if (m_morphProgress < 0.5 && m_slots.secondary && m_secondarySize.width > 0
               && inRect(ui::RectF{m_secondary->geometry().x - 10, m_secondary->geometry().y - 5,
                                   m_secondary->geometry().width + 20, m_secondary->geometry().height + 10},
                         event.position)) {
        // The secondary bubble's hit area is its bubble, a little past the label.
        if (onSecondaryTaken)
            onSecondaryTaken();
    } else if (m_morphProgress < 0.5 && m_slots.privacy && inRect(m_privacyRect, event.position)) {
        if (onPrivacyTaken)
            onPrivacyTaken();
    } else if (m_morphProgress < 0.5 && !m_slots.overflow.empty()
               && inRect(m_overflow->geometry(), event.position)) {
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
    if (onHoverChanged)
        onHoverChanged(isHovered());
}

} // namespace bayu::shell