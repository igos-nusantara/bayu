// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_ISLAND_ISLAND_STYLE_H_
#define BAYU_SHELL_ISLAND_ISLAND_STYLE_H_

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "base/region.h"
#include "shell/island/island_activity.h"
#include "ui/path.h"

namespace bayu::shell {

// A click outside the expanded island activates another window (or the
// desktop) and drops the island's focus; the level HUD has its own timer.
inline bool islandDismissesOnFocusLoss(bool expanded, bool levelHudActive, bool active)
{
    return expanded && !levelHudActive && !active;
}

// IslandView's layout/paint metrics shared by island_view.cpp,
// island_view_layout.cpp and island_view_paint.cpp.
inline constexpr double kIconGap = 10;
inline constexpr double kClockChipGap = 10;
inline constexpr double kCollapsedGap = 8;
inline constexpr double kCloseSize = 26;
inline constexpr double kTitleCloseGap = 8;
inline constexpr double kSubtitleHeight = 16;
inline constexpr double kPercentWidth = 44;
inline constexpr double kPrivacyIconSize = 14;
inline constexpr double kPrivacyIconGap = 2;
inline constexpr double kPresenceScaleMin = 0.85;
inline constexpr double kBarChipPadH = 8;
inline constexpr double kBarIconGap = 6;
inline constexpr double kBarTitleWaveGap = 6;
inline constexpr double kBarPercentGap = 5;
// The wide media chip (density.1) insets less than a task chip; beside one
// other task (density.2) it takes the smaller album art and shorter title.
inline constexpr double kBarMediaChipPadH = 4;
inline constexpr double kBarCompactArt = 18;
inline constexpr double kBarCompactTitleMax = 86;
inline constexpr double kBarCompactWaveWidth = 16;
// The vertical divider between the wide media chip and the next module.
inline constexpr double kBarDividerHeight = 14;
// The Hub Grid pill at the collapsed bar's right end: 24 px, 4 squares of 3.
inline constexpr double kHubGridSize = 24;
inline constexpr double kHubGridCell = 3;
// The privacy micro-bubble: 10 px inset per side, 7 px semantic dots.
inline constexpr double kPrivacyBubblePad = 10;
inline constexpr double kPrivacyDotSize = 7;
inline constexpr double kPrivacyDotGap = 5;
inline constexpr double kClockChipPadH = 10;
// The idle pill's date · time gaps (the same value either side of the dot).
inline constexpr double kIdleClockGap = 6;
// Overflow Drawer rows and the privacy card's sensor rows. The drawer
// follows focused_cards_drawer.json#overflow_drawer: inner-body padding
// 13/15 (inside the 12 px shoulder), 8 px gaps, a 20 px header, 40 px rows
// (10 px radius, 0/10 padding) and 20 px tiny close buttons.
inline constexpr double kDrawerRowHeight = 40;
inline constexpr double kDrawerRowGap = 8;
inline constexpr double kDrawerRowRadius = 10;
inline constexpr double kDrawerPadH = 15;
inline constexpr double kDrawerPadV = 13;
inline constexpr double kDrawerHeaderHeight = 20;
inline constexpr double kDrawerEmptyHeight = 39;
inline constexpr double kDrawerRowPadH = 10;
inline constexpr double kDrawerDotSize = 8;
inline constexpr double kDrawerRowLeftGap = 9;
inline constexpr double kDrawerClose = 20;
inline constexpr double kDrawerTitleSize = 10.5;
inline constexpr double kDrawerSubtitleSize = 10.5;
inline constexpr double kDrawerRadius = 18;
inline constexpr double kPrivacyCardRowHeight = 46;

// The OSD HUD (focused_cards_drawer.json#osd_hud): a single 37 px row inside
// the 12 px shoulder inset — 14 px mode icon, 11 px gap, 5 px track, 11 px
// gap, 34 px right-aligned tabular percentage, 13 px inner body padding.
inline constexpr double kOsdHudWidth = 280;
inline constexpr double kOsdHudHeight = 37;
inline constexpr double kOsdHudPadH = 13;
inline constexpr double kOsdHudGap = 11;
inline constexpr double kOsdHudIcon = 14;
inline constexpr double kOsdHudTrackHeight = 5;
inline constexpr double kOsdHudPctWidth = 34;
inline constexpr double kOsdHudRadius = 16;
inline constexpr double kOsdHudPctSize = 12;
inline constexpr uint32_t kOsdNightColor = 0xF59E0Bu; // tokNight

// Which level HUD a HUD activity is. The service passes the icon file; the
// snapshot/test activities may only carry the title, so both name the mode.
inline bool islandLevelHudIsMicrophone(const IslandActivity &activity)
{
    if (!activity.levelHud)
        return false;
    if (activity.icon.find("microphone") != std::string::npos)
        return true;
    std::string title = activity.title;
    for (char &c : title)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return title.find("microphon") != std::string::npos
        || title.find("mikrofon") != std::string::npos;
}

inline bool islandLevelHudIsKeyboard(const IslandActivity &activity)
{
    if (!activity.levelHud)
        return false;
    if (activity.icon.find("keyboard") != std::string::npos)
        return true;
    std::string title = activity.title;
    for (char &c : title)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return title.find("keyboard") != std::string::npos
        || title.find("backlight") != std::string::npos;
}

inline bool islandLevelHudIsBrightness(const IslandActivity &activity)
{
    if (!activity.levelHud)
        return false;
    if (islandLevelHudIsKeyboard(activity))
        return false;
    if (activity.icon.find("brightness") != std::string::npos)
        return true;
    std::string title = activity.title;
    for (char &c : title)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return title.find("brightness") != std::string::npos
        || title.find("kecerahan") != std::string::npos;
}

inline bool islandLevelHudIsOsd(const IslandActivity &activity)
{
    return activity.levelHud && !islandLevelHudIsMicrophone(activity)
        && !islandLevelHudIsKeyboard(activity);
}

inline bool islandLevelHudMuted(const IslandActivity &activity)
{
    if (!activity.levelHud)
        return false;
    if (activity.icon.find("muted") != std::string::npos)
        return true;
    if (islandLevelHudIsOsd(activity) && !islandLevelHudIsBrightness(activity)
        && IslandActivity::clampPercent(activity.progress) <= 0.0)
        return true;
    return activity.subtitle == "Muted";
}

// single.recording / single.privacy cards (focused_cards_drawer.json): the
// spec padding is measured from the inner body rect, inside the 12 px shoulder
// inset. Recording: 15/16/15/16 shell padding, 36 px header, 12 px gap, 34 px
// full-width stop button. Privacy: 14/16/14/16 shell padding, 20 px header,
// 10 px gap, 46 px sensor rows. Both share the 18 px bottom radius.
inline constexpr double kRecordingCardWidth = 380;
inline constexpr double kRecordingCardPadH = 16;
inline constexpr double kRecordingCardPadV = 15;
inline constexpr double kRecordingCardHeader = 36;
inline constexpr double kRecordingCardGap = 12;
inline constexpr double kRecordingCardButton = 34;
inline constexpr double kRecordingCardRadius = 10;
inline constexpr double kRecordingCardTitleSize = 13.5;
inline constexpr double kRecordingCardSubtitleSize = 11.5;
inline constexpr double kPrivacyCardWidth = 360;
inline constexpr double kPrivacyCardPadH = 16;
inline constexpr double kPrivacyCardPadV = 14;
inline constexpr double kPrivacyCardHeader = 20;
inline constexpr double kPrivacyCardGap = 10;
inline constexpr double kPrivacyCardClose = 20;
inline constexpr double kPrivacyCardIcon = 13;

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
    // The top panel's height. The island anchors flush to the screen's top
    // edge (y = 0) as an independent overlay; the panel's exclusive zone is
    // left untouched.
    static constexpr double kDockPanelHeight = 32;
    // The collapsed docked notch dips below the transparent panel's baseline so
    // it reads as a physical Dynamic Island, not flat tray stats.
    static constexpr double kCollapsedDip = 5;
    static constexpr double kCollapsedHeight = kDockPanelHeight + kCollapsedDip; // 37
    // The expanded media card: the single.media spec card — 440 px wide and
    // 133 px tall (padding 15/18, header 52, gap 11, scrubber 5 + gap 7 +
    // control row 28), growing by 34 px task rows (gap 6) after an 11 px shell
    // gap, capped at kExpandedMaxHeight.
    static constexpr double kExpandedWidth = 440;
    static constexpr double kExpandedHeight = 133;
    static constexpr double kExpandedMaxHeight = 260;
    static constexpr double kMediaCardPadH = 18;
    static constexpr double kMediaCardPadV = 15;
    static constexpr double kMediaCardGap = 11;
    static constexpr double kMediaCardBottomRadius = 18;
    static constexpr double kMediaCardArt = 52;
    static constexpr double kMediaCardClose = 20;
    static constexpr double kMediaCardProgressHeight = 5;
    static constexpr double kMediaCardTitleSize = 14.5;
    static constexpr double kMediaCardTimeSize = 10.5;
    static constexpr double kMediaTaskRowHeight = 34;
    static constexpr double kMediaTaskRowGap = 6;
    // Concave shoulder fillets curving inward from y = 0 (10–12 px) and large
    // convex bottom corners (14–16 px, harmonized with Pitaloka's radius
    // tokens). Shared by the collapsed notch and the expanded card.
    static constexpr double kExpandedShoulderRadius = 12;
    static constexpr double kExpandedBottomRadius = 16;
    static constexpr double kCollapsedShoulderRadius = 12;
    static constexpr double kCollapsedBottomRadius = 16;
    // The expanded card's content padding: 20 px horizontal, 16 px vertical.
    static constexpr double kContentPaddingH = 24;
    static constexpr double kContentPaddingV = 16;
    // The compact density narrows the expanded card.
    static constexpr double kCompactWidth = 300;
    // The Quick Status Drawer's width, a narrow stacked list.
    static constexpr double kDrawerWidth = 360;
    // The idle hub: the expanded calendar / notifications / quick-controls
    // card shown when no live task is running. Spec v3 (740 × 310) with the
    // integrated 44 px top utility bar; three explicit columns (32% / 38% /
    // 30%) of the content below the bar.
    static constexpr double kIdleHubWidth = 740;
    static constexpr double kIdleHubHeight = 310;
    static constexpr double kIdleHubTopBarHeight = 44;
    // The idle hub's column split (fractions of the content width) and the
    // gap between columns, with a 1 px hairline down each.
    static constexpr double kIdleHubCol1 = 0.32;
    static constexpr double kIdleHubCol2 = 0.38;
    static constexpr double kIdleHubColGap = 14;
    // The collapsed bar's elastic gap between slots, spring-driven.
    static constexpr double kElasticGap = 5;
    // The non-media row layout's padding and spacing.
    static constexpr double kPadding = 14;
    static constexpr double kCollapsedPaddingH = 14;
    // Extra horizontal inset per side, keeping the end modules clear of the
    // notch's concave shoulder fillets (effective collapsed padding 26 px).
    static constexpr double kShoulderInset = 12;
    static constexpr double kModuleGap = 7;
    static constexpr double kCollapsedIconSize = 20;
    // Collapsed multi-task primitives.
    static constexpr double kBarChipHeight = 26;
    static constexpr double kBarChipRadius = 13;
    static constexpr double kBarRingSize = 16;
    // The dense adaptive mode's compact media play-ring (the mockup's 26 px
    // play-ring button when 3+ tasks share the bar).
    static constexpr double kBarMediaRingSize = 26;
    static constexpr double kBarRingStroke = 1.5;
    static constexpr double kBarWaveformWidth = 20;
    static constexpr double kBarWaveformHeight = 13;
    static constexpr int kBarWaveformBars = 4;
    static constexpr double kBarTitleMaxWidth = 152;
    static constexpr double kBarTitleMinWidth = 48;
    static constexpr size_t kMaxCollapsedTasks = 3;
    // The expanded card's album art is the hero: a 48 px rounded square.
    static constexpr double kExpandedIconSize = 48;
    static constexpr double kActionHeight = 26;
    // Transfer cards (download / file operations), iOS Live Activity anatomy:
    // 18 px inner-body side padding (measured from the shell wall after the
    // 12 px shoulder inset), 14 px vertical padding, a 40 px circular ring
    // badge, 32 px circular controls, a 12 px gap and a 3 px full-width
    // semantic track (hidden on error).
    static constexpr double kTransferCardPadH = 18;
    static constexpr double kTransferCardPadV = 14;
    static constexpr double kTransferCardRow = 40;
    static constexpr double kTransferCardBadge = 40;
    static constexpr double kTransferCardButton = 32;
    static constexpr double kTransferCardGap = 12;
    static constexpr double kTransferCardProgressHeight = 3;
    // The media card's controls: 26 px skip buttons flanking a 28 px
    // play/pause disc, 6 px apart, with 12 px vector glyphs.
    static constexpr double kMediaActionHeight = 28;
    static constexpr double kMediaActionSmall = 26;
    static constexpr double kMediaActionGap = 6;
    static constexpr double kMediaActionIcon = 12;
    // The expanded media title/artist type sizes and compact task rows.
    static constexpr double kExpandedTitleSize = 15;
    static constexpr double kExpandedArtistSize = 12;
    static constexpr double kExpandedTaskRowHeight = 36;
    static constexpr double kExpandedTaskRowGap = 4;
    static constexpr int kMaxExpandedTaskRows = 2;
    // The scrubber track is a thin 4 px gradient bar.
    static constexpr double kProgressHeight = 4;
    static constexpr double kRowSpacing = 12;
    // The gap below the status bar, as the OSD's kTopMargin.
    static constexpr double kTopMargin = 6;
    // The collapsed bar's width bounds, whatever the title measures.
    static constexpr double kMinCollapsedWidth = 148;
    static constexpr double kMaxCollapsedWidth = 560;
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

// The collapsed notch's per-task roles, ordered by bar priority: a live
// recording, then live media (title, play-ring and waveform), downloads and
// file operations (each a progress ring), then any other task (a compact ring).
enum class IslandBarRole {
    Recording,
    Media,
    Download,
    FileTransfer,
    Task,
};

// A file operation's destructive / moving variants, from the file manager's
// operation icon (the monitors carry it on the activity).
inline bool islandFileOpDeletes(const IslandActivity &activity)
{
    return activity.icon.rfind("edit-delete", 0) == 0
        || activity.icon.rfind("user-trash", 0) == 0
        || activity.id.find("delete") != std::string::npos;
}

inline bool islandFileOpMoves(const IslandActivity &activity)
{
    return activity.icon.rfind("edit-cut", 0) == 0
        || activity.id.find("move") != std::string::npos;
}

inline IslandBarRole islandBarRoleFor(const IslandActivity &activity)
{
    if (activity.category == IslandActivity::Category::Media || activity.id == "media")
        return IslandBarRole::Media;
    if (activity.id == "recording"
        || activity.category == IslandActivity::Category::ActiveCallRecording)
        return IslandBarRole::Recording;
    if (activity.id.rfind("download", 0) == 0)
        return IslandBarRole::Download;
    if (activity.id.rfind("file-op", 0) == 0 || activity.id.rfind("copy", 0) == 0
        || activity.icon.rfind("edit-", 0) == 0 || activity.icon.rfind("user-trash", 0) == 0
        || activity.icon.rfind("folder-new", 0) == 0
        || activity.icon.rfind("package-x-generic", 0) == 0)
        return IslandBarRole::FileTransfer;
    return IslandBarRole::Task;
}

inline bool islandIsTransferActivity(const IslandActivity &activity)
{
    const IslandBarRole role = islandBarRoleFor(activity);
    return role == IslandBarRole::Download || role == IslandBarRole::FileTransfer;
}

// Transfer card states and the subtitle split: the first " · " segment is the
// primary subtitle beside the badge, the rest feeds the footer info line.
inline bool islandTransferFailed(const IslandActivity &activity)
{
    return activity.accent && *activity.accent == 0xEF4444u;
}

inline bool islandTransferComplete(const IslandActivity &activity)
{
    return activity.progress >= 99.5
        || (activity.accent && *activity.accent == 0x2FB457u);
}

inline std::string islandTransferMainSubtitle(const std::string &subtitle)
{
    static constexpr std::string_view kSep = " \xC2\xB7 ";
    const size_t sep = subtitle.find(kSep);
    return sep == std::string::npos ? subtitle : subtitle.substr(0, sep);
}

inline std::string islandTransferFooterInfo(const std::string &subtitle)
{
    static constexpr std::string_view kSep = " \xC2\xB7 ";
    const size_t sep = subtitle.find(kSep);
    return sep == std::string::npos ? std::string() : subtitle.substr(sep + kSep.size());
}

// The compact Live Activity metadata line of a transfer card: the error shows
// only the reason, a completed transfer shows its saved summary, and a running
// transfer prepends the percentage while dropping the rate segment.
inline std::string islandTransferMeta(const IslandActivity &activity)
{
    if (islandTransferFailed(activity))
        return activity.subtitle.empty() ? std::string("Gagal") : activity.subtitle;
    if (islandTransferComplete(activity))
        return activity.subtitle;
    if (activity.kind != IslandActivity::Kind::Progress)
        return activity.subtitle;
    char percent[8];
    std::snprintf(percent, sizeof percent, "%d%%",
                  int(std::lround(std::clamp(activity.progress, 0.0, 100.0))));
    std::string meta = percent;
    const std::string head = islandTransferMainSubtitle(activity.subtitle);
    if (!head.empty())
        meta += " · " + head;
    const std::string rest = islandTransferFooterInfo(activity.subtitle);
    if (!rest.empty()) {
        static constexpr std::string_view kSep = " \xC2\xB7 ";
        const size_t sep = rest.rfind(kSep);
        std::string tail = sep == std::string::npos ? rest : rest.substr(sep + kSep.size());
        const size_t suffix = tail.find(" tersisa");
        if (suffix != std::string::npos)
            tail.resize(suffix);
        if (!tail.empty())
            meta += " · " + tail;
    }
    return meta;
}

struct IslandBarItem
{
    IslandBarRole role = IslandBarRole::Task;
    const IslandActivity *activity = nullptr;
};

// What the collapsed multi-task bar renders: up to three task chips (media,
// download, file copy, then any other task), with the remainder folded into
// the +N overflow pill and its combined progress arc.
struct IslandBarPlan
{
    std::vector<IslandBarItem> items;
    int overflowCount = 0;
    double overflowProgress = 0;
    // The dense adaptive mode (3+ tasks): media shrinks to the compact 26 px
    // play-ring with no title or waveform, freeing room for the task chips.
    bool compactMedia = false;
    // Beside exactly one other task (density.2): media keeps its chip but takes
    // the smaller album art, the 86 px title and the narrower EQ.
    bool compactMediaChip = false;
};

// The mockup's Adaptive Multi-Task Density rule: media keeps its wide chip
// (title + waveform) while it runs alone; beside one other task it switches to
// the compact chip, and from three tasks up it collapses to the play-ring.
inline bool islandCompactMedia(const IslandBarPlan &plan)
{
    const bool mediaPresent = std::any_of(plan.items.begin(), plan.items.end(),
                                          [](const IslandBarItem &item) {
                                              return item.role == IslandBarRole::Media;
                                          });
    const size_t tasks = plan.items.size() + size_t(plan.overflowCount);
    return mediaPresent && tasks >= 3;
}

inline IslandBarPlan islandPlanBar(const IslandSlots &slots,
                                    size_t maxItems = IslandMetrics::kMaxCollapsedTasks)
{
    IslandBarPlan plan;
    std::vector<const IslandActivity *> candidates;
    auto consider = [&](const IslandActivity *activity) {
        if (activity && activity->id != "clock" && activity->id.rfind("privacy", 0) != 0)
            candidates.push_back(activity);
    };
    consider(slots.primary);
    consider(slots.secondary);
    for (const IslandActivity *activity : slots.overflow)
        consider(activity);
    std::stable_sort(candidates.begin(), candidates.end(),
                      [](const IslandActivity *a, const IslandActivity *b) {
                          return int(islandBarRoleFor(*a)) < int(islandBarRoleFor(*b));
                      });
    // The dense adaptive branch (3+ tasks) shows two task chips and folds the
    // rest into +N, which is always shown (at least one).
    const bool dense = candidates.size() >= 3;
    const size_t limit = std::min(maxItems, candidates.size());
    double progressSum = 0;
    int folded = 0;
    for (size_t i = 0; i < candidates.size(); ++i) {
        const IslandBarRole role = islandBarRoleFor(*candidates[i]);
        // The dense branch has chips only for recording, media and download;
        // file operations and other tasks fold into the +N pill.
        const bool denseChip = role == IslandBarRole::Recording || role == IslandBarRole::Media
                            || role == IslandBarRole::Download;
        if (i < limit && (!dense || denseChip)) {
            plan.items.push_back(IslandBarItem{role, candidates[i]});
        } else {
            ++folded;
            progressSum += std::clamp(candidates[i]->progress, 0.0, 100.0);
        }
    }
    plan.overflowCount = dense ? std::max(1, int(candidates.size()) - 2) : folded;
    plan.overflowProgress = folded > 0 ? progressSum / folded : 0.0;
    plan.compactMedia = islandCompactMedia(plan);
    const bool mediaPresent = std::any_of(plan.items.begin(), plan.items.end(),
                                          [](const IslandBarItem &item) {
                                              return item.role == IslandBarRole::Media;
                                          });
    const size_t tasks = plan.items.size() + size_t(plan.overflowCount);
    plan.compactMediaChip = mediaPresent && !plan.compactMedia && tasks == 2;
    return plan;
}

// The active tasks the expanded media card stacks under its controls: every
// non-media task in bar priority order, independent of the collapsed bar's
// dense two-chip limit.
inline std::vector<IslandBarItem> islandExpandedTaskItems(const IslandSlots &slots, size_t maxItems)
{
    std::vector<const IslandActivity *> candidates;
    auto consider = [&](const IslandActivity *activity) {
        if (activity && activity->id != "clock" && activity->id.rfind("privacy", 0) != 0)
            candidates.push_back(activity);
    };
    consider(slots.primary);
    consider(slots.secondary);
    for (const IslandActivity *activity : slots.overflow)
        consider(activity);
    std::stable_sort(candidates.begin(), candidates.end(),
                      [](const IslandActivity *a, const IslandActivity *b) {
                          return int(islandBarRoleFor(*a)) < int(islandBarRoleFor(*b));
                      });
    std::vector<IslandBarItem> items;
    for (const IslandActivity *activity : candidates) {
        if (items.size() >= maxItems)
            break;
        const IslandBarRole role = islandBarRoleFor(*activity);
        if (role == IslandBarRole::Media)
            continue;
        items.push_back(IslandBarItem{role, activity});
    }
    return items;
}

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

// The media card's height: the 144 px single-task layout plus one compact
// 36 px task row per extra active task (with its tighter divider), capped at
// kExpandedMaxHeight. Pure, so a test can check it without a view.
inline double islandExpandedMediaHeight(size_t taskRows)
{
    const size_t rows = std::min(taskRows, size_t(IslandMetrics::kMaxExpandedTaskRows));
    if (rows == 0)
        return IslandMetrics::kExpandedHeight;
    // The shell gap (11) then 34 px task rows 6 px apart.
    const double height = IslandMetrics::kExpandedHeight + IslandMetrics::kMediaCardGap
                         + double(rows) * IslandMetrics::kMediaTaskRowHeight
                         + double(rows - 1) * IslandMetrics::kMediaTaskRowGap;
    return std::min(height, IslandMetrics::kExpandedMaxHeight);
}

// The expanded card's height by the activity. The media card derives its
// height from the active-task rows stacked under the playback controls; the
// others stack the title row plus the subtitle, the progress track and the
// actions row when the activity has them, capped at kExpandedMaxHeight. Pure,
// so a test can check it without a view.
inline double islandExpandedHeight(const IslandActivity &activity, size_t taskRows = 0)
{
    if (islandLevelHudIsOsd(activity))
        return kOsdHudHeight;
    if (activity.category == IslandActivity::Category::Media)
        return islandExpandedMediaHeight(taskRows);
    if (activity.id == "recording") {
        double height = 2 * kRecordingCardPadV + kRecordingCardHeader;
        if (!activity.actions.empty())
            height += kRecordingCardGap + kRecordingCardButton;
        return height;
    }
    if (activity.id.rfind("privacy", 0) == 0) {
        const int sensors = (activity.icon.find("camera") != std::string::npos ? 1 : 0)
                          + (activity.icon.find("microphone") != std::string::npos ? 1 : 0);
        const int rows = std::max(1, sensors);
        return 2 * kPrivacyCardPadV + kPrivacyCardHeader + kPrivacyCardGap
             + rows * kPrivacyCardRowHeight + (rows - 1) * kPrivacyCardGap;
    }
    if (islandIsTransferActivity(activity)) {
        double height = 2 * IslandMetrics::kTransferCardPadV + IslandMetrics::kTransferCardRow;
        if (activity.kind == IslandActivity::Kind::Progress && !islandTransferFailed(activity))
            height += IslandMetrics::kTransferCardGap
                    + IslandMetrics::kTransferCardProgressHeight;
        return std::min(height, IslandMetrics::kExpandedMaxHeight);
    }
    double height = 2 * IslandMetrics::kPadding + IslandMetrics::kExpandedIconSize;
    if (!activity.subtitle.empty())
        height += IslandMetrics::kRowSpacing + 16;
    if (activity.kind == IslandActivity::Kind::Progress)
        height += IslandMetrics::kRowSpacing + 16;
    if (!activity.actions.empty())
        height += IslandMetrics::kRowSpacing + IslandMetrics::kActionHeight;
    return std::min(height, IslandMetrics::kExpandedMaxHeight);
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

// The idle hub's three tabs, shown in the top utility bar's segmented tabs.
enum class IdleHubTab {
    Ringkasan,   // Now Playing + live tasks, grouped notifications, mini calendar
    Notifikasi,  // the full grouped-notification list
    Kalender,    // the roomy month calendar
};

inline const char *idleHubTabId(IdleHubTab tab)
{
    switch (tab) {
    case IdleHubTab::Notifikasi:
        return "notifikasi";
    case IdleHubTab::Kalender:
        return "kalender";
    case IdleHubTab::Ringkasan:
        break;
    }
    return "ringkasan";
}

inline IdleHubTab idleHubTabFromId(const std::string &id)
{
    if (id == "notifikasi")
        return IdleHubTab::Notifikasi;
    if (id == "kalender")
        return IdleHubTab::Kalender;
    return IdleHubTab::Ringkasan;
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

// The idle clock's two tiers from the clock title "Rab 30 Des  12:41":
// the date part and the time part. Pure, so a test can check both without a
// view; falls back to the whole string as the time with no date.
inline void islandSplitClockTitle(const std::string &clockTitle, std::string &date, std::string &time)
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
    const size_t split = trimmed.rfind(' ');
    if (split == std::string::npos) {
        date.clear();
        time = trimmed;
        return;
    }
    date = trimmed.substr(0, split);
    time = trimmed.substr(split + 1);
}

// The geometry of one state: the pill when collapsed (flush inside the top
// panel, its own height, fully round, a width the title measures into), the
// card when expanded (docked out of the panel's bottom edge). Pure.
inline IslandGeometry islandGeometryFor(const IslandActivity &activity, bool expanded, double titleWidth,
                                         size_t taskRows = 0)
{
    const bool privacyCard = activity.id.rfind("privacy", 0) == 0;
    const bool osdHud = islandLevelHudIsOsd(activity);
    const double width = expanded
                ? (osdHud ? kOsdHudWidth
                   : activity.id == "recording" ? kRecordingCardWidth
                   : privacyCard ? kPrivacyCardWidth
                   : (activity.compact ? IslandMetrics::kCompactWidth : IslandMetrics::kExpandedWidth))
                : std::clamp(titleWidth + 2 * IslandMetrics::kPadding + IslandMetrics::kCollapsedIconSize + 8,
                             IslandMetrics::kMinCollapsedWidth, IslandMetrics::kMaxCollapsedWidth);
    const double height = expanded ? islandExpandedHeight(activity, taskRows) : IslandMetrics::kCollapsedHeight;
    // The morph's single radius is the bottom radius; the shoulders are fixed
    // in buildDockedIslandPath. Both states share the docked notch silhouette;
    // the expanded media, transfer, recording and privacy cards use the spec's
    // 18 px bottom corners.
    const double radius = expanded
            ? (osdHud ? kOsdHudRadius
               : ((activity.category == IslandActivity::Category::Media
                   || islandIsTransferActivity(activity) || activity.id == "recording" || privacyCard)
                          ? IslandMetrics::kMediaCardBottomRadius
                          : IslandMetrics::kExpandedBottomRadius))
            : IslandMetrics::kCollapsedBottomRadius;
    return IslandGeometry{width, height, radius};
}

// The Overflow Drawer's row order: recording, media, download, filecopy,
// privacy, then any other task. Pure, so tests can check ordering directly.
inline int islandDrawerRowRank(const IslandActivity &activity)
{
    if (activity.id.rfind("privacy", 0) == 0)
        return 4;
    switch (islandBarRoleFor(activity)) {
    case IslandBarRole::Recording:
        return 0;
    case IslandBarRole::Media:
        return 1;
    case IslandBarRole::Download:
        return 2;
    case IslandBarRole::FileTransfer:
        return 3;
    case IslandBarRole::Task:
        break;
    }
    return 5;
}

// Every running activity the drawer lists (the clock baseline and the level
// HUD are not activities), ordered by the spec's row_order.
inline std::vector<const IslandActivity *> islandDrawerItems(const IslandSlots &slots)
{
    std::vector<const IslandActivity *> items;
    auto add = [&](const IslandActivity *activity) {
        if (!activity || activity->id == "clock" || activity->levelHud)
            return;
        if (std::find(items.begin(), items.end(), activity) == items.end())
            items.push_back(activity);
    };
    add(slots.primary);
    add(slots.secondary);
    add(slots.privacy);
    for (const IslandActivity *activity : slots.overflow)
        add(activity);
    std::stable_sort(items.begin(), items.end(),
                      [](const IslandActivity *a, const IslandActivity *b) {
                          return islandDrawerRowRank(*a) < islandDrawerRowRank(*b);
                      });
    return items;
}

// The Overflow Drawer's geometry: min(360 px, 94 vw) wide, 18 px bottom
// corners, 13/15 inner-body padding, a 20 px header, 8 px gaps and 40 px
// rows (or the 39 px empty state). Pure, so a test can check it without a
// view.
inline IslandGeometry islandDrawerGeometry(const IslandSlots &slots, double availableWidth = 0)
{
    const size_t rows = islandDrawerItems(slots).size();
    const double width = availableWidth > 0
            ? std::min(IslandMetrics::kDrawerWidth, availableWidth * 0.94)
            : IslandMetrics::kDrawerWidth;
    const double rowsHeight = rows > 0
            ? double(rows) * kDrawerRowHeight + double(rows - 1) * kDrawerRowGap
            : kDrawerEmptyHeight;
    const double height = 2 * kDrawerPadV + kDrawerHeaderHeight + kDrawerRowGap + rowsHeight;
    return IslandGeometry{width, height, kDrawerRadius};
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

// The idle hub's expanded geometry: the spec's 740 × 310 base, clamped to the
// output so a narrow or short screen never overflows. Pure.
inline IslandGeometry islandIdleHubGeometry(double availableWidth, double availableHeight)
{
    const double maxW = availableWidth > 0 ? std::max(360.0, availableWidth - 24.0) : IslandMetrics::kIdleHubWidth;
    const double maxH = availableHeight > 0 ? std::max(200.0, availableHeight - 24.0) : IslandMetrics::kIdleHubHeight;
    const double scale = std::min(1.0, std::min(maxW / IslandMetrics::kIdleHubWidth,
                                                maxH / IslandMetrics::kIdleHubHeight));
    return IslandGeometry{IslandMetrics::kIdleHubWidth * scale,
                          IslandMetrics::kIdleHubHeight * scale,
                          IslandMetrics::kExpandedBottomRadius};
}

// The island's docked notch silhouette as one continuous outline anchored at
// y = 0: a flat top edge flush with the screen's top, concave shoulder fillets
// (shoulderRadius) curving inward into the vertical sides, and large convex
// bottom corners (bottomRadius). Used for both the collapsed notch and the
// expanded card, so there is never a waist at the panel line. Pure geometry.
inline ui::Path buildDockedIslandPath(double width, double height, double panelHeight, double bottomRadius,
                                      double shoulderRadius)
{
    // The cubic approximation of a quarter circle (kappa).
    constexpr double k = 0.5523;
    (void)panelHeight;

    ui::Path path;
    if (width <= 0 || height <= 0)
        return path;
    const double shoulder = std::clamp(shoulderRadius, 0.0, std::min(width, height) / 2.0);
    const double bottom = std::clamp(bottomRadius, 0.0, std::min(width / 2.0, std::max(0.0, height - shoulder)));

    // Top edge, flush at y = 0.
    path.moveTo(0, 0);
    path.lineTo(width, 0);
    // Right concave shoulder: from the top edge curving inward to the side.
    if (shoulder > 0) {
        path.cubicTo(width - shoulder * k, 0, width - shoulder, shoulder - shoulder * k,
                      width - shoulder, shoulder);
    }
    // Right side down to the bottom corner.
    path.lineTo(width - shoulder, height - bottom);
    if (bottom > 0) {
        path.cubicTo(width - shoulder, height - bottom + bottom * k,
                      width - shoulder - bottom + bottom * k, height,
                      width - shoulder - bottom, height);
    }
    // Bottom edge.
    path.lineTo(shoulder + bottom, height);
    if (bottom > 0) {
        path.cubicTo(shoulder + bottom - bottom * k, height,
                      shoulder, height - bottom + bottom * k,
                      shoulder, height - bottom);
    }
    // Left side up to the left concave shoulder, then back to the top edge.
    path.lineTo(shoulder, shoulder);
    if (shoulder > 0) {
        path.cubicTo(shoulder, shoulder - shoulder * k, shoulder - shoulder * k, 0, 0, 0);
    }
    path.close();
    return path;
}

// The island's pointer input region, built as one-pixel horizontal bands that
// follow the painted silhouette. A flat top means the docked notch: concave
// shoulder fillets narrowing the top rows, rounded bottom corners. Otherwise
// it is a pill with rounded top and bottom. Pure, so tests can check the bands.
inline base::Region islandInputRegion(const base::Rect &rect, double radius, bool flatTop,
                                       double shoulderRadius = IslandMetrics::kExpandedShoulderRadius)
{
    base::Region region;
    if (rect.width() <= 0 || rect.height() <= 0)
        return region;
    const double h = double(rect.height());
    const double w = double(rect.width());
    const double r = std::clamp(radius, 0.0, std::min(w, h) / 2.0);
    const double shoulder = flatTop ? std::clamp(shoulderRadius, 0.0, std::min(w, h) / 2.0) : 0.0;
    for (int y = 0; y < rect.height(); ++y) {
        const double centre = y + 0.5;
        double inset = 0;
        if (flatTop) {
            // Docked notch: concave shoulder from the top edge into the
            // vertical side (x = shoulder), then a convex bottom corner.
            if (centre < shoulder) {
                inset = shoulder - std::sqrt(std::max(0.0, shoulder * shoulder - centre * centre));
            } else {
                inset = shoulder;
            }
            if (centre > h - r) {
                const double dy = centre - (h - r);
                inset = std::max(inset,
                                  shoulder + r - std::sqrt(std::max(0.0, r * r - dy * dy)));
            }
        } else {
            double dy = 0;
            if (centre < r)
                dy = r - centre;
            else if (centre > h - r)
                dy = centre - (h - r);
            if (dy > 0)
                inset = r - std::sqrt(std::max(0.0, r * r - dy * dy));
        }
        // The docked notch's top rows are sub-pixel insets at y = 0; ceil keeps
        // the hit region inside the painted silhouette instead of rounding out.
        const int left = flatTop ? int(std::ceil(inset - 1e-9)) : int(std::lround(inset));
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