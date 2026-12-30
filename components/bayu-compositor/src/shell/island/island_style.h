// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_ISLAND_ISLAND_STYLE_H_
#define BAYU_SHELL_ISLAND_ISLAND_STYLE_H_

#include <algorithm>
#include <cstdint>

#include "shell/island/island_activity.h"

namespace bayu::shell {

// The pure styling and geometry of the island, kept out of the views so a
// test can check it without a scene: the two states' metrics, the geometry
// of each state, and the ink over a fill. The rules mirror the tray
// summary card's (the compact width, the auto-contrast ink).

// The island's metrics, in logical pixels. The collapsed pill is fully
// round at its own height; the expanded card matches the tray summary
// card's widths.
struct IslandMetrics
{
    static constexpr double kCollapsedHeight = 36;
    static constexpr double kExpandedRadius = 14;
    static constexpr double kComfortableWidth = 360;
    static constexpr double kCompactWidth = 300;
    static constexpr double kPadding = 14;
    static constexpr double kCollapsedIconSize = 20;
    // The expanded card's icon / album art is the hero of the card, so it is
    // generous: a rounded square of cover art for media, a tinted circle otherwise.
    static constexpr double kExpandedIconSize = 44;
    static constexpr double kActionHeight = 26;
    static constexpr double kProgressHeight = 6;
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

// The expanded card's height by the activity: the title row, plus the
// subtitle, the progress track and the actions row when the activity has
// them. Pure, so a test can check it without a view.
inline double islandExpandedHeight(const IslandActivity &activity)
{
    double height = 2 * IslandMetrics::kPadding + IslandMetrics::kExpandedIconSize;
    if (!activity.subtitle.empty())
        height += IslandMetrics::kRowSpacing + 16;
    if (activity.kind == IslandActivity::Kind::Progress)
        height += IslandMetrics::kRowSpacing + 16;
    if (!activity.actions.empty())
        height += IslandMetrics::kRowSpacing + IslandMetrics::kActionHeight;
    return height;
}

// The geometry of one state: the pill when collapsed (its own height,
// fully round, a width the title measures into), the card when expanded.
inline IslandGeometry islandGeometryFor(const IslandActivity &activity, bool expanded, double titleWidth)
{
    const double width = expanded
                ? (activity.compact ? IslandMetrics::kCompactWidth : IslandMetrics::kComfortableWidth)
                : std::clamp(titleWidth + 2 * IslandMetrics::kPadding + IslandMetrics::kCollapsedIconSize + 8,
                             IslandMetrics::kMinCollapsedWidth, IslandMetrics::kMaxCollapsedWidth);
    const double height = expanded ? islandExpandedHeight(activity) : IslandMetrics::kCollapsedHeight;
    const double radius = expanded ? IslandMetrics::kExpandedRadius : height / 2;
    return IslandGeometry{width, height, radius};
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