// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_ISLAND_ISLAND_STYLE_H_
#define BAYU_SHELL_ISLAND_ISLAND_STYLE_H_

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

#include "base/region.h"
#include "shell/island/island_activity.h"
#include "ui/path.h"

namespace bayu::shell {

// The pure styling and geometry of the island, kept out of the views so a
// test can check it without a scene: the two states' metrics, the geometry
// of each state, and the ink over a fill. The rules mirror the tray
// summary card's (the compact width, the auto-contrast ink).

// The island's metrics, in logical pixels. The island docks into the top
// panel: collapsed it sits flush inside the panel as a fully round pill,
// expanded it springs down out of the panel's bottom edge as a wide, short
// card. The rules mirror the tray summary card's (the auto-contrast ink).
struct IslandMetrics
{
    // The top panel's height. The island docks into it: the collapsed pill
    // lives entirely inside it, the expanded card protrudes below it.
    static constexpr double kDockPanelHeight = 32;
    // The collapsed pill sits flush inside the panel (<= panelHeight - 4),
    // never protruding onto the windows below.
    static constexpr double kCollapsedHeight = 26;
    // The expanded media card: a wide, short, horizontal 3-column card.
    static constexpr double kExpandedWidth = 640;
    static constexpr double kExpandedHeight = 136;
    // The expanded card's corners: soft shoulders where it meets the panel,
    // large rounded bottoms. No notch — this is a desktop panel, not a notch.
    static constexpr double kExpandedShoulderRadius = 14;
    static constexpr double kExpandedBottomRadius = 24;
    // The expanded card's content padding.
    static constexpr double kContentPaddingH = 16;
    static constexpr double kContentPaddingV = 14;
    // The compact density narrows the expanded card.
    static constexpr double kCompactWidth = 300;
    // The Quick Status Drawer's width, a narrow stacked list.
    static constexpr double kDrawerWidth = 360;
    // The idle hub: the expanded calendar / notifications / quick-controls
    // card shown when no live task is running. Within the spec's 660–680 ×
    // 230–250 band; three explicit columns (32% / 38% / 30%) of the content.
    static constexpr double kIdleHubWidth = 670;
    static constexpr double kIdleHubHeight = 240;
    // The idle hub's column split (fractions of the content width) and the
    // gap between columns, with a 1 px hairline down each.
    static constexpr double kIdleHubCol1 = 0.32;
    static constexpr double kIdleHubCol2 = 0.38;
    static constexpr double kIdleHubColGap = 14;
    // The collapsed bar's elastic gap between slots, spring-driven.
    static constexpr double kElasticGap = 5;
    // The non-media row layout's padding and spacing.
    static constexpr double kPadding = 14;
    static constexpr double kCollapsedIconSize = 20;
    // The expanded card's album art is the hero: a 48 px rounded square.
    static constexpr double kExpandedIconSize = 48;
    static constexpr double kActionHeight = 26;
    // The media card's controls: the play/pause button, the skips flank it.
    static constexpr double kMediaActionHeight = 44;
    static constexpr double kMediaActionSmall = 36;
    // The scrubber track is a thin 4 px gradient bar.
    static constexpr double kProgressHeight = 4;
    static constexpr double kRowSpacing = 10;
    // The gap below the status bar, as the OSD's kTopMargin.
    static constexpr double kTopMargin = 6;
    // The collapsed pill's width bounds, whatever the title measures.
    static constexpr double kMinCollapsedWidth = 140;
    static constexpr double kMaxCollapsedWidth = 360;
};

// The island's geometry at a morph's end: the pill or the card.
struct IslandGeometry
{
    double width = 0;
    double height = 0;
    double radius = 0;
};

// The collapsed bar's slots under the Rule of 2 + Overflow. The highest
// priority activity is the primary pill, the second the detached bubble, a
// privacy indicator the micro-dot, and the rest aggregate into the overflow
// cluster (+N). Pure data, so the arbitration can be tested without a view.
struct IslandSlots
{
    const IslandActivity *primary = nullptr;   // rank 1: the pill
    const IslandActivity *secondary = nullptr; // rank 2: the bubble
    const IslandActivity *privacy = nullptr;   // rank 3: the micro-dot
    std::vector<const IslandActivity *> overflow; // rank 4+: the +N cluster

    // How many activities the bar shows in total (the overflow counts as one
    // cluster, however many it aggregates).
    int visibleCount() const
    {
        int n = 0;
        if (primary)
            ++n;
        if (secondary)
            ++n;
        if (privacy)
            ++n;
        if (!overflow.empty())
            ++n;
        return n;
    }
};

// Arbitrates a set of concurrent activities into the collapsed bar's slots,
// highest priority first. A privacy indicator (an id starting with "privacy")
// takes the micro-dot slot wherever it ranks; the rest fill the Rule of 2 +
// Overflow. Pure, so a test can check it without a view.
inline IslandSlots islandArbitrate(const std::vector<IslandActivity> &activities)
{
    IslandSlots slots;
    if (activities.empty())
        return slots;

    // The privacy indicator takes the micro-dot slot; the idle clock is only
    // the fallback pill when nothing else is running (the top bar already
    // shows the time), so it never takes the secondary bubble or overflow
    // from a real task.
    const IslandActivity *clock = nullptr;
    std::vector<const IslandActivity *> rest;
    rest.reserve(activities.size());
    for (const auto &activity : activities) {
        if (activity.id.rfind("privacy", 0) == 0) {
            if (!slots.privacy)
                slots.privacy = &activity;
        } else if (activity.id == "clock") {
            if (!clock)
                clock = &activity;
        } else {
            rest.push_back(&activity);
        }
    }
    if (rest.empty()) {
        slots.primary = clock;
        return slots;
    }

    // Highest priority first; a stable sort keeps equal priorities in arrival
    // order.
    std::stable_sort(rest.begin(), rest.end(), [](const IslandActivity *a, const IslandActivity *b) {
        return a->priority > b->priority;
    });
    slots.primary = rest[0];
    if (rest.size() > 1)
        slots.secondary = rest[1];
    for (size_t i = 2; i < rest.size(); ++i)
        slots.overflow.push_back(rest[i]);
    return slots;
}

// The expanded card's height by the activity. The media card is the fixed
// 136 px 3-column layout; the others stack the title row plus the subtitle,
// the progress track and the actions row when the activity has them. Pure,
// so a test can check it without a view.
inline double islandExpandedHeight(const IslandActivity &activity)
{
    if (activity.category == IslandActivity::Category::Media)
        return IslandMetrics::kExpandedHeight;
    double height = 2 * IslandMetrics::kPadding + IslandMetrics::kExpandedIconSize;
    if (!activity.subtitle.empty())
        height += IslandMetrics::kRowSpacing + 16;
    if (activity.kind == IslandActivity::Kind::Progress)
        height += IslandMetrics::kRowSpacing + 16;
    if (!activity.actions.empty())
        height += IslandMetrics::kRowSpacing + IslandMetrics::kActionHeight;
    return height;
}

// The scrubber's timestamps: "mm:ss" (zero-padded for tabular numerals), or
// "h:mm:ss" over an hour, from seconds. Pure, so a test can check it without
// a view.
inline std::string islandFormatTime(double seconds)
{
    const int64_t total = int64_t(std::llround(std::max(seconds, 0.0)));
    const int64_t hours = total / 3600;
    const int64_t minutes = (total % 3600) / 60;
    const int64_t secs = total % 60;
    char buffer[16];
    if (hours > 0)
        std::snprintf(buffer, sizeof buffer, "%lld:%02lld:%02lld", static_cast<long long>(hours),
                      static_cast<long long>(minutes), static_cast<long long>(secs));
    else
        std::snprintf(buffer, sizeof buffer, "%02lld:%02lld", static_cast<long long>(minutes),
                      static_cast<long long>(secs));
    return buffer;
}

// The clock activity's title as the island's clock chip: "Rab 30 Des  12:41"
// becomes "Rab 30 Des · 12:41". Pure, so a test can check it without a view.
inline std::string islandClockChipText(const std::string &clockTitle)
{
    std::string trimmed;
    trimmed.reserve(clockTitle.size());
    bool pendingSpace = false;
    for (const char c : clockTitle) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            pendingSpace = !trimmed.empty();
            continue;
        }
        if (pendingSpace)
            trimmed.push_back(' ');
        pendingSpace = false;
        trimmed.push_back(c);
    }
    if (trimmed.empty())
        return {};
    const size_t split = trimmed.rfind(' ');
    if (split == std::string::npos)
        return trimmed;
    return trimmed.substr(0, split) + " · " + trimmed.substr(split + 1);
}

// The geometry of one state: the pill when collapsed (flush inside the top
// panel, its own height, fully round, a width the title measures into), the
// card when expanded (docked out of the panel's bottom edge). Pure.
inline IslandGeometry islandGeometryFor(const IslandActivity &activity, bool expanded, double titleWidth)
{
    const double width = expanded
                ? (activity.compact ? IslandMetrics::kCompactWidth : IslandMetrics::kExpandedWidth)
                : std::clamp(titleWidth + 2 * IslandMetrics::kPadding + IslandMetrics::kCollapsedIconSize + 8,
                             IslandMetrics::kMinCollapsedWidth, IslandMetrics::kMaxCollapsedWidth);
    const double height = expanded ? islandExpandedHeight(activity) : IslandMetrics::kCollapsedHeight;
    // The morph's single radius is the card's bottom radius; the shoulders are
    // fixed in buildDockedIslandPath. Collapsed, the pill is fully round.
    const double radius = expanded ? IslandMetrics::kExpandedBottomRadius : height / 2;
    return IslandGeometry{width, height, radius};
}

// The Quick Status Drawer's geometry: a narrow panel dropping out of the top
// panel, a stacked list one row per overflow task. Pure, so a test can check
// it without a view.
inline IslandGeometry islandDrawerGeometry(const IslandSlots &slots)
{
    constexpr double kRowHeight = 32;
    const double pad = IslandMetrics::kPadding;
    const double height = std::max(2 * pad + slots.overflow.size() * kRowHeight, 80.0);
    return IslandGeometry{IslandMetrics::kDrawerWidth, height, IslandMetrics::kExpandedBottomRadius};
}

// Fits the idle hub's three columns into the width available on screen. On a
// wide display the natural widths are kept; on a narrow one the columns shrink
// proportionally so all three stay visible instead of overflowing the output.
// Pure, so a test can check it without a scene.
inline void islandFitIdleHubColumns(double availableWidth, double &col1W, double &col2W, double &col3W)
{
    if (availableWidth <= 0)
        return;
    // 12 px breathing room at each side of the screen.
    const double room = availableWidth - 24.0 - 2 * IslandMetrics::kContentPaddingH
                       - 2 * IslandMetrics::kIdleHubColGap;
    const double natural = col1W + col2W + col3W;
    if (room <= 0 || natural <= room)
        return;
    const double ratio = room / natural;
    col1W *= ratio;
    col2W *= ratio;
    col3W *= ratio;
}

// The island's docked container outline. Collapsed (height within the top
// panel) it is a fully round pill sitting flush inside the panel. Expanded it
// springs down out of the panel's bottom edge: a flat top flush at y = 0, soft
// concave shoulder fillets (shoulderRadius) where the sides meet the panel,
// and large rounded bottom corners (bottomRadius) — no notch, a clean desktop
// silhouette. Pure geometry, so a test can check its bounds without a scene.
inline ui::Path buildDockedIslandPath(double width, double height, double panelHeight, double bottomRadius,
                                      double shoulderRadius)
{
    // The cubic approximation of a quarter circle (kappa).
    constexpr double k = 0.5523;

    // Flush pill: the island sits entirely inside the top panel.
    if (height <= panelHeight + 0.5) {
        const double r = std::min(height / 2.0, width / 2.0);
        ui::Path path;
        path.addRoundedRect(ui::RectF{0, 0, width, height}, r, r);
        return path;
    }

    // Docked expansion. The top edge is flat and flush at y = 0, the sides
    // run straight down at full width (no inward shoulder bow, which read as
    // a waist at the panel line), and only the two bottom corners are rounded.
    (void)shoulderRadius;
    const double bottom = std::min(bottomRadius, std::min(width, height) / 2.0);

    ui::Path path;
    // Flat top edge, flush at y = 0, sharp corners.
    path.moveTo(0, 0);
    path.lineTo(width, 0);
    // Right edge, straight down to the bottom-right corner.
    path.lineTo(width, height - bottom);
    // Bottom-right corner.
    path.cubicTo(width, height - bottom + bottom * k, width - bottom + bottom * k, height, width - bottom, height);
    // Bottom edge.
    path.lineTo(bottom, height);
    // Bottom-left corner.
    path.cubicTo(bottom - bottom * k, height, 0, height - bottom + bottom * k, 0, height - bottom);
    // Left edge, straight up to the sharp top-left corner.
    path.lineTo(0, 0);
    path.close();
    return path;
}

// The island's pointer input region, built as one-pixel horizontal bands that
// follow the painted silhouette. Collapsed it is a fully round pill; an
// expanded docked card has square top corners and only its bottom corners
// rounded, so clicks past the curved bottom corners fall through to the
// windows below. Pure, so a test can check the bands without a scene.
inline base::Region islandInputRegion(const base::Rect &rect, double radius, bool flatTop)
{
    base::Region region;
    if (rect.width() <= 0 || rect.height() <= 0)
        return region;
    const double r = std::clamp(radius, 0.0, std::min(double(rect.width()), double(rect.height())) / 2.0);
    for (int y = 0; y < rect.height(); ++y) {
        const double centre = y + 0.5;
        double dy = 0;
        if (!flatTop && centre < r)
            dy = r - centre;
        else if (centre > rect.height() - r)
            dy = centre - (rect.height() - r);
        const double inset = dy > 0 ? r - std::sqrt(std::max(0.0, r * r - dy * dy)) : 0;
        const int left = int(std::lround(inset));
        if (rect.width() - 2 * left > 0)
            region |= base::Rect(rect.x() + left, rect.y() + y, rect.width() - 2 * left, 1);
    }
    return region;
}

// The readable ink over a solid fill: near-black on light fills, white on
// dark ones (perceived luminance, threshold 140 of 255), the tray card's
// rule.
inline uint32_t islandContrastInk(uint32_t background)
{
    const double luminance = 0.299 * double((background >> 16) & 0xFFu)
            + 0.587 * double((background >> 8) & 0xFFu)
            + 0.114 * double(background & 0xFFu);
    return luminance >= 140 ? 0x1A1A1Au : 0xFFFFFFu;
}

} // namespace bayu::shell

#endif // BAYU_SHELL_ISLAND_ISLAND_STYLE_H_