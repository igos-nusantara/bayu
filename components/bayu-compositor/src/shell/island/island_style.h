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

    // Docked expansion: flat top at y = 0, shoulder fillets, rounded bottom.
    const double shoulder = std::min(shoulderRadius, std::min(width, height) / 2.0);
    const double bottom = std::min(bottomRadius, std::min(width, height) / 2.0);

    ui::Path path;
    // Top edge, flat and flush at y = 0, from the top-left shoulder.
    path.moveTo(shoulder, 0);
    path.lineTo(width - shoulder, 0);
    // Top-right shoulder: the flat top curves into the right edge.
    path.cubicTo(width - shoulder + shoulder * k, 0, width, shoulder - shoulder * k, width, shoulder);
    // Right edge, straight down to the bottom-right corner.
    path.lineTo(width, height - bottom);
    // Bottom-right corner.
    path.cubicTo(width, height - bottom + bottom * k, width - bottom + bottom * k, height, width - bottom, height);
    // Bottom edge.
    path.lineTo(bottom, height);
    // Bottom-left corner.
    path.cubicTo(bottom - bottom * k, height, 0, height - bottom + bottom * k, 0, height - bottom);
    // Left edge, straight up to the top-left shoulder.
    path.lineTo(0, shoulder);
    // Top-left shoulder.
    path.cubicTo(0, shoulder - shoulder * k, shoulder - shoulder * k, 0, shoulder, 0);
    path.close();
    return path;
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