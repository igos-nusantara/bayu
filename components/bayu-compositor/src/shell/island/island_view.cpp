// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/island/island_view.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "base/i18n.h"
#include "base/url.h"
#include "shell/controlcenter/panel_style.h"
#include "ui/image_view.h"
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
// The collapsed pill's gap between the icon and the title.
constexpr double kCollapsedGap = 8;
// The close button's side and the title's right gap to it.
constexpr double kCloseSize = 26;
constexpr double kTitleCloseGap = 8;
// The subtitle line's height and the percent label's width.
constexpr double kSubtitleHeight = 16;
constexpr double kPercentWidth = 44;
// The entrance/exit scale: 0.85 at presence 0, 1 at presence 1.
constexpr double kPresenceScaleMin = 0.85;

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
const std::string &audioIconFile()
{
    static const std::string file = panel::artwork("audio-volume-high-symbolic", false);
    return file;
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

ui::SizeF IslandActionView::sizeHint() const
{
    if (m_circular)
        return {m_diameter, m_diameter};
    const ui::SizeF label = m_label->preferredSize();
    return {label.width + 2 * kActionPadding, IslandMetrics::kActionHeight};
}

void IslandActionView::layout()
{
    m_label->setGeometry(localRect());
}

void IslandActionView::paint(ui::Painter &painter)
{
    const ui::RectF rect = localRect();
    if (!m_circular) {
        // The label-sized pill: a solid fill, the label's ink over it by the
        // island's contrast rule.
        const ui::Color fill = ui::Color::rgb(m_fill).withAlpha(m_pressed ? 0.7 : 1.0);
        painter.drawRoundedRect(rect, ui::RoundedShape{rect.height / 2, 0, ui::Corners::Circular}, fill);
        if (!m_iconFile.empty()) {
            const double side = std::min(rect.width, rect.height) * 0.56;
            painter.drawSvg(m_iconFile,
                            ui::RectF{rect.x + (rect.width - side) / 2.0,
                                      rect.y + (rect.height - side) / 2.0,
                                      side, side},
                            ui::Color::rgb(islandContrastInk(m_fill)));
        }
        return;
    }

    // The round media control, dark glass.
    if (m_primary) {
        // Play/pause: a dark translucent disc with a 2 px luminous gradient
        // ring (cyan -> violet -> magenta), the card's centrepiece.
        painter.fillEllipse(rect, ui::Color::rgb(0x141826u).withAlpha(m_pressed ? 0.7 : 0.85));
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
        gradient.stops = {{0.0, ui::Color::rgb(0x5CE1E6u)},
                          {0.5, ui::Color::rgb(0x9B6BFFu)},
                          {1.0, ui::Color::rgb(0xE066FFu)}};
        painter.fillPath(ring, gradient);
    } else if (m_pressed || isHovered()) {
        // Skip: transparent, with a subtle white disc on hover or press.
        painter.fillEllipse(rect, ui::Color::rgb(0xFFFFFFu).withAlpha(m_pressed ? 0.14 : 0.08));
    }
    // The icon, white over the dark glass, at half the button so it sits clear
    // of the ring.
    if (!m_iconFile.empty()) {
        const double side = std::min(rect.width, rect.height) * 0.5;
        painter.drawSvg(m_iconFile,
                        ui::RectF{rect.x + (rect.width - side) / 2.0,
                                  rect.y + (rect.height - side) / 2.0,
                                  side, side},
                        ui::Color::rgb(0xFFFFFFu));
    }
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
    m_eyebrow->setFontSize(10);
    m_eyebrow->setWeight(600);
    m_eyebrow->setElide(ui::Label::Elide::Right);
    m_eyebrow->setColor(ui::ColorRecipe(ui::Color::rgb(0x8E95A8u)));
    m_title = addChild<ui::Label>();
    m_title->setFontSize(15);
    m_title->setWeight(700);
    m_title->setElide(ui::Label::Elide::Right);
    m_title->setColor(ui::ColorRecipe(ui::Color::rgb(0xFFFFFFu)));
    m_subtitle = addChild<ui::Label>();
    m_subtitle->setFontSize(12);
    m_subtitle->setElide(ui::Label::Elide::Right);
    m_subtitle->setColor(ui::ColorRecipe(ui::Color::rgb(0xA0A8BEu)));
    m_progress = addChild<ui::Label>();
    m_progress->setFontSize(11);
    m_progress->setTextAlignment(ui::Label::TextAlignment::Right);
    m_progress->setColor(ui::ColorRecipe(ui::Color::rgb(0xD8D8D8u)));
    // The scrubber's remaining-time timestamp, right of the elapsed one.
    m_progressRemaining = addChild<ui::Label>();
    m_progressRemaining->setFontSize(11);
    m_progressRemaining->setTextAlignment(ui::Label::TextAlignment::Right);
    m_progressRemaining->setColor(ui::ColorRecipe(ui::Color::rgb(0xA0A8BEu)));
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
    m_secondary->setFontSize(12);
    m_secondary->setWeight(600);
    m_secondary->setTextAlignment(ui::Label::TextAlignment::Center);
    m_secondary->setVerticallyCentered(true);
    m_secondary->setElide(ui::Label::Elide::Right);
    m_secondary->setColor(ui::ColorRecipe(ui::Color::rgb(0xFFFFFFu)));
    m_overflow = addChild<IslandActionView>();
    m_overflow->setCircular(true, IslandMetrics::kCollapsedHeight);
    m_overflow->setPrimary(true);
    m_overflow->setFill(0x141826u);
    m_overflow->onTaken = [this] {
        if (onOverflowTaken)
            onOverflowTaken();
    };
    // The Quick Status Drawer's rows: one label per overflow task.
    for (int i = 0; i < 6; ++i) {
        ui::Label *row = addChild<ui::Label>();
        row->setFontSize(12);
        row->setElide(ui::Label::Elide::Right);
        row->setColor(ui::ColorRecipe(ui::Color::rgb(0xE8E8E8u)));
        row->setVisible(false);
        m_drawerRows.push_back(row);
    }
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

void IslandView::setExpanded(bool expanded, bool animate)
{
    if (expanded == m_expanded)
        return;
    m_expanded = expanded;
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
    // The media controls are dark glass; the other activities' pills are
    // light with dark ink by the island's contrast rule.
    const uint32_t fill = mediaCard ? 0x141826u : 0xF2F2F2u;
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
                                        : panel::artwork(action.icon, false));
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
    // The media visualizer pulses while the activity wants continuous frames
    // (an animated visualizer or equalizer); otherwise it stays idle.
    if (m_activity.wants_frame_callback() && window()) {
        if (!m_pulse)
            m_pulse = std::make_unique<IslandPulse>(window());
        m_pulse->onPulse = [this](double dt) {
            m_visualizerPhase += dt;
            requestPaint();
        };
        m_pulse->start();
    } else if (m_pulse) {
        m_pulse->stop();
    }
    requestPaint();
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
        barWidth += IslandMetrics::kCollapsedIconSize + kCollapsedGap + titleWidth + 2 * pad;
        ++shown;
    }
    if (m_slots.secondary && m_secondarySize.width > 0) {
        barWidth += m_secondarySize.width + 2 * pad;
        ++shown;
    }
    if (m_slots.privacy) {
        barWidth += 8; // the privacy micro-dot
        ++shown;
    }
    if (!m_slots.overflow.empty()) {
        barWidth += IslandMetrics::kCollapsedHeight; // the overflow cluster
        ++shown;
    }
    if (shown > 1)
        barWidth += gap * (shown - 1);
    m_collapsedGeometry = IslandGeometry{std::max(barWidth, IslandMetrics::kMinCollapsedWidth),
                                         IslandMetrics::kCollapsedHeight, IslandMetrics::kCollapsedHeight / 2};
    // Expanded: the focused card, or the Quick Status Drawer.
    if (m_expansion == IslandExpansion::Drawer) {
        m_expandedGeometry = islandDrawerGeometry(m_slots);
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

    // The collapsed bar: the primary pill (art + title), the secondary
    // bubble, the privacy dot and the overflow cluster, laid out left to
    // right with elastic gaps. Only the slots that exist take space.
    const double cIcon = IslandMetrics::kCollapsedIconSize;
    const double gap = m_gap ? m_gap->position() : IslandMetrics::kElasticGap;
    ui::RectF cIconRect, cTitleRect, cSecondaryRect, cPrivacyRect, cOverflowRect;
    double bx = pad;
    if (m_slots.primary) {
        cIconRect = {bx + pad, (rect.height - cIcon) / 2.0, cIcon, cIcon};
        cTitleRect = {bx + pad + cIcon + kCollapsedGap,
                      (rect.height - titleHeight) / 2.0,
                      titleWidth,
                      titleHeight};
        bx += 2 * pad + cIcon + kCollapsedGap + titleWidth + gap;
    }
    if (m_slots.secondary && m_secondarySize.width > 0) {
        cSecondaryRect = {bx, (rect.height - kSubtitleHeight) / 2.0, m_secondarySize.width, kSubtitleHeight};
        bx += m_secondarySize.width + gap;
    }
    if (m_slots.privacy) {
        cPrivacyRect = {bx, (rect.height - 6) / 2.0, 6, 6};
        bx += 6 + gap;
    }
    if (!m_slots.overflow.empty()) {
        cOverflowRect = {bx, (rect.height - IslandMetrics::kCollapsedHeight) / 2.0,
                         IslandMetrics::kCollapsedHeight, IslandMetrics::kCollapsedHeight};
    }

    const bool hasSubtitle = !m_activity.subtitle.empty();
    const bool hasProgress = m_activity.kind == IslandActivity::Kind::Progress;
    const bool hasEyebrow = m_eyebrowSize.width > 0;
    const bool mediaCard = m_activity.category == IslandActivity::Category::Media
                           && m_expansion != IslandExpansion::Compact;

    // The expanded arrangement's rectangles, computed per layout below and
    // crossfaded in with the morph.
    ui::RectF eIconRect, eTitleRect, eEyebrowRect, eSubtitleRect, eCloseRect, eProgressRect, eElapsedRect,
        eRemainingRect, visualizerRect, eAudioRect;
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

        // The close button, top-right of the card.
        eCloseRect = {rect.width - padH - kCloseSize, topY, kCloseSize, kCloseSize};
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
        const double textWidth = rect.width - 2 * pad - eIcon - kIconGap - kCloseSize - kTitleCloseGap;
        const double stackTop = y + (rowHeight - textStack) / 2.0;
        eEyebrowRect = {textX, stackTop, textWidth, eyebrowH};
        eTitleRect = {textX, stackTop + eyebrowH + (hasEyebrow ? 2 : 0), textWidth, titleHeight};
        eCloseRect = {rect.width - pad - kCloseSize, y + (rowHeight - kCloseSize) / 2.0, kCloseSize, kCloseSize};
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
    const double cardFade = drawer ? 0 : p;
    m_iconRect = lerpRect(cIconRect, eIconRect, p);
    m_art->setGeometry(m_iconRect);
    m_art->setSourceSize({m_iconRect.width, m_iconRect.height});
    m_art->setOpacity(drawer ? 1 - p : 1);
    m_title->setGeometry(lerpRect(cTitleRect, eTitleRect, p));
    m_title->setOpacity(drawer ? 1 - p : 1);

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

    m_close->setVisible(true);
    m_close->setOpacity(cardFade);
    m_close->setEnabled(!drawer && p > 0.5);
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
    painter.fillPath(shell, ui::Color::rgb(0x0E101Au).withAlpha(0.82));

    // The luminous border: a thin 1 px ring (the outer and inner outlines,
    // even-odd) filled with the cyan -> violet -> magenta accent gradient.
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
    ui::LinearGradient border;
    border.start = {0, 0};
    border.end = {bounds.width, 0};
    border.stops = {{0.0, ui::Color::rgb(0x5CE1E6u).withAlpha(0.40)},
                    {0.5, ui::Color::rgb(0x9B6BFFu).withAlpha(0.40)},
                    {1.0, ui::Color::rgb(0xE066FFu).withAlpha(0.40)}};
    painter.fillPath(ring, border);

    // The collapsed bar's secondary bubble and privacy micro-dot, drawn behind
    // their views; they fade out as the expanded card fades in.
    const double barFade = 1 - m_morphProgress;
    if (barFade > 0.05) {
        if (m_slots.secondary && m_secondarySize.width > 0) {
            const ui::RectF g = m_secondary->geometry();
            const ui::RectF bubble{g.x - 10, g.y - 5, g.width + 20, g.height + 10};
            painter.fillRoundedRect(bubble, bubble.height / 2,
                                    ui::Color::rgb(0xFFFFFFu).withAlpha(0.12 * barFade));
        }
        if (m_slots.privacy && m_privacyRect.width > 0) {
            const ui::Color dot = ui::Color::rgb(0x4ADE80u); // green: mic/camera
            painter.drawShadow(m_privacyRect, m_privacyRect.width / 2, 4, dot.withAlpha(0.45 * barFade));
            painter.fillEllipse(m_privacyRect, dot.withAlpha(0.95 * barFade));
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
        const uint32_t ribbonColors[] = {0x5CE1E6u, 0x4AA8FAu, 0x9B6BFFu, 0xE066FFu, 0xB86BFFu};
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
            painter.strokePath(wave, ui::Color::rgb(ribbonColors[i]).withAlpha(0.5), 1.6);
        }
        painter.restore();
    }

    // The utility audio-output icon: a small speaker tinted #A0A8BE below the
    // media card's controls, marking the audio output they drive.
    if (mediaCard && m_audioRect.width > 0) {
        painter.drawSvg(audioIconFile(), m_audioRect, ui::Color::rgb(0xA0A8BEu));
    }

    // The icon fallback: for media, a prominent cyan -> violet gradient
    // placeholder is always painted — the ImageView paints the cover art over
    // it when there is one, and it shows through when the art is absent or has
    // not loaded. The other activities get a tinted circle.
    const ui::Color icon = m_activity.accent ? ui::Color::rgb(*m_activity.accent) : ui::accent::blue;
    if (m_iconRect.width > 0) {
        if (mediaCard) {
            ui::LinearGradient grad;
            grad.start = {m_iconRect.x, m_iconRect.y};
            grad.end = {m_iconRect.x + m_iconRect.width, m_iconRect.y + m_iconRect.height};
            grad.stops = {{0.0, ui::Color::rgb(0x5CE1E6u)}, {1.0, ui::Color::rgb(0x9B6BFFu)}};
            painter.fillRoundedRect(m_iconRect, 10, grad);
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
        // The track is light over the dark island.
        const ui::Color track = ui::Color::rgb(0xFFFFFF).withAlpha(0.18);
        painter.drawRoundedRect(m_progressRect, ui::RoundedShape{r, 0, ui::Corners::Circular}, track);
        const double fill = std::clamp(m_activity.progress / 100.0, 0.0, 1.0);
        const ui::RectF fillRect{m_progressRect.x, m_progressRect.y, m_progressRect.width * fill,
                                 m_progressRect.height};
        if (mediaCard) {
            ui::LinearGradient grad;
            grad.start = {m_progressRect.x, 0};
            grad.end = {m_progressRect.x + m_progressRect.width, 0};
            grad.stops = {{0.0, ui::Color::rgb(0x5CE1E6u)}, {1.0, ui::Color::rgb(0xB86BFFu)}};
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
    } else if (m_morphProgress < 0.5 && m_slots.secondary && m_secondarySize.width > 0) {
        // The secondary bubble's hit area is its bubble, a little past the label.
        const ui::RectF g = m_secondary->geometry();
        if (inRect(ui::RectF{g.x - 10, g.y - 5, g.width + 20, g.height + 10}, event.position)) {
            if (onSecondaryTaken)
                onSecondaryTaken();
            return;
        }
        if (onPressed)
            onPressed();
    } else if (m_morphProgress < 0.5 && !m_slots.overflow.empty()
               && inRect(m_overflow->geometry(), event.position)) {
        if (onOverflowTaken)
            onOverflowTaken();
    } else if (onPressed) {
        onPressed();
    }
    seekAt(event);
}

void IslandView::pointerRelease(const ui::PointerEvent &event)
{
    if (m_seeking) {
        seekAt(event);
        m_seeking = false;
    }
}

void IslandView::pointerMove(const ui::PointerEvent &event)
{
    // Scrubbing: the seek follows the pointer while the press is down.
    if (m_seeking)
        seekAt(event);
}

bool IslandView::onScrubber(const ui::PointerEvent &event) const
{
    // A generous band around the thin track, so a near miss still seeks;
    // only while the card is actually open on a media scrubber.
    return m_activity.category == IslandActivity::Category::Media && m_activity.length > 0 &&
           m_progressRect.width > 0 && m_morphProgress >= 0.5 &&
           event.position.y >= m_progressRect.y - 12 && event.position.y <= m_progressRect.y + m_progressRect.height + 12;
}

void IslandView::seekAt(const ui::PointerEvent &event)
{
    if (!onScrubber(event))
        return;
    const double fraction = std::clamp((event.position.x - m_progressRect.x) / m_progressRect.width, 0.0, 1.0);
    if (onSeek)
        onSeek(fraction);
}

void IslandView::hoverChanged()
{
    if (onHoverChanged)
        onHoverChanged(isHovered());
}

} // namespace bayu::shell