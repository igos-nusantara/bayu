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

// The island's metrics, in logical pixels. The collapsed pill is fully
// round at its own height; the expanded card matches the tray summary
// card's widths.
struct IslandMetrics
{
    static constexpr double kCollapsedHeight = 36;
    // The expanded card's corner radius, in the 18–28 px notch band.
    static constexpr double kExpandedRadius = 22;
    static constexpr double kComfortableWidth = 360;
    static constexpr double kCompactWidth = 300;
    static constexpr double kPadding = 14;
    static constexpr double kCollapsedIconSize = 20;
    // The expanded card's icon / album art is the hero of the card, so it is
    // generous: a rounded square of cover art for media, a tinted circle otherwise.
    static constexpr double kExpandedIconSize = 44;
    static constexpr double kActionHeight = 26;
    // The media card's controls are round buttons: the play/pause one is the
    // glowing 44 px centre, the skips flank it. The actions row reserves it.
    static constexpr double kMediaActionHeight = 44;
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
        height += IslandMetrics::kRowSpacing
                  + (activity.category == IslandActivity::Category::Media ? IslandMetrics::kMediaActionHeight
                                                                          : IslandMetrics::kActionHeight);
    return height;
}

// The scrubber's timestamps: "m:ss", or "h:mm:ss" over an hour, from seconds.
// Pure, so a test can check it without a view.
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
        std::snprintf(buffer, sizeof buffer, "%lld:%02lld", static_cast<long long>(minutes),
                      static_cast<long long>(secs));
    return buffer;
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

// The island's container outline: a rounded rect whose top edge carries a
// smooth concave inverted-U cutout — the notch — at its centre, built from
// cubic bezier fillets. Pure geometry, so a test can check its bounds without
// a scene. `radius` rounds the four corners; the cutout dips into the shape.
inline ui::Path islandNotchPath(double width, double height, double radius)
{
    // The cubic approximation of a quarter circle (kappa).
    constexpr double k = 0.5523;
    const double r = std::min(radius, std::min(width, height) / 2.0);
    const double cx = width / 2.0;
    // The notch: its half-width and how deep it dips, bounded by the shape.
    const double notchHalf = std::clamp(width * 0.17, 36.0, 96.0);
    const double notchDepth = std::min(height * 0.32, r * 0.9);

    ui::Path path;
    path.moveTo(r, 0);
    // Top edge to the notch's left shoulder.
    path.lineTo(cx - notchHalf, 0);
    // The concave cutout: dip down and back up through smooth cubic fillets.
    path.cubicTo(cx - notchHalf * 0.45, 0, cx - notchHalf * 0.45, notchDepth, cx, notchDepth);
    path.cubicTo(cx + notchHalf * 0.45, notchDepth, cx + notchHalf * 0.45, 0, cx + notchHalf, 0);
    // Top edge to the top-right corner.
    path.lineTo(width - r, 0);
    // Top-right corner.
    path.cubicTo(width - r + r * k, 0, width, r - r * k, width, r);
    // Right edge.
    path.lineTo(width, height - r);
    // Bottom-right corner.
    path.cubicTo(width, height - r + r * k, width - r + r * k, height, width - r, height);
    // Bottom edge.
    path.lineTo(r, height);
    // Bottom-left corner.
    path.cubicTo(r - r * k, height, 0, height - r + r * k, 0, height - r);
    // Left edge.
    path.lineTo(0, r);
    // Top-left corner.
    path.cubicTo(0, r - r * k, r - r * k, 0, r, 0);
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