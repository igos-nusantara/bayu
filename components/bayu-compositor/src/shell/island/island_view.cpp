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

// --- IslandActionView ---

IslandActionView::IslandActionView(std::string label)
{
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
    const ui::Color fill = ui::Color::rgb(m_fill).withAlpha(m_pressed ? 0.7 : 1.0);
    if (!m_circular) {
        painter.drawRoundedRect(rect, ui::RoundedShape{rect.height / 2, 0, ui::Corners::Circular}, fill);
    } else {
        // The round media control: a soft glow under it, the circle, and a
        // luminous gradient ring like the shell's border — the play button's
        // halo is what makes it the card's centre.
        painter.drawShadow(rect, rect.width / 2, 6, ui::Color::rgb(0x9B6BFFu).withAlpha(0.30));
        painter.fillEllipse(rect, fill);
        constexpr double kRingWidth = 1.6;
        ui::Path ring;
        ring.setFillRule(ui::Path::FillRule::EvenOdd);
        ring.addEllipse(rect);
        ui::Path inner;
        inner.addEllipse(ui::RectF{rect.x + kRingWidth,
                                   rect.y + kRingWidth,
                                   rect.width - 2 * kRingWidth,
                                   rect.height - 2 * kRingWidth});
        ring.addPath(inner);
        ui::LinearGradient gradient;
        gradient.start = {rect.x, rect.y};
        gradient.end = {rect.x + rect.width, rect.y + rect.height};
        gradient.stops = {{0.0, ui::Color::rgb(0x5CE1E6u)},
                          {0.5, ui::Color::rgb(0x9B6BFFu)},
                          {1.0, ui::Color::rgb(0xE066FFu)}};
        painter.fillPath(ring, gradient);
    }
    // The icon, when set, stands in for the label's glyph — drawn over the
    // fill, at a little over half the button, so it sits clear of the ring.
    if (!m_iconFile.empty()) {
        const double side = std::min(rect.width, rect.height) * 0.56;
        painter.drawSvg(m_iconFile,
                        ui::RectF{rect.x + (rect.width - side) / 2.0,
                                  rect.y + (rect.height - side) / 2.0,
                                  side, side},
                        std::nullopt);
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
    m_eyebrow->setColor(ui::ColorRecipe(ui::Color::rgb(0x9A9A9Au)));
    m_title = addChild<ui::Label>();
    m_title->setFontSize(15);
    m_title->setWeight(700);
    m_title->setElide(ui::Label::Elide::Right);
    m_title->setColor(ui::ColorRecipe(ui::Color::rgb(0xFFFFFFu)));
    m_subtitle = addChild<ui::Label>();
    m_subtitle->setFontSize(13);
    m_subtitle->setElide(ui::Label::Elide::Right);
    m_subtitle->setColor(ui::ColorRecipe(ui::Color::rgb(0xC9C9C9u)));
    m_progress = addChild<ui::Label>();
    m_progress->setFontSize(12);
    m_progress->setTextAlignment(ui::Label::TextAlignment::Right);
    m_progress->setColor(ui::ColorRecipe(ui::Color::rgb(0xD8D8D8u)));
    m_close = addChild<IslandActionView>("×");
    m_close->onTaken = [this] {
        if (onActionTaken)
            onActionTaken("close");
    };
    for (size_t i = 0; i < IslandActivity::kMaxActions; ++i)
        m_actions.push_back(addChild<IslandActionView>());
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
    if (m_activity.kind == IslandActivity::Kind::Progress) {
        if (m_activity.category == IslandActivity::Category::Media && m_activity.length > 0) {
            // The media scrubber's timestamps: elapsed / remaining.
            char stamps[40];
            std::snprintf(stamps, sizeof stamps, "%s / −%s",
                          islandFormatTime(m_activity.position).c_str(),
                          islandFormatTime(m_activity.length - m_activity.position).c_str());
            m_progress->setText(stamps);
        } else {
            char percent[8];
            std::snprintf(percent, sizeof percent, "%d%%", int(std::lround(m_activity.progress)));
            m_progress->setText(percent);
        }
    } else {
        m_progress->setText({});
    }
    // The pills sit on the dark island, so they are light with dark ink by
    // the island's contrast rule.
    const uint32_t fill = 0xF2F2F2u;
    const bool mediaCard = m_activity.category == IslandActivity::Category::Media;
    m_close->setFill(fill);
    m_actionWidths.clear();
    m_actionHeights.clear();
    for (size_t i = 0; i < m_actions.size(); ++i) {
        if (i < m_activity.actions.size()) {
            const IslandActivity::Action &action = m_activity.actions[i];
            m_actions[i]->setLabel(action.label);
            m_actions[i]->setFill(fill);
            if (mediaCard) {
                // The media controls are round: the middle one (play/pause)
                // is the glowing centre, the skips flank it, smaller.
                const bool primary = m_activity.actions.size() == 3 && i == 1;
                m_actions[i]->setCircular(true, primary ? IslandMetrics::kMediaActionHeight : 36);
            } else {
                m_actions[i]->setCircular(false);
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
    m_collapsedGeometry = islandGeometryFor(m_activity, false, titleWidth);
    m_expandedGeometry = islandGeometryFor(m_activity, true, titleWidth);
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
    m_morph->morphTo(target);
}

void IslandView::layout()
{
    const ui::RectF rect = localRect();
    const double p = m_morphProgress;
    const double pad = IslandMetrics::kPadding;
    const double titleWidth = m_titleSize.width;
    const double titleHeight = m_titleSize.height;

    // The collapsed arrangement: icon and title, centred as one in the pill.
    const double cIcon = IslandMetrics::kCollapsedIconSize;
    const double cContentWidth = cIcon + kCollapsedGap + titleWidth;
    const double cStartX = std::max(pad, (rect.width - cContentWidth) / 2.0);
    const ui::RectF cIconRect{cStartX, (rect.height - cIcon) / 2.0, cIcon, cIcon};
    const ui::RectF cTitleRect{cStartX + cIcon + kCollapsedGap,
                               (rect.height - titleHeight) / 2.0,
                               titleWidth,
                               titleHeight};

    // The expanded arrangement: title row, subtitle, progress, actions. The
    // subtitle and progress rows are reserved only when the activity has them,
    // so the card is exactly as tall as its content (islandExpandedHeight).
    const bool hasSubtitle = !m_activity.subtitle.empty();
    const bool hasProgress = m_activity.kind == IslandActivity::Kind::Progress;
    const bool hasEyebrow = m_eyebrowSize.width > 0;
    const double eIcon = IslandMetrics::kExpandedIconSize;
    // The eyebrow stacks over the title to the right of the icon, so the row
    // is as tall as that text stack (or the icon or close button, whichever
    // is taller).
    const double eyebrowHeight = hasEyebrow ? m_eyebrowSize.height : 0;
    const double textStack = eyebrowHeight + (hasEyebrow ? 2 : 0) + titleHeight;
    const double rowHeight = std::max({eIcon, textStack, kCloseSize});
    double y = pad;
    const ui::RectF eIconRect{pad, y + (rowHeight - eIcon) / 2.0, eIcon, eIcon};
    const double textX = pad + eIcon + kIconGap;
    const double textWidth = rect.width - 2 * pad - eIcon - kIconGap - kCloseSize - kTitleCloseGap;
    const double stackTop = y + (rowHeight - textStack) / 2.0;
    const ui::RectF eEyebrowRect{textX, stackTop, textWidth, eyebrowHeight};
    const ui::RectF eTitleRect{textX, stackTop + eyebrowHeight + (hasEyebrow ? 2 : 0), textWidth, titleHeight};
    const ui::RectF eCloseRect{rect.width - pad - kCloseSize,
                                y + (rowHeight - kCloseSize) / 2.0,
                                kCloseSize,
                                kCloseSize};
    y += rowHeight + IslandMetrics::kRowSpacing;

    const ui::RectF eSubtitleRect{pad, y, rect.width - 2 * pad, kSubtitleHeight};
    if (hasSubtitle)
        y += kSubtitleHeight + IslandMetrics::kRowSpacing;

    // The media scrubber's timestamps need a wider label than a percent.
    const bool hasTimestamps = hasProgress && m_activity.category == IslandActivity::Category::Media &&
                               m_activity.length > 0;
    const double percentWidth = hasTimestamps ? 118 : kPercentWidth;
    const double trackWidth = rect.width - 2 * pad - percentWidth - kActionGap;
    const ui::RectF eProgressRect{pad,
                                  y + (kSubtitleHeight - IslandMetrics::kProgressHeight) / 2.0,
                                  trackWidth,
                                  IslandMetrics::kProgressHeight};
    const ui::RectF ePercentRect{rect.width - pad - percentWidth, y, percentWidth, kSubtitleHeight};
    if (hasProgress)
        y += kSubtitleHeight + IslandMetrics::kRowSpacing;

    std::vector<ui::RectF> eActionRects;
    const bool mediaCard = m_activity.category == IslandActivity::Category::Media;
    // The media controls sit centred as a group (skip, play, skip); the
    // other activities' pills start at the padding, left-aligned.
    double x = pad;
    if (mediaCard) {
        double total = 0;
        for (size_t i = 0; i < m_actions.size(); ++i)
            if (m_actionWidths[i] > 0)
                total += m_actionWidths[i] + kActionGap;
        x = std::max(pad, (rect.width - total + kActionGap) / 2.0);
    }
    for (size_t i = 0; i < m_actions.size(); ++i) {
        if (m_actionWidths[i] > 0) {
            const double h = mediaCard ? m_actionHeights[i] : IslandMetrics::kActionHeight;
            // The round buttons centre in the taller media actions row.
            const double yOff = mediaCard ? (IslandMetrics::kMediaActionHeight - h) / 2.0 : 0;
            eActionRects.push_back(ui::RectF{x, y + yOff, m_actionWidths[i], h});
            x += m_actionWidths[i] + kActionGap;
        }
    }

    // The icon and the title glide between the two arrangements; the album art
    // takes the icon's place, resizing with the morph.
    m_iconRect = lerpRect(cIconRect, eIconRect, p);
    m_art->setGeometry(m_iconRect);
    m_title->setGeometry(lerpRect(cTitleRect, eTitleRect, p));

    // The expanded-only content crossfades in with the morph.
    m_eyebrow->setVisible(hasEyebrow);
    m_eyebrow->setOpacity(hasEyebrow ? p : 0);
    m_eyebrow->setGeometry(eEyebrowRect);
    m_subtitle->setVisible(hasSubtitle);
    m_subtitle->setOpacity(hasSubtitle ? p : 0);
    m_subtitle->setGeometry(eSubtitleRect);

    m_progress->setVisible(hasProgress);
    m_progress->setOpacity(hasProgress ? p : 0);
    m_progress->setGeometry(ePercentRect);
    m_progressRect = hasProgress ? eProgressRect : ui::RectF{};

    m_close->setVisible(true);
    m_close->setOpacity(p);
    m_close->setEnabled(p > 0.5);
    m_close->setGeometry(eCloseRect);

    for (size_t i = 0; i < m_actions.size(); ++i) {
        const bool has = i < eActionRects.size();
        m_actions[i]->setVisible(has);
        m_actions[i]->setOpacity(has ? p : 0);
        m_actions[i]->setEnabled(has && p > 0.5);
        if (has)
            m_actions[i]->setGeometry(eActionRects[i]);
    }
}

void IslandView::paint(ui::Painter &painter)
{
    const ui::RectF bounds = localRect();

    // The glassmorphism shell: a deep translucent dark tint clipped to the
    // notch-shaped container, then a luminous gradient border along it. The
    // window's backdrop blur shows through the tint.
    const ui::Path shell = islandNotchPath(bounds.width, bounds.height, m_drawn.radius);
    painter.fillPath(shell, ui::Color::rgb(0x0E101Au).withAlpha(0.78));

    // The luminous border: a thin ring (the outer and inner outlines, even-odd)
    // filled with the cyan -> violet -> magenta accent gradient.
    constexpr double kBorderWidth = 1.2;
    ui::Path ring;
    ring.setFillRule(ui::Path::FillRule::EvenOdd);
    ring.addPath(islandNotchPath(bounds.width, bounds.height, m_drawn.radius));
    ui::Path inner = islandNotchPath(bounds.width - 2 * kBorderWidth, bounds.height - 2 * kBorderWidth,
                                     std::max(m_drawn.radius - kBorderWidth, 0.0));
    inner.translate(kBorderWidth, kBorderWidth);
    ring.addPath(inner);
    ui::LinearGradient border;
    border.start = {0, 0};
    border.end = {bounds.width, 0};
    border.stops = {{0.0, ui::Color::rgb(0x5CE1E6u).withAlpha(0.42)},
                    {0.5, ui::Color::rgb(0x9B6BFFu).withAlpha(0.42)},
                    {1.0, ui::Color::rgb(0xE066FFu).withAlpha(0.42)}};
    painter.fillPath(ring, border);

    // The media visualizer: layered sine-wave ribbons in the design's accent
    // family. They drift while the activity wants frames and sit flatter
    // (damped) when it does not, as a subtle animated backdrop behind the
    // card's content. The sine fades to nothing at the horizontal edges.
    if (m_activity.category == IslandActivity::Category::Media &&
        bounds.height > IslandMetrics::kCollapsedHeight + 8) {
        constexpr double kPi = 3.14159265358979323846;
        const double midY = bounds.y + bounds.height * 0.5;
        // Kept subtle — a low-amplitude, low-alpha backdrop — so the waves
        // read as texture behind the content rather than crossing the text.
        const double baseAmp = bounds.height * (m_activity.wants_frame_callback() ? 0.13 : 0.05);
        const uint32_t ribbonColors[] = {0x5CE1E6u, 0x4AA8FAu, 0x9B6BFFu, 0xE066FFu};
        for (int i = 0; i < 4; ++i) {
            ui::Path wave;
            const double amp = baseAmp * (1.0 - i * 0.16);
            const double freq = 1.6 + i * 0.6;
            const double phase = m_visualizerPhase * (1.0 + i * 0.25) + i * 1.1;
            constexpr int kSteps = 48;
            for (int s = 0; s <= kSteps; ++s) {
                const double t = double(s) / kSteps;
                const double x = bounds.x + t * bounds.width;
                const double y = midY + std::sin(t * freq * 2.0 * kPi + phase) * amp * std::sin(t * kPi);
                if (s == 0)
                    wave.moveTo(x, y);
                else
                    wave.lineTo(x, y);
            }
            painter.strokePath(wave, ui::Color::rgb(ribbonColors[i]).withAlpha(0.22), 1.4);
        }
    }

    // The equalizer: four bars beside the eyebrow, dancing while the music
    // plays and resting low when it does not. They fade in with the morph.
    if (m_activity.category == IslandActivity::Category::Media &&
        bounds.height > IslandMetrics::kCollapsedHeight + 8 && m_morphProgress > 0.05) {
        const double eqX = m_iconRect.x + m_iconRect.width + kIconGap + m_eyebrowSize.width + 10;
        const double eqMidY = m_iconRect.y + m_iconRect.height / 2.0;
        constexpr double kBarWidth = 3;
        constexpr double kBarGap = 2.5;
        constexpr double kMaxBarHeight = 14;
        const double lively = m_activity.wants_frame_callback() ? 1.0 : 0.25;
        const uint32_t barColors[] = {0x5CE1E6u, 0x4AA8FAu, 0x9B6BFFu, 0xE066FFu};
        painter.save();
        painter.multiplyOpacity(m_morphProgress);
        for (int i = 0; i < 4; ++i) {
            const double wobble = 0.5 + 0.5 * std::sin(m_visualizerPhase * (2.2 + i * 0.7) + i * 1.7);
            const double h = std::max(kMaxBarHeight * (0.3 + 0.7 * wobble) * lively, 2.0);
            painter.fillRoundedRect(ui::RectF{eqX + i * (kBarWidth + kBarGap), eqMidY - h / 2.0, kBarWidth, h},
                                    1.5,
                                    ui::Color::rgb(barColors[i]));
        }
        painter.restore();
    }

    // The icon: the activity's accent, or the theme's blue. It pops over the
    // dark island. When the album art resolved to a local file, the ImageView
    // takes this place and the tinted circle is not drawn.
    const ui::Color icon = m_activity.accent ? ui::Color::rgb(*m_activity.accent) : ui::accent::blue;
    if (m_iconRect.width > 0 && m_art->source().empty())
        painter.fillEllipse(m_iconRect, icon);

    // The progress track and its fill, when the card is open on a progress;
    // they fade in with the morph.
    if (m_activity.kind == IslandActivity::Kind::Progress && m_progressRect.width > 0 && m_morphProgress > 0.05) {
        painter.save();
        painter.multiplyOpacity(m_morphProgress);
        const ui::RoundedShape pill{IslandMetrics::kProgressHeight / 2, 0, ui::Corners::Circular};
        // The track is light over the dark island.
        const ui::Color track = ui::Color::rgb(0xFFFFFF).withAlpha(0.25);
        painter.drawRoundedRect(m_progressRect, pill, track);
        const double fill = std::clamp(m_activity.progress / 100.0, 0.0, 1.0);
        const ui::RectF fillRect{m_progressRect.x,
                                 m_progressRect.y,
                                 m_progressRect.width * fill,
                                 m_progressRect.height};
        painter.drawRoundedRect(fillRect, pill, icon);
        painter.restore();
    }
}

void IslandView::pointerPress(const ui::PointerEvent &event)
{
    // A press on the scrubber seeks instead of toggling the card.
    if (onScrubber(event)) {
        m_seeking = true;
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