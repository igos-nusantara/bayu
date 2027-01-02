// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_ISLAND_ISLAND_H_
#define BAYU_SHELL_ISLAND_ISLAND_H_

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/signal.h"
#include "shell/controlcenter/control_center_services.h"
#include "shell/island/island_activity.h"
#include "shell/island/island_style.h"
#include "shell/island/island_view.h"
#include "shell/osd/osd.h"
#include "shell/shell.h"

#include <memory>

namespace bayu::base::dbus {
class Object;
}

namespace bayu::ui {
class Animation;
}

namespace bayu::shell {

// Shared island helpers (island.cpp), used by island_services.cpp too.
int64_t nowEpochMs();
IslandActivity makeTimerActivity(int64_t remainingMs);


class ShellWindow;
class ControlCenterServices;
class DownloadsMonitor;
class FileOperationsMonitor;
class NotificationUi;
class Osd;
class ScreenCapture;
class UpdateMonitor;
struct IslandMonitorHooks;

// The island's state in the activity state machine. Every transition between
// them is driven by island_spring.h and stays interruptible mid-flight.
enum class IslandState {
    Hidden,         // no activity, or gliding out
    Compact,        // one activity, at rest (the pill)
    Split,          // two concurrent activities: primary pill + secondary bubble
    TransientAlert, // a brief event, auto-expanding then collapsing after a timeout
    Expanded,       // the rich interactive card
};

// The Dynamic Island: the pill and the card at the top centre of the
// screen, showing one activity at a time. It serves org.bayu.Island at
// /Island — Show, Update and Hide take an activity map, Active and
// Expanded are properties, ActionTaken a signal — and the shell's own
// triggers (a recording, an agent's control) feed it through setRecording
// and setAgentControl, as they feed the status bar's stop buttons.
class Island : public Component
{
public:
    explicit Island(Shell *shell, std::string settingsPath);
    ~Island() override;

    bool registerService();

    // Whether the island shows at all: the Settings > Desktop toggle. It is
    // read from and written to Shell/Island in the shell's settings file.
    bool islandEnabled() const { return m_islandEnabled; }
    void setIslandEnabled(bool enabled);

    // The internal triggers, as the status bar's stop buttons.
    void setRecording(bool recording);
    void setAgentControl(bool active);

    // The session's services (media, privacy, battery, connectivity), which
    // the island mirrors as activities. Set once after the control centre is
    // built; the island follows their `changed` signal and keeps its activities
    // in step with what the services report now.
    void setServices(ControlCenterServices *services);
    // Rebuilds the privacy indicator from the session's real capture state
    // (DeviceUsage via the control centre's device users). Called on service
    // changes and by the shell when the capture graph reports new usage.
    void refreshPrivacy();

    // Which controls the island's level HUD presents in place of the built-in
    // on-screen display. Each switch is its own setting in the shell's file
    // (Settings > Desktop > Dynamic Island), off by default.
    enum class Control {
        Volume,
        Brightness,
        KeyboardBrightness,
        Microphone,
    };
    bool controlEnabled(Control control) const;
    void setControlEnabled(Control control, bool enabled);

    // The level HUD. The Osd keeps owning the PipeWire, brightness and
    // keyboard backlight backends and the level-stepping logic; the island
    // shows the levels it hands over and writes the slider's moves back into
    // the same Osd. showLevelHud returns false when the island cannot present
    // `kind` (island off, its control off, or no backend), so the OSD falls
    // back to its own window.
    void setLevelSource(Osd *osd);
    bool showLevelHud(Osd::Kind kind);
    void hideLevelHud();

    // The idle hub's hooks, set by the shell once the components exist. The
    // island reads the notification stack through `hubNotifications` and acts
    // on it through the two dismiss hooks; the Night Light toggle goes through
    // the display service's controller.
    std::function<std::vector<IslandHubNotification>()> hubNotifications;
    std::function<void(int)> hubActivateNotification;
    std::function<void(int)> hubDismissNotification;
    std::function<void()> hubClearNotifications;
    std::function<bool()> nightLightActive;
    std::function<void(bool)> setNightLight;

    // The collapsed pill's bell badge and DND moon, recomputed from the
    // notification source and the services' DND flag. The shell calls it when
    // the notification history changes; the island calls it on service changes.
    void refreshIdleBadge();

    // The activity API, also served on org.bayu.Island. Activities are
    // concurrent: the island keeps them all and arbitrates the collapsed bar
    // by the Rule of 2 + Overflow (see islandArbitrate). An activity with an
    // existing id updates it in place.
    void showActivity(IslandActivity activity);
    void updateActivity(IslandActivity activity);
    void hideActivity(std::string id);

    // Custom actions of activities owned by the shell's monitors (such as
    // file operations): called with the current activity's id and the action
    // id, and returns true when handled. The ActionTaken D-Bus signal is
    // still emitted. A "close" action is reported after the activity has
    // been hidden.
    std::function<bool(const std::string &activityId, const std::string &actionId)> onActivityAction;
    // Stops the shell's active screen recording; wired to ScreenCapture.
    std::function<void()> stopRecording;

    // The shell-side island wiring (island_services.cpp): builds and owns the
    // file-operations, downloads and updates monitors, wires their activities
    // and the recording/agent-control/privacy mirrors, and registers/starts
    // them. Returns the monitors' bundle for the destructor's teardown order.
    struct Monitors {
        std::unique_ptr<FileOperationsMonitor> fileOperations;
        std::unique_ptr<DownloadsMonitor> downloads;
        std::unique_ptr<UpdateMonitor> updates;
        base::Subscription recordingSub;
    };
    static Monitors attachMonitors(Shell *shell, Island *island, NotificationUi *notifications,
                                   ScreenCapture *screenshot, Osd *osd, UpdateMonitor *updates,
                                   const std::string &settingsPath);
    // Registers and starts the monitors (skipped for a development instance).
    static void startMonitors(Monitors &monitors, Island *island);

    const IslandActivity &activity() const { return m_current; }
    bool hasActivity() const { return !m_activities.empty(); }
    bool expanded() const { return m_expanded; }
    void setExpanded(bool expanded);

    // The collapsed bar's arbitrated slots (Rule of 2 + Overflow).
    const IslandSlots &slots() const { return m_slots; }

    // The island's current state in the activity state machine.
    IslandState state() const;

    ShellWindow *window() const { return m_window.get(); }
    IslandView *view() const { return m_view; }

private:
    // Re-arbitrates the registry into the collapsed bar's slots and pushes
    // them (and the focused activity) to the view, showing or hiding the
    // window as the registry empties or fills.
    void refreshSlots();
    void place();
    void applyGlass();
    // Sets the window's pointer input region to the island's current
    // spring-interpolated shape, so clicks outside it fall through.
    void updateInputRegion();
    void actionTaken(const std::string &id);
    void actionTakenFor(const std::string &activityId, const std::string &actionId);
    // Flips the media card's play/pause control immediately after a click,
    // before the player's PropertiesChanged round-trip, and rebinds the next
    // click to the opposite command. Preserves the polled scrubber position.
    void applyOptimisticPlayback(bool playing);
    // Regenerates the mirrored activities from the services' current state.
    void onServicesChanged();
    void emitPropertiesChanged();
    // Springs the island's presence (the view's opacity and scale) from
    // `from` to `to`; an exit hides the window when it rests at 0.
    void playPresence(double from, double to);
    // The idle hub: refills the view's hub data from the services and the
    // hooks, acts on a quick toggle's id, cycles the audio output and starts
    // the local timer activity.
    void refreshHubData();
    void onHubToggle(const std::string &id);
    void cycleAudioOutput();
    void startLocalTimer();
    // Auto-expands the island once for an activity that asks to be surfaced
    // (Attention::Peek/Interrupt): skipped while the pointer is over the
    // card or the island is already expanded, and Peek re-collapses a few
    // seconds later on its own. No-op for Attention::None.
    void maybePeek(const IslandActivity &activity);
    // Maps an OSD level to its Dynamic Island control switch.
    static Control controlFor(Osd::Kind kind);
    // The level HUD's internal activity: title, icon, level and mute state.
    IslandActivity levelHudActivity(Osd::Kind kind, const Osd::LevelState &state) const;
    // Rebuilds the level HUD from the Osd's current state, or hides it when
    // its control has been turned off.
    void refreshLevelHud();

    Shell *m_shell;
    // The shell's settings file, read for Shell/Island at start and written
    // by setIslandEnabled.
    std::string m_settingsPath;
    std::unique_ptr<ShellWindow> m_window;
    IslandView *m_view = nullptr;
    // The concurrent activity registry and its arbitrated collapsed-bar slots.
    std::vector<IslandActivity> m_activities;
    IslandSlots m_slots;
    // The focused activity, shown as the expanded card; the primary by
    // default, or whichever slot the user focused.
    IslandActivity m_current;
    // The focused activity's id, so a focus survives a registry change; empty
    // means the primary.
    std::string m_focusedId;
    // The Settings > Desktop toggle; the island only shows while this is on.
    bool m_islandEnabled = true;
    bool m_expanded = false;
    // A transient alert showing (auto-expanding then collapsing).
    bool m_transient = false;
    // The geometry drawn now, as the view reports it.
    IslandGeometry m_geometry;
    base::Timer m_collapseTimer;
    // Auto-collapses a Peek expansion a few seconds after it opened.
    base::Timer m_peekTimer;
    // Keeps the idle clock baseline current, so the island is never blank.
    base::Timer m_clockTimer;
    // The level HUD's auto-hide, the OSD's 1.5 s after the last key unless
    // the pointer is over the HUD or dragging its track.
    base::Timer m_levelHudTimer;
    // Advances a playing track's scrubber between MPRIS property changes.
    base::Timer m_mediaPoll;
    // Defers the optimistic play/pause card rebuild until the click's pointer
    // release stack has fully unwound, so rebuilding the action callbacks
    // never reassigns the std::function currently executing that click.
    base::Timer m_playbackOptimisticTimer;
    bool m_playbackOptimisticValue = false;
    // The recording card's live elapsed timer: the start in epoch ms and the
    // one-second tick that updates its position while recording.
    int64_t m_recordingStartMs = 0;
    base::Timer m_recordingTick;
    // The scrubber's position tracking: the last accepted real Position and
    // when it was accepted, plus the position last pushed to the view. Between
    // the player's periodic Position queries the scrubber advances from
    // monotonic time while playing only (never across a pause); the view
    // repaints only when the position actually moved (zero idle redraws).
    double m_lastRealPosition = -1;
    std::chrono::steady_clock::time_point m_positionAnchor{};
    double m_lastPolledPosition = -1;
    // Identifies the current track/player, so a new track resets the estimate
    // instead of inheriting the previous track's position and anchor.
    std::string m_mediaTrackKey;
    bool m_lastMediaPlaying = false;
    // The idle hub's mini calendar's displayed month; 0 means "this month".
    int m_hubCalYear = 0;
    int m_hubCalMonth = 0;
    // The idle hub's active tab (Ringkasan / Notifikasi / Kalender).
    IdleHubTab m_hubTab = IdleHubTab::Ringkasan;
    // The local timer activity: its end, in epoch milliseconds, and the tick
    // that keeps its countdown current.
    int64_t m_timerEndMs = 0;
    base::Timer m_timerTick;
    // The entrance/exit animation and its current ends.
    std::unique_ptr<ui::Animation> m_presence;
    double m_presenceFrom = 1;
    double m_presenceTo = 1;
    std::unique_ptr<base::dbus::Object> m_service;
    std::vector<base::Subscription> m_subscriptions;
    // The session's services the island mirrors, and their subscription.
    ControlCenterServices *m_services = nullptr;
    base::Subscription m_servicesSub;
    // The last media state mirrored, so an unchanged one is not rebuilt.
    MediaState m_lastMedia;
    // The privacy indicator's last subtitle (empty when hidden), so an
    // unchanged one is not rebuilt while adding the second sensor updates it.
    std::string m_lastPrivacySubtitle;
    // The level HUD's Osd source and its level-change subscription.
    Osd *m_osd = nullptr;
    base::Subscription m_levelHudSub;
    std::optional<Osd::Kind> m_levelHudKind;
    // The Settings > Desktop > Dynamic Island control switches.
    bool m_volumeControlEnabled = false;
    bool m_brightnessControlEnabled = false;
    bool m_keyboardControlEnabled = false;
    bool m_microphoneControlEnabled = false;
};

} // namespace bayu::shell

#endif // BAYU_SHELL_ISLAND_ISLAND_H_