// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_ISLAND_ISLAND_THEME_H_
#define BAYU_SHELL_ISLAND_ISLAND_THEME_H_

#include <algorithm>

#include "shell/statusbar/pitaloka.h"
#include "ui/geometry.h"
#include "ui/theme.h"

namespace bayu::shell {

// Island-local extension of Pitaloka. Global Pitaloka headers and shared
// theme tokens are never modified: every colour and radius here is derived
// from the live ui::Theme (accent, corner radius tokens) and Pitaloka's
// palette, so the docked notch stays native in light and dark themes while
// keeping its obsidian contrast over transparent panels and bright wallpapers.
// Semantic activity accent tokens (the mockup's palette), constant across
// themes so each activity category stays visually distinct on the obsidian
// notch: privacy sensors, recording, transfers, warning and error states.
inline constexpr uint32_t kPrivacyCameraColor = 0x34D399u;    // green
inline constexpr uint32_t kPrivacyMicrophoneColor = 0xF59E0Bu; // amber
inline constexpr uint32_t kRecordingColor = 0xFF5C6Du;        // coral red
inline constexpr uint32_t kDownloadColor = 0x38BDF8u;         // cyan
inline constexpr uint32_t kWarningColor = 0xF59E0Bu;          // amber
inline constexpr uint32_t kErrorColor = 0xEF4444u;            // red

struct IslandTheme
{
    // The obsidian notch surface: Pitaloka's dark card (#2C2C2E) darkened to
    // an obsidian tone, at 94% alpha so it reads solid over any wallpaper.
    ui::Color surface;
    // Pointer-hover lift: a slightly brighter surface, the Pitaloka
    // interactive cue, never an expansion.
    ui::Color surfaceHover;
    // Inner module chips (media, download, copy, clock) over the notch.
    ui::Color chip;
    ui::Color chipHover;
    // The crisp 1 px inner hairline border.
    ui::Color hairline;
    // Ink on the obsidian surface (Pitaloka's dark-theme ink tiers).
    ui::Color textPrimary;
    ui::Color textSecondary;
    ui::Color textMuted;
    // Pitaloka's live active system accent: progress arcs, play-ring, waveform.
    ui::Color accent;
    // The muted progress-ring track.
    ui::Color track;

    // Geometry derived from Pitaloka's radius tokens on the 4 px grid.
    double shoulderRadius;
    double bottomRadius;
    double outerPadding;
    double moduleGap;
    double chipHeight;
    double chipRadius;
};

inline IslandTheme islandTheme()
{
    const ui::Theme &theme = ui::Theme::current();
    IslandTheme t;
    constexpr uint32_t kPitalokaCardDark = 0x2C2C2Eu; // PITALOKA_BG_CARD_DARK
    const ui::Color cardDark = ui::Color::rgb(kPitalokaCardDark);
    t.surface = theme.darkMode ? cardDark.darker(0.56).withAlpha(0.94)
                                : ui::Color::rgb(0x111319u).withAlpha(0.94);
    t.surfaceHover = theme.darkMode ? cardDark.darker(0.44).withAlpha(0.96)
                                     : ui::Color::rgb(0x1B1E27u).withAlpha(0.96);
    t.chip = ui::Color::rgb(0xFFFFFFu).withAlpha(0.07);
    t.chipHover = ui::Color::rgb(0xFFFFFFu).withAlpha(0.10);
    t.hairline = ui::Color::rgb(0xFFFFFFu).withAlpha(0.12);
    t.textPrimary = ui::Color::rgb(0xF2F2F5u);  // PITALOKA_TEXT_PRIMARY_DARK
    t.textSecondary = ui::Color::rgb(0xC2C7D0u);
    t.textMuted = ui::Color::rgb(0x9D9DA5u);    // PITALOKA_TEXT_SECONDARY_DARK
    t.accent = theme.highlight.a > 0 ? theme.highlight : ui::accent::blue;
    t.track = ui::Color::rgb(0xFFFFFFu).withAlpha(0.16);
    // Pitaloka's card radius is 12 px and huge radius 14 px: the concave
    // shoulder sits on the 12 px token, the convex bottom is 16 px on the
    // 4 px grid.
    t.shoulderRadius = std::clamp(theme.bigRadius, 10.0, 12.0);
    t.bottomRadius = std::clamp(theme.hugeRadius + 2.0, 14.0, 16.0);
    t.outerPadding = 14.0;
    t.moduleGap = 11.0;
    t.chipHeight = 26.0;
    t.chipRadius = 13.0;
    return t;
}

} // namespace bayu::shell

#endif // BAYU_SHELL_ISLAND_ISLAND_THEME_H_
