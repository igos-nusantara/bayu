// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_ISLAND_ISLAND_ACTIVITY_H_
#define BAYU_SHELL_ISLAND_ISLAND_ACTIVITY_H_

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "base/dbus_types.h"

namespace bayu::shell {

// The Dynamic Island's own level HUD (volume, screen brightness, keyboard
// backlight, microphone). It is an internal activity, not part of the
// org.bayu.Island D-Bus contract.
inline constexpr char kLevelHudId[] = "hud";

// One thing the island can show: a recording, an Android launch, a
// download, any app's progress. Built from the org.bayu.Island activity
// map (a{sv}); the same fields the tray summary card's roles carry.
struct IslandActivity
{
    enum class Kind {
        Status,
        Progress,
        Toggle,
    };

    // The semantic tier of an activity, highest first. `priority` orders
    // within and across categories; the category names the kind of thing.
    enum class Category {
        CriticalAlert,       // must not be missed: low battery, privacy
        TransientHUD,        // brief feedback that auto-collapses
        ActiveCallRecording, // ongoing call / recording
        LiveProgress,        // progress that completes
        Media,               // Now Playing
        Idle,                // nothing
    };

    struct Action
    {
        std::string label;
        std::string icon;
        std::string id;

        bool operator==(const Action &) const = default;
    };

    // How strongly the island should surface a newly-shown activity. None
    // leaves expansion to the pointer, as usual; Peek expands the island
    // briefly and collapses it again on its own; Interrupt expands once and
    // leaves the card to the user. Set only on state transitions (a task
    // that has run long enough, a conflict appearing, an error arriving),
    // never on routine progress updates. Internal to the shell: not carried
    // on the org.bayu.Island D-Bus API.
    enum class Attention {
        None,
        Peek,
        Interrupt,
    };

    // The exporter's own string; an update with the same id replaces.
    std::string id;
    Kind kind = Kind::Status;
    // The semantic tier (see Category); Idle for an unset activity.
    Category category = Category::Idle;
    // True while the activity needs continuous frames (an animated visualizer,
    // equalizer or live countdown), so the island keeps ticking the
    // compositor's frame callbacks. False lets an idle island cost nothing.
    bool wantsFrames = false;
    // A standard icon name, empty for none.
    std::string icon;
    // Cover art for a media activity (album art), a file path or URL; empty
    // for none, in which case the icon is drawn as a tinted circle.
    std::string artUrl;
    std::string title;
    std::string subtitle;
    // 0..100 for Kind::Progress.
    double progress = 0;
    // The playback position and the track length, in seconds, for a media
    // activity's scrubber; 0 when the player reports neither.
    double position = 0;
    double length = 0;
    // Packed 0xRRGGBB, unset for the theme accent.
    std::optional<uint32_t> accent;
    // The compact density: the narrow card and the tighter metrics.
    bool compact = false;
    // The Dynamic Island's own level HUD: the card shows the level of
    // `icon`, and the track is draggable. Internal to the shell, never
    // carried on the org.bayu.Island D-Bus API.
    bool levelHud = false;
    // Whether the level HUD's track can be dragged (false for the microphone,
    // whose key only toggles the mute).
    bool levelHudInteractive = true;
    // How strongly a new activity asks to be surfaced (see Attention).
    Attention attention = Attention::None;
    // Higher takes the island from a lower one; the internal triggers
    // (recording, agent control) sit above any app's own.
    int priority = 10;
    // Up to three.
    std::vector<Action> actions;
    // The apps currently capturing each sensor, mirrored from the services'
    // DeviceUsers for the privacy card. Internal, not on the D-Bus map.
    std::vector<std::string> cameraUsers;
    std::vector<std::string> microphoneUsers;

    bool operator==(const IslandActivity &) const = default;

    static constexpr size_t kMaxActions = 3;

    // From the a{sv} map; false when it carries no id. Unknown keys are
    // ignored, malformed values fall back (progress 0, accent unset,
    // compact false, kind Status).
    static bool fromVariantMap(const base::dbus::VariantMap &map, IslandActivity &out);

    // The map back out, for the Active property.
    base::dbus::VariantMap toVariantMap() const;

    // Whether the activity needs continuous frames (an animated visualizer,
    // equalizer or live countdown). The island schedules 60fps+ redraws only
    // while an active activity wants them; otherwise it ticks only while the
    // morph spring moves.
    bool wants_frame_callback() const { return wantsFrames; }

    // Pure helpers, unit-tested without a bus.
    static Kind kindFromString(const std::string &kind);
    static Category categoryFromString(const std::string &category);
    static const char *categoryToString(Category category);
    static std::optional<uint32_t> parseAccent(const std::string &accent);
    static double clampPercent(double percent);
};

} // namespace bayu::shell

#endif // BAYU_SHELL_ISLAND_ISLAND_ACTIVITY_H_