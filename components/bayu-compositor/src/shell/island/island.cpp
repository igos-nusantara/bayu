// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/island/island.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "base/dbus.h"
#include "base/i18n.h"
#include "base/locale.h"
#include "base/logging.h"
#include "base/region.h"
#include "base/settings.h"
#include "core/main_loop.h"
#include "shell/common/file_thread.h"
#include "shell/controlcenter/control_center_services.h"
#include "shell/island/island_theme.h"
#include "shell/island/island_view.h"
#include "shell/shell.h"
#include "shell/shell_data.h"
#include "shell/shell_window.h"
#include "ui/animation.h"
#include "ui/embedded_window.h"
#include "ui/keys.h"
#include "ui/theme.h"

namespace bayu::shell {

namespace dbus = base::dbus;

using bayu::i18n::tr;

static const base::LogCategory cfIsland("bayu.shell.island");

// The island collapses this long after the pointer last changed over it.
static constexpr std::chrono::milliseconds kCollapseDelay{6000};
static constexpr std::chrono::milliseconds kPeekCollapseDelay{4000};

// The current local time in milliseconds since the epoch.
static int64_t nowEpochMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

// The island's idle clock: the current local time, formatted for the session
// locale. It is the baseline activity that keeps the island visible and useful
// when no task is running — a blank island is worse than a useful one. Its
// priority sits below every task, so a running activity takes the primary slot
// and the clock remains as the idle fallback (or the secondary bubble beside
// one task).
static IslandActivity makeClockActivity()
{
    const int64_t seconds = std::chrono::duration_cast<std::chrono::seconds>(
                                std::chrono::system_clock::now().time_since_epoch())
                                .count();
    IslandActivity activity;
    activity.id = "clock";
    activity.kind = IslandActivity::Kind::Status;
    activity.category = IslandActivity::Category::Idle;
    // The local date and clock together (e.g. "Rab 30 Des  12:41"), formatted
    // for the session locale through ICU so the digits stay tabular.
    activity.title = base::Locale::system().toString(base::DateTime::fromSecondsSinceEpoch(seconds),
                                                     "ddd d MMM  HH:mm");
    // Below every task (privacy 25, agent 30, media 35, recording 40).
    activity.priority = 5;
    return activity;
}

// The local timer activity for `remainingMs` left of its 25 minutes: a
// progress activity counting down, started from the idle hub's quick controls.
static IslandActivity makeTimerActivity(int64_t remainingMs)
{
    constexpr int64_t kTotalMs = 25 * 60 * 1000;
    // Round the total up once, then split: rounding minutes and seconds
    // separately produced values like "25:60" and an off-by-one minute.
    const int64_t totalSeconds = std::max<int64_t>(0, (remainingMs + 999) / 1000);
    const int64_t minutes = totalSeconds / 60;
    const int64_t seconds = totalSeconds % 60;
    IslandActivity activity;
    activity.id = "timer";
    activity.kind = IslandActivity::Kind::Progress;
    activity.category = IslandActivity::Category::LiveProgress;
    activity.title = tr("Timer");
    activity.subtitle = std::string(tr("Minutes left")) + ": " + std::to_string(minutes) + ":"
                        + (seconds < 10 ? "0" : "") + std::to_string(seconds);
    activity.progress = IslandActivity::clampPercent((kTotalMs - remainingMs) * 100.0 / kTotalMs);
    // Below privacy (25), above the clock (5).
    activity.priority = 20;
    return activity;
}

// UPower's battery status, in the session's language.
static std::string batteryStatusText(const std::string &status)
{
    if (status == "charging")
        return tr("Charging");
    if (status == "discharging")
        return tr("Discharging");
    if (status == "fully-charged")
        return tr("Fully charged");
    return status;
}

Island::Island(Shell *shell, std::string settingsPath)
    : m_shell(shell)
    , m_settingsPath(std::move(settingsPath))
    , m_collapseTimer(core::mainLoop())
    , m_peekTimer(core::mainLoop())
    , m_clockTimer(core::mainLoop())
    , m_levelHudTimer(core::mainLoop())
{
    // The Settings > Desktop > Dynamic Island switches: the island only shows
    // while Shell/Island is on, and each level control is presented by the
    // island (instead of the built-in OSD) only while its own switch is on.
    const base::Settings settings(m_settingsPath);
    m_islandEnabled = settings.boolValue("Shell/Island", true);
    m_volumeControlEnabled = settings.boolValue("Shell/IslandVolume", false);
    m_brightnessControlEnabled = settings.boolValue("Shell/IslandBrightness", false);
    m_keyboardControlEnabled = settings.boolValue("Shell/IslandKeyboardBrightness", false);
    m_microphoneControlEnabled = settings.boolValue("Shell/IslandMicrophone", false);

    // The Notification role: an activity overlay that stacks above ordinary
    // windows and may take the keyboard, so Escape collapses it. (The Osd role
    // would refuse activation, leaving Escape unreachable.)
    m_window = std::make_unique<ShellWindow>(shell, wm::WindowRole::Notification);
    m_window->setFocusPolicy(wm::FocusPolicy::Normal);
    auto view = std::make_unique<IslandView>();
    if (const Shell::Output *output = m_shell->output({}))
        view->setAvailableWidth(output->bounds.width());
    m_view = view.get();
    m_window->setContentView(std::move(view));

    m_view->onGeometryChanged = [this](const IslandGeometry &geometry) {
        m_geometry = geometry;
        place();
        applyGlass();
    };
    m_view->onHoverChanged = [this](bool hovered) {
        if (!m_expanded) {
            // Hovering the collapsed notch only gives the view's subtle
            // micro-feedback; expansion is strictly click-to-expand so an
            // overshoot toward browser tabs or titlebars never opens it.
            return;
        }
        if (m_levelHudKind) {
            // The level HUD stays while the pointer is over it; once the
            // pointer leaves, its own 1.5 s auto-hide takes over (the same
            // rhythm as the OSD it replaces).
            if (hovered) {
                m_levelHudTimer.stop();
                m_collapseTimer.stop();
            } else {
                m_levelHudTimer.start();
            }
            return;
        }
        // Expanded: stay open for as long as the pointer is over the card —
        // reading a long title, moving to a control or scrubbing must never
        // hit the 6 s collapse. Arm the delay only once the pointer leaves.
        if (hovered)
            m_collapseTimer.stop();
        else
            m_collapseTimer.start();
    };
    m_view->onPressed = [this] { setExpanded(!m_expanded); };
    m_view->onActionTaken = [this](const std::string &id) { actionTaken(id); };
    // The level HUD's slider: write through the same Osd the level keys use,
    // then refresh the HUD's icon and mute state.
    m_view->onLevelChanged = [this](double fraction) {
        if (!m_levelHudKind || !m_osd)
            return;
        m_osd->setLevel(*m_levelHudKind, fraction);
        refreshLevelHud();
    };

    // A scrubber press seeks the player to that fraction of the track.
    m_view->onSeek = [this](double fraction) {
        if (!m_services || m_current.length <= 0)
            return;
        const double position = std::clamp(fraction, 0.0, 1.0) * m_current.length;
        m_services->mediaSeek(position);
        // Follow the pointer immediately rather than waiting for the next
        // MPRIS poll, and re-anchor the estimator at the requested position.
        m_lastRealPosition = position;
        m_positionAnchor = std::chrono::steady_clock::now();
        m_lastPolledPosition = position;
        m_view->updateScrubber(position, m_current.length);
    };
    // The collapsed bar's secondary bubble focuses its compact card; the
    // overflow cluster opens the Quick Status Drawer.
    m_view->onSecondaryTaken = [this] {
        if (!m_slots.secondary)
            return;
        m_focusedId = m_slots.secondary->id;
        m_current = *m_slots.secondary;
        m_view->setActivity(m_current, true);
        m_view->setExpansion(IslandExpansion::Compact);
        setExpanded(true);
    };
    m_view->onPrivacyTaken = [this] {
        if (!m_slots.privacy)
            return;
        m_focusedId = m_slots.privacy->id;
        m_current = *m_slots.privacy;
        m_view->setActivity(m_current, true);
        m_view->setExpansion(IslandExpansion::Compact);
        setExpanded(true);
    };
    m_view->onOverflowTaken = [this] {
        m_view->setExpansion(IslandExpansion::Drawer);
        setExpanded(true);
    };

    // Escape collapses the expanded island, as the shell's other overlays.
    m_window->window()->addShortcut(ui::NoModifier, ui::key::Escape, [this] { setExpanded(false); });
    // Clicking outside the island's input region (or anywhere outside the
    // expanded card) moves focus away: retract back to the collapsed notch.
    m_window->window()->onActiveChanged = [this] {
        if (m_expanded && !m_levelHudKind && !m_window->window()->isActive())
            setExpanded(false);
    };

    m_collapseTimer.setSingleShot(true);
    m_collapseTimer.setInterval(kCollapseDelay);
    m_collapseTimer.onTimeout = [this] { setExpanded(false); };
    m_peekTimer.setSingleShot(true);
    m_peekTimer.setInterval(kPeekCollapseDelay);
    m_peekTimer.onTimeout = [this] {
        // The pointer took over (the hover handler owns the collapse now):
        // leaving the card armed it there instead.
        if (m_view->isHovered())
            return;
        setExpanded(false);
    };

    // The optimistic playback rebuild runs on a fresh event-loop turn, after
    // the pointer release that requested it has finished.
    m_playbackOptimisticTimer.setSingleShot(true);
    m_playbackOptimisticTimer.setInterval(std::chrono::milliseconds(0));
    m_playbackOptimisticTimer.onTimeout = [this] {
        applyOptimisticPlayback(m_playbackOptimisticValue);
    };

    m_subscriptions.push_back(m_shell->outputsChanged.connect([this] {
        if (m_window->isShown())
            place();
    }));

    // The idle clock baseline: the island always shows something useful, never
    // a blank bar. It sits below every task's priority, so a running activity
    // takes the primary slot and the clock falls back to secondary or overflow.
    // The timer is minute-aligned: it fires exactly when the displayed minute
    // changes, so an idle island repaints once a minute and not a frame more.
    m_activities.push_back(makeClockActivity());
    m_clockTimer.setSingleShot(true);
    m_clockTimer.onTimeout = [this] {
        updateActivity(makeClockActivity());
        // Reschedule for the next minute boundary.
        m_clockTimer.start(std::chrono::milliseconds(60000 - nowEpochMs() % 60000));
    };
    m_clockTimer.start(std::chrono::milliseconds(60000 - nowEpochMs() % 60000));

    // The level HUD's auto-hide: 1.5 s after the last key, unless the pointer
    // is over the HUD or dragging its track.
    m_levelHudTimer.setSingleShot(true);
    m_levelHudTimer.setInterval(Osd::kHideDelay);
    m_levelHudTimer.onTimeout = [this] {
        if (!m_levelHudKind)
            return;
        if (m_view->isHovered() || m_view->isAdjustingLevel()) {
            m_levelHudTimer.start(std::chrono::milliseconds(200));
            return;
        }
        hideLevelHud();
    };

    // The idle hub: the mini calendar opens on the current month; the quick
    // toggles act on the services and the display's night light; the
    // notification rows dismiss through the shell's hooks.
    const int64_t startSec = std::chrono::duration_cast<std::chrono::seconds>(
                                 std::chrono::system_clock::now().time_since_epoch())
                                 .count();
    const base::DateTime start = base::DateTime::fromSecondsSinceEpoch(startSec);
    m_hubCalYear = start.date.year;
    m_hubCalMonth = start.date.month;
    m_view->onCalendarPrev = [this] {
        if (--m_hubCalMonth < 1) {
            m_hubCalMonth = 12;
            --m_hubCalYear;
        }
        refreshHubData();
    };
    m_view->onCalendarNext = [this] {
        if (++m_hubCalMonth > 12) {
            m_hubCalMonth = 1;
            ++m_hubCalYear;
        }
        refreshHubData();
    };
    m_view->onHubToggle = [this](const std::string &id) { onHubToggle(id); };
    m_view->onNotificationTaken = [this](const std::string &action) {
        if (action == "clear") {
            if (hubClearNotifications)
                hubClearNotifications();
        } else {
            const int row = std::atoi(action.c_str());
            if (row >= 0) {
                if (hubActivateNotification)
                    hubActivateNotification(row);
                else if (hubDismissNotification)
                    hubDismissNotification(row);
            }
        }
        refreshHubData();
    };

    // The local timer activity's countdown: it starts at 25 minutes and ticks
    // down, hiding itself when it rests at zero.
    m_timerTick.setSingleShot(false);
    m_timerTick.setInterval(std::chrono::seconds(1));
    m_timerTick.onTimeout = [this] {
        const int64_t remainingMs = m_timerEndMs - nowEpochMs();
        if (remainingMs <= 0) {
            m_timerTick.stop();
            hideActivity("timer");
            return;
        }
        updateActivity(makeTimerActivity(remainingMs));
    };
    // Show the island with its clock at start; outputsChanged re-places it if
    // the output arrives later.
    refreshSlots();
}

Island::~Island()
{
    m_subscriptions.clear();
    if (m_service && m_shell->bus())
        m_shell->bus()->releaseName("org.bayu.Island");
    m_service.reset();
    m_window.reset();
}

bool Island::registerService()
{
    if (m_service)
        return true;
    dbus::Connection *bus = m_shell->bus();
    if (!bus)
        return false;
    auto object = std::make_unique<dbus::Object>(bus, "/Island", "org.bayu.Island");
    object->addMethod("Show", [this](dbus::VariantMap activity) {
        IslandActivity parsed;
        // The level HUD is internal: an app cannot spoof or replace it.
        if (IslandActivity::fromVariantMap(activity, parsed) && parsed.id != kLevelHudId)
            showActivity(std::move(parsed));
    });
    object->addMethod("Update", [this](dbus::VariantMap activity) {
        IslandActivity parsed;
        if (IslandActivity::fromVariantMap(activity, parsed) && parsed.id != kLevelHudId)
            updateActivity(std::move(parsed));
    });
    object->addMethod("Hide", [this](std::string id) {
        if (id == kLevelHudId)
            return;
        hideActivity(std::move(id));
    });
    // The Settings > Desktop > Dynamic Island switches: turn the island on or
    // off, and choose which level controls it shows in place of the OSD. Each
    // writes its own key so the choice survives the session.
    object->addMethod("SetEnabled", [this](bool enabled) { setIslandEnabled(enabled); });
    object->addMethod("SetVolumeEnabled", [this](bool enabled) {
        setControlEnabled(Control::Volume, enabled);
    });
    object->addMethod("SetBrightnessEnabled", [this](bool enabled) {
        setControlEnabled(Control::Brightness, enabled);
    });
    object->addMethod("SetKeyboardBrightnessEnabled", [this](bool enabled) {
        setControlEnabled(Control::KeyboardBrightness, enabled);
    });
    object->addMethod("SetMicrophoneEnabled", [this](bool enabled) {
        setControlEnabled(Control::Microphone, enabled);
    });
    object->addProperty("Active", [this] { return m_current.toVariantMap(); });
    object->addProperty("Expanded", [this] { return m_expanded; });
    object->addProperty("Enabled", [this] { return m_islandEnabled; });
    object->addProperty("VolumeEnabled", [this] { return m_volumeControlEnabled; });
    object->addProperty("BrightnessEnabled", [this] { return m_brightnessControlEnabled; });
    object->addProperty("KeyboardBrightnessEnabled", [this] { return m_keyboardControlEnabled; });
    object->addProperty("MicrophoneEnabled", [this] { return m_microphoneControlEnabled; });
    object->addSignal("ActionTaken", "ss");
    if (!object->publish() || !bus->requestName("org.bayu.Island", dbus::Connection::DoNotQueue)) {
        CF_WARNING(cfIsland) << "Cannot own org.bayu.Island";
        return false;
    }
    m_service = std::move(object);
    return true;
}

void Island::setIslandEnabled(bool enabled)
{
    if (m_islandEnabled == enabled)
        return;
    m_islandEnabled = enabled;
    writeSettings(m_settingsPath, [enabled](base::Settings &settings) {
        settings.setValue("Shell/Island", enabled);
    });
    // Turning the island off ends the level HUD at once; the OSD takes the
    // next key back (showLevelHud checks m_islandEnabled before presenting).
    if (!enabled)
        hideLevelHud();
    if (enabled) {
        // Bring the island back with the activities it was showing, if any.
        if (!m_window->isShown() && !m_activities.empty()) {
            m_view->setPresence(0.0);
            m_window->show();
            place();
            applyGlass();
            playPresence(0.0, 1.0);
        }
    } else if (m_window->isShown()) {
        // Glide it out; the window hides when the presence rests at 0.
        playPresence(1.0, 0.0);
    }
}

Island::Control Island::controlFor(Osd::Kind kind)
{
    switch (kind) {
    case Osd::Kind::Volume:
        return Control::Volume;
    case Osd::Kind::Brightness:
        return Control::Brightness;
    case Osd::Kind::KeyboardBrightness:
        return Control::KeyboardBrightness;
    case Osd::Kind::Microphone:
        return Control::Microphone;
    }
    return Control::Volume;
}

bool Island::controlEnabled(Control control) const
{
    switch (control) {
    case Control::Volume:
        return m_volumeControlEnabled;
    case Control::Brightness:
        return m_brightnessControlEnabled;
    case Control::KeyboardBrightness:
        return m_keyboardControlEnabled;
    case Control::Microphone:
        return m_microphoneControlEnabled;
    }
    return false;
}

void Island::setControlEnabled(Control control, bool enabled)
{
    bool *target = nullptr;
    const char *key = nullptr;
    switch (control) {
    case Control::Volume:
        target = &m_volumeControlEnabled;
        key = "Shell/IslandVolume";
        break;
    case Control::Brightness:
        target = &m_brightnessControlEnabled;
        key = "Shell/IslandBrightness";
        break;
    case Control::KeyboardBrightness:
        target = &m_keyboardControlEnabled;
        key = "Shell/IslandKeyboardBrightness";
        break;
    case Control::Microphone:
        target = &m_microphoneControlEnabled;
        key = "Shell/IslandMicrophone";
        break;
    }
    if (!target || *target == enabled)
        return;
    *target = enabled;
    writeSettings(m_settingsPath, [key, enabled](base::Settings &settings) {
        settings.setValue(key, enabled);
    });
    if (!enabled && m_levelHudKind && controlFor(*m_levelHudKind) == control)
        hideLevelHud();
}

void Island::setLevelSource(Osd *osd)
{
    m_levelHudSub.reset();
    m_osd = osd;
    if (m_osd)
        m_levelHudSub = m_osd->levels()->changed.connect([this] { refreshLevelHud(); });
}

IslandActivity Island::levelHudActivity(Osd::Kind kind, const Osd::LevelState &state) const
{
    IslandActivity activity;
    activity.id = kLevelHudId;
    activity.kind = IslandActivity::Kind::Progress;
    activity.category = IslandActivity::Category::TransientHUD;
    activity.compact = true;
    activity.levelHud = true;
    activity.levelHudInteractive = kind != Osd::Kind::Microphone;
    // Above every app activity and the shell's own (recording 40), so the
    // key's feedback is never buried while it is showing.
    activity.priority = 50;
    switch (kind) {
    case Osd::Kind::Volume:
        activity.title = tr("Volume");
        break;
    case Osd::Kind::Brightness:
        activity.title = tr("Screen brightness");
        break;
    case Osd::Kind::KeyboardBrightness:
        activity.title = tr("Keyboard backlight");
        break;
    case Osd::Kind::Microphone:
        activity.title = tr("Microphone");
        break;
    }
    if (state.muted)
        activity.subtitle = tr("Muted");
    else if (kind == Osd::Kind::Microphone)
        activity.subtitle = tr("On");
    activity.progress = IslandActivity::clampPercent(state.position * 100.0);
    activity.icon = state.iconFile;
    return activity;
}

bool Island::showLevelHud(Osd::Kind kind)
{
    if (!m_islandEnabled || !m_osd || !controlEnabled(controlFor(kind)) || !m_osd->available(kind))
        return false;
    m_levelHudKind = kind;
    m_focusedId.clear();
    showActivity(levelHudActivity(kind, m_osd->levelState()));
    if (!m_expanded) {
        setExpanded(true);
    } else if (m_view->expansion() != IslandExpansion::Card) {
        m_view->setExpansion(IslandExpansion::Card);
    }
    m_collapseTimer.stop();
    m_peekTimer.stop();
    m_levelHudTimer.start();
    return true;
}

void Island::refreshLevelHud()
{
    if (!m_levelHudKind)
        return;
    if (!m_islandEnabled || !m_osd || !controlEnabled(controlFor(*m_levelHudKind))) {
        hideLevelHud();
        return;
    }
    updateActivity(levelHudActivity(*m_levelHudKind, m_osd->levelState()));
}

void Island::hideLevelHud()
{
    m_levelHudTimer.stop();
    if (!m_levelHudKind)
        return;
    // Collapsing the HUD resets m_levelHudKind and removes its activity.
    if (m_expanded) {
        setExpanded(false);
        return;
    }
    m_levelHudKind.reset();
    hideActivity(kLevelHudId);
}

void Island::setRecording(bool recording)
{
    if (recording) {
        IslandActivity activity;
        activity.id = "recording";
        activity.kind = IslandActivity::Kind::Status;
        activity.title = tr("Recording screen");
        activity.subtitle = tr("Bayu screen recorder");
        activity.priority = 40;
        activity.accent = 0xFF5C6D; // the theme's accent red
        showActivity(std::move(activity));
    } else {
        hideActivity("recording");
    }
}

void Island::setAgentControl(bool active)
{
    if (active) {
        IslandActivity activity;
        activity.id = "agent-control";
        activity.kind = IslandActivity::Kind::Status;
        activity.title = tr("Agent control");
        activity.subtitle = tr("Computer control is running");
        activity.priority = 30;
        activity.accent = 0x8266FF; // the theme's accent purple
        showActivity(std::move(activity));
    } else {
        hideActivity("agent-control");
    }
}

void Island::setServices(ControlCenterServices *services)
{
    if (m_services == services)
        return;
    m_servicesSub.reset();
    m_services = services;
    if (!m_services)
        return;
    // Mirror what the services report now, and follow their changes.
    onServicesChanged();
    m_servicesSub = m_services->changed.connect([this] { onServicesChanged(); });

    // Advance a playing track's scrubber. MPRIS Position is not sent through
    // PropertiesChanged, so the player queries it periodically; this poll
    // reads the fresh value, interpolates between queries while playing, and
    // re-anchors whenever the player's real position, the track or the
    // play/pause state changes. Paused time is never counted. The scrubber
    // repaints only when the position actually moved.
    m_mediaPoll.setSingleShot(false);
    m_mediaPoll.setInterval(std::chrono::seconds(1));
    m_mediaPoll.onTimeout = [this] {
        if (!m_services)
            return;
        const MediaState media = m_services->media();
        const auto now = std::chrono::steady_clock::now();
        if (!media.hasPlayer) {
            m_mediaTrackKey.clear();
            m_lastMediaPlaying = false;
            m_lastRealPosition = -1;
            m_lastPolledPosition = -1;
            m_positionAnchor = now;
            return;
        }

        const std::string trackKey = media.identity + "\n" + media.title + "\n" + media.artist + "\n"
                + media.artUrl + "\n" + std::to_string(media.length);
        const bool newTrack = trackKey != m_mediaTrackKey;
        const bool startedPlaying = media.playing && !m_lastMediaPlaying;
        const bool stoppedPlaying = !media.playing && m_lastMediaPlaying;
        m_mediaTrackKey = trackKey;
        m_lastMediaPlaying = media.playing;

        const double real = std::max(0.0, media.position);
        double pos = real;
        if (newTrack) {
            // A new track/player starts from its own reported position.
            m_lastRealPosition = real;
            m_positionAnchor = now;
            m_lastPolledPosition = -1;
            pos = real;
        } else if (media.playing) {
            if (startedPlaying || m_lastRealPosition < 0) {
                // Resuming from pause: anchor at the paused position and count
                // only time from now, never the paused interval.
                m_lastRealPosition = real;
                m_positionAnchor = now;
                pos = real;
            } else {
                const double elapsed = std::chrono::duration<double>(now - m_positionAnchor).count();
                const double estimate = m_lastRealPosition + elapsed;
                // Small differences from the estimate are just the latency of
                // the player's Position query; snap only on a real jump (seek,
                // external skip). This keeps the scrubber monotonic and smooth.
                if (std::abs(real - estimate) > 1.5) {
                    m_lastRealPosition = real;
                    m_positionAnchor = now;
                    pos = real;
                } else {
                    pos = estimate;
                }
            }
        } else {
            // Paused: hold the position still. On the pause tick, keep the
            // last displayed value until the player's final Position query
            // lands, so a slightly stale cache does not jump the scrubber back.
            pos = stoppedPlaying && m_lastPolledPosition >= 0 ? m_lastPolledPosition : real;
            m_lastRealPosition = real;
            m_positionAnchor = now;
        }
        if (media.length > 0)
            pos = std::clamp(pos, 0.0, media.length);
        // Repaint only when the scrubber actually moved.
        if (std::abs(pos - m_lastPolledPosition) < 0.25)
            return;
        m_lastPolledPosition = pos;
        m_view->updateScrubber(pos, media.length);
    };
    m_mediaPoll.start();
}

void Island::onServicesChanged()
{
    if (!m_services)
        return;

    // Media: mirror the MPRIS state as a media activity. `changed` also fires
    // for volume, Wi-Fi and the rest, so an unchanged media state is skipped.
    const MediaState media = m_services->media();
    // While the same track is shown, the poll's estimator owns the displayed
    // position: other service changes (volume, brightness, DND) also trigger
    // this handler, and rebuilding the card from the player's last polled
    // Position would nudge the scrubber backwards by up to a second.
    const bool sameTrack = media.hasPlayer && m_lastMedia.hasPlayer
            && media.identity == m_lastMedia.identity && media.title == m_lastMedia.title
            && media.artist == m_lastMedia.artist && media.artUrl == m_lastMedia.artUrl
            && media.length == m_lastMedia.length;
    const bool keepDisplayedPosition = sameTrack && m_lastPolledPosition >= 0;
    MediaState compared = media;
    if (keepDisplayedPosition)
        compared.position = m_lastMedia.position;
    // Close removes the media activity while m_lastMedia still describes the
    // same track; without this the "unchanged" comparison skips the rebuild
    // forever and the card cannot return on a later track/status change. A
    // live player whose activity is missing therefore always re-syncs.
    const bool mediaRegistered = std::any_of(
            m_activities.begin(), m_activities.end(),
            [](const IslandActivity &activity) { return activity.id == "media"; });
    const bool mediaMissing = media.hasPlayer && !mediaRegistered;
    if (compared != m_lastMedia || mediaMissing) {
        m_lastMedia = media;
        if (!media.hasPlayer) {
            hideActivity("media");
        } else {
            IslandActivity activity;
            activity.id = "media";
            activity.category = IslandActivity::Category::Media;
            // The media card always carries a scrubber; the position and
            // length fill it (and the timestamps) when the player reports its
            // track length. Without a length, the track shows empty.
            activity.kind = IslandActivity::Kind::Progress;
            activity.length = std::max(0.0, media.length);
            const double shownPosition = keepDisplayedPosition ? m_lastPolledPosition : media.position;
            activity.position = media.length > 0
                    ? std::clamp(shownPosition, 0.0, media.length)
                    : std::max(0.0, shownPosition);
            activity.progress = activity.length > 0
                    ? IslandActivity::clampPercent(activity.position / activity.length * 100.0)
                    : 0.0;
            // The visualizer animates only while the music plays.
            activity.wantsFrames = media.playing;
            activity.title = media.title.empty() ? std::string(tr("Now playing")) : media.title;
            activity.subtitle = media.artist.empty() ? media.identity : media.artist;
            activity.artUrl = media.artUrl;
            // Between recording (40) and agent control (30).
            activity.priority = 35;
            // Icon buttons: the shell's symbolic icons render regardless of
            // font glyph coverage.
            activity.actions = {
                {"⏮", "media-skip-backward-symbolic", "media-previous"},
                {media.playing ? "⏸" : "▶",
                 media.playing ? "media-playback-pause-symbolic" : "media-playback-start-symbolic",
                 media.playing ? "media-pause" : "media-play"},
                {"⏭", "media-skip-forward-symbolic", "media-next"},
            };
            updateActivity(std::move(activity));
        }
    }

    refreshPrivacy();

    // The collapsed pill's bell badge and DND moon (which also refreshes the
    // open idle hub's notification stack/toggles).
    refreshIdleBadge();
}

void Island::refreshPrivacy()
{
    if (!m_services)
        return;
    bool camera = false;
    bool microphone = false;
    for (const DeviceUser &user : m_services->deviceUsers()) {
        camera = camera || user.camera;
        microphone = microphone || user.microphone;
    }
    // Compare the subtitle, not just the on/off flag, so starting the second
    // sensor while the first already runs updates "Camera is active" to
    // "Camera and microphone are active".
    std::string privacySubtitle;
    if (camera && microphone)
        privacySubtitle = tr("Camera and microphone are active");
    else if (camera)
        privacySubtitle = tr("Camera is active");
    else if (microphone)
        privacySubtitle = tr("Microphone is active");
    if (privacySubtitle == m_lastPrivacySubtitle)
        return;
    m_lastPrivacySubtitle = privacySubtitle;
    if (privacySubtitle.empty()) {
        hideActivity("privacy");
        return;
    }
    IslandActivity activity;
    activity.id = "privacy";
    activity.category = IslandActivity::Category::CriticalAlert;
    activity.title = tr("Privacy");
    activity.subtitle = privacySubtitle;
    // The active sensors travel in the icon field so the view can draw the
    // real camera/microphone icons instead of a generic colour dot.
    activity.icon = camera && microphone ? "camera,microphone" : (camera ? "camera" : "microphone");
    // Below media (35) and recording (40), above the generic default.
    activity.priority = 25;
    updateActivity(std::move(activity));
}

void Island::showActivity(IslandActivity activity)
{
    if (activity.id.empty())
        return;
    // The concurrent registry: replace in place when the id is already shown,
    // otherwise add. The bar re-arbitrates by priority.
    const std::string activityId = activity.id;
    const IslandActivity::Attention attention = activity.attention;
    bool isNew = true;
    for (IslandActivity &existing : m_activities) {
        if (existing.id == activityId) {
            existing = std::move(activity);
            isNew = false;
            break;
        }
    }
    if (isNew)
        m_activities.push_back(std::move(activity));
    refreshSlots();
    // An activity that asks to be surfaced (a task that has run long enough,
    // a conflict, an error) auto-expands the island once. Routine updates
    // carry Attention::None and never do.
    if (attention != IslandActivity::Attention::None) {
        for (const IslandActivity &registered : m_activities) {
            if (registered.id == activityId) {
                maybePeek(registered);
                break;
            }
        }
    }
}

void Island::updateActivity(IslandActivity activity)
{
    showActivity(std::move(activity));
}

void Island::hideActivity(std::string id)
{
    // The idle clock is the baseline activity and must stay persistent: it
    // cannot be dismissed by Close, the D-Bus Hide method or an app.
    if (id == "clock")
        return;
    auto it = std::find_if(m_activities.begin(), m_activities.end(),
                           [&id](const IslandActivity &a) { return a.id == id; });
    if (it == m_activities.end())
        return;
    m_activities.erase(it);
    // Hiding the local timer also stops its countdown tick, so a Hide (via the
    // D-Bus API or an action) is a real stop: without this the next tick would
    // re-add the activity through updateActivity and undo the hide.
    if (id == "timer")
        m_timerTick.stop();
    if (id == m_current.id)
        m_transient = false;
    refreshSlots();
}

void Island::refreshSlots()
{
    m_slots = islandArbitrate(m_activities);
    // The focused activity (a secondary bubble opened from the bar) applies
    // only while expanded and only while it is still registered; otherwise
    // focus is dropped so the primary owns the pill and the actions again.
    if (m_focusedId.empty() || !m_expanded) {
        m_focusedId.clear();
    }
    const IslandActivity *focused = nullptr;
    if (!m_focusedId.empty()) {
        for (const auto &a : m_activities)
            if (a.id == m_focusedId)
                focused = &a;
        if (!focused)
            m_focusedId.clear();
    }
    if (!focused)
        focused = m_slots.primary;
    m_current = focused ? *focused : IslandActivity{};
    // Keep the clock+date chip fed from the clock activity while a task runs:
    // the clock no longer gets a bar slot (the top bar shows the time), but the
    // island still shows it beside the running task.
    std::string clockText;
    for (const auto &a : m_activities) {
        if (a.id == "clock") {
            clockText = islandClockChipText(a.title);
            break;
        }
    }
    m_view->setClockText(clockText);
    m_view->setSlots(m_slots);
    m_view->setActivity(m_current, true);
    // While expanded, the expansion mode follows the registry: the idle hub
    // while only the clock runs, the primary's card once a task takes over.
    if (m_expanded) {
        if (m_focusedId.empty() && m_slots.primary && m_slots.primary->id == "clock") {
            if (m_view->expansion() != IslandExpansion::IdleHub)
                m_view->setExpansion(IslandExpansion::IdleHub);
            refreshHubData();
        } else if (m_view->expansion() == IslandExpansion::IdleHub) {
            m_view->setExpansion(IslandExpansion::Card);
        }
    }

    if (m_activities.empty()) {
        // Nothing left: glide the island out, then hide it.
        if (m_window->isShown()) {
            m_expanded = false;
            m_collapseTimer.stop();
            playPresence(1.0, 0.0);
        }
    } else if (m_islandEnabled) {
        if (!m_window->isShown()) {
            // The island appears: it springs in from a small, hidden state.
            m_expanded = false;
            m_view->setPresence(0.0);
            m_window->show();
            place();
            applyGlass();
            playPresence(0.0, 1.0);
        } else {
            // Already shown: a slot came or went, so the geometry may change.
            place();
            applyGlass();
        }
    }
    emitPropertiesChanged();
}

void Island::playPresence(double from, double to)
{
    m_presenceFrom = from;
    m_presenceTo = to;
    if (!m_presence) {
        m_presence = std::make_unique<ui::Animation>(m_view->window());
        m_presence->setDuration(std::chrono::milliseconds(300));
        m_presence->setEasing(ui::Animation::Easing::OutCubic);
        m_presence->onUpdate = [this](double t) {
            m_view->setPresence(m_presenceFrom + (m_presenceTo - m_presenceFrom) * t);
        };
        m_presence->onFinished = [this] {
            m_view->setPresence(m_presenceTo);
            // An exit ends by hiding the window; an entrance leaves it shown.
            if (m_presenceTo < 0.5)
                m_window->hide();
        };
    }
    m_view->setPresence(from);
    m_presence->stop();
    m_presence->start();
}

void Island::refreshIdleBadge()
{
    int unread = 0;
    if (hubNotifications)
        unread = int(hubNotifications().size());
    const bool dnd = m_services && m_services->doNotDisturb();
    m_view->setIdleBadge(unread, dnd);
    // The hub's notification stack (and DND toggle) mirrors the same source,
    // so a notification arriving/leaving while the hub is open updates it
    // live instead of waiting for the next reopen.
    if (m_expanded && m_view->expansion() == IslandExpansion::IdleHub)
        refreshHubData();
}

void Island::refreshHubData()
{
    IslandIdleHubData data;
    const base::DateTime now = base::DateTime::fromSecondsSinceEpoch(nowEpochMs() / 1000);
    data.todayYear = now.date.year;
    data.todayMonth = now.date.month;
    data.todayDay = now.date.day;
    // The displayed month: the navigated one, or this month before any visit.
    data.calYear = m_hubCalYear ? m_hubCalYear : data.todayYear;
    data.calMonth = m_hubCalMonth ? m_hubCalMonth : data.todayMonth;
    if (hubNotifications)
        data.notifications = hubNotifications();
    data.unreadCount = int(data.notifications.size());
    data.timerActive = m_timerTick.isActive();
    if (m_services) {
        data.doNotDisturb = m_services->doNotDisturb();
        for (const AudioOutput &output : m_services->outputs())
            data.audioOutputs.push_back({output.id, output.name, output.isDefault});
        data.batteryPercent = m_services->chargePercent();
        const std::string rawStatus = m_services->batteryStatus();
        data.batteryStatus = batteryStatusText(rawStatus);
        data.charging = rawStatus == "charging";
        data.onBattery = m_services->onBattery();
    }
    if (nightLightActive)
        data.nightLight = nightLightActive();
    m_view->setIdleHubData(data);
}

void Island::onHubToggle(const std::string &id)
{
    if (id == "dnd") {
        if (m_services)
            m_services->setDoNotDisturb(!m_services->doNotDisturb());
    } else if (id == "nightlight") {
        if (setNightLight) {
            const bool active = nightLightActive && nightLightActive();
            setNightLight(!active);
        }
    } else if (id == "timer") {
        if (m_timerTick.isActive()) {
            m_timerTick.stop();
            hideActivity("timer");
        } else {
            startLocalTimer();
        }
    } else if (id == "audio") {
        cycleAudioOutput();
    }
    refreshHubData();
}

void Island::cycleAudioOutput()
{
    if (!m_services)
        return;
    const std::vector<AudioOutput> outputs = m_services->outputs();
    if (outputs.size() < 2)
        return;
    size_t current = 0;
    for (size_t i = 0; i < outputs.size(); ++i) {
        if (outputs[i].isDefault) {
            current = i;
            break;
        }
    }
    // The pill cycles the default sink through PipeWire's outputs.
    m_services->setDefaultOutput(outputs[(current + 1) % outputs.size()].id);
}

void Island::startLocalTimer()
{
    m_timerEndMs = nowEpochMs() + 25 * 60 * 1000;
    updateActivity(makeTimerActivity(25 * 60 * 1000));
    m_timerTick.stop();
    m_timerTick.start();
}

void Island::setExpanded(bool expanded)
{
    if (expanded == m_expanded)
        return;
    m_expanded = expanded;
    m_peekTimer.stop();
    if (!expanded) {
        m_transient = false;
        // Collapsing drops any secondary-bubble focus, so the collapsed pill
        // and the next expansion show the primary activity again.
        m_focusedId.clear();
        if (m_slots.primary && m_current.id != m_slots.primary->id) {
            m_current = *m_slots.primary;
            m_view->setActivity(m_current, true);
        }
        // Collapsing resets the expansion mode, so the next expansion shows
        // the primary card by default — unless a slot callback picks another.
        m_view->setExpansion(IslandExpansion::Card);
    } else if (m_focusedId.empty() && m_slots.primary && m_slots.primary->id == "clock") {
        // Nothing is running: the idle hub (mini calendar, notification stack
        // and quick controls) replaces the primary card. Fill its data before
        // the geometry is computed so the dynamic width measures the real
        // toggle labels instead of a fallback.
        m_view->setExpansion(IslandExpansion::IdleHub);
        refreshHubData();
    }
    m_view->setExpanded(expanded, true);
    if (expanded) {
        // Take focus so Escape and outside clicks retract the card.
        m_window->window()->activate();
        if (m_levelHudKind) {
            // The level HUD's own 1.5 s timer owns its auto-hide.
            m_collapseTimer.stop();
        } else if (m_view->isHovered()) {
            m_collapseTimer.stop();
        } else {
            m_collapseTimer.start();
        }
    } else {
        m_collapseTimer.stop();
        if (m_levelHudKind) {
            // Collapsing the level HUD ends it; the next key shows it again.
            m_levelHudTimer.stop();
            m_levelHudKind.reset();
            hideActivity(kLevelHudId);
        }
    }
    emitPropertiesChanged();
}

void Island::maybePeek(const IslandActivity &activity)
{
    // Never steal the card from a user who is already looking at it, and
    // never peek while the island is disabled.
    if (!m_islandEnabled || m_expanded)
        return;
    if (m_view->isHovered())
        return;
    // If the peeked activity is not the primary (the user is watching
    // media), focus it so the expansion shows the file operation rather
    // than the media card.
    if (m_slots.primary && m_slots.primary->id != activity.id) {
        m_focusedId = activity.id;
        m_current = activity;
        m_view->setActivity(m_current, true);
        m_view->setExpansion(IslandExpansion::Compact);
    }
    setExpanded(true);
    m_transient = true;
    if (activity.attention == IslandActivity::Attention::Peek)
        m_peekTimer.start();
    // Interrupt leaves the collapse to the pointer/collapse timer like any
    // other expansion.
}

IslandState Island::state() const
{
    if (!m_window->isShown() || m_activities.empty())
        return IslandState::Hidden;
    if (m_transient)
        return IslandState::TransientAlert;
    if (m_expanded)
        return IslandState::Expanded;
    // Collapsed: a single activity is Compact, several the Split bar.
    return m_slots.visibleCount() > 1 ? IslandState::Split : IslandState::Compact;
}

void Island::place()
{
    // The island is an independent overlay anchored flush to the top edge of
    // the screen (y = 0), centred horizontally: zero top gap, zero notch hole.
    // The transparent top panel's exclusive zone is constant, so maximised
    // windows below never resize or shift. output({}) is primary.
    const Shell::Output *output = m_shell->output({});
    if (!output)
        return;
    const base::Rect screen = output->bounds;
    m_view->setAvailableWidth(screen.width());
    const int width = int(std::lround(m_geometry.width));
    const int height = int(std::lround(m_geometry.height));
    const double top = screen.y();
    m_window->setGeometry(base::Rect(int(std::lround(screen.x() + (screen.width() - width) / 2.0)),
                                     int(std::lround(top)),
                                     width,
                                     height));
    // The pointer input region follows the island as it morphs.
    updateInputRegion();
}

void Island::updateInputRegion()
{
    // The input region tracks the spring-interpolated shape every frame the
    // island morphs, so clicks outside the pill or card fall through to the
    // windows below rather than landing on the island's bounding box.
    const int width = int(std::lround(m_geometry.width));
    const int height = int(std::lround(m_geometry.height));
    if (width <= 0 || height <= 0) {
        m_window->setInputRegion(std::nullopt);
        return;
    }
    // Both states share the docked notch silhouette (flush top, concave
    // shoulders, rounded bottom), so the input region is always built from it.
    m_window->setInputRegion(islandInputRegion(base::Rect(0, 0, width, height), m_geometry.radius,
                                               true, IslandMetrics::kCollapsedShoulderRadius));
}

void Island::applyGlass()
{
    // The glass tint is derived from the IslandTheme's obsidian surface (the
    // module-local Pitaloka extension) so the blur matches the painted notch.
    const IslandTheme theme = islandTheme();
    render::GlassParams glass = popupGlass(theme.surface.r / 255.0, theme.surface.g / 255.0,
                                            theme.surface.b / 255.0, 0.62);
    const int width = int(std::lround(m_geometry.width));
    const int height = int(std::lround(m_geometry.height));
    // Hand the compositor the island's actual docked silhouette (flush top,
    // concave shoulders, rounded bottom) as the blur/glass shape. Left empty,
    // the compositor falls back to a rounded rectangle, whose shadow, outline
    // and glass lobe peek out past the docked shape at the top corners.
    const ui::Path shape = buildDockedIslandPath(m_geometry.width, m_geometry.height,
                                                 IslandMetrics::kDockPanelHeight, m_geometry.radius,
                                                 IslandMetrics::kExpandedShoulderRadius);
    m_window->setBackgroundBlur(base::Rect(0, 0, width, height), int(std::lround(m_geometry.radius)),
                                glass, shape);
}

void Island::actionTaken(const std::string &id)
{
    // Copy the id: hiding or rebuilding the activity can replace the action
    // callback that passed it, leaving the reference dangling.
    const std::string actionId = id;
    if (m_current.id.empty())
        return;
    if (actionId == "close") {
        // The clock is the persistent baseline; its close action is ignored.
        if (m_current.id != "clock") {
            const std::string activityId = m_current.id;
            hideActivity(activityId);
            if (onActivityAction)
                onActivityAction(activityId, actionId);
        }
        return;
    }
    // The media controls drive the session's media service; its `changed`
    // comes back through onServicesChanged and refreshes the pill.
    if (m_services && m_current.id == "media") {
        if (actionId == "media-previous") {
            m_services->mediaPrevious();
        } else if (actionId == "media-play") {
            m_services->mediaPlay();
            // Reflect the intent on the next event-loop turn; some players
            // (notably a Flatpak Chromium over its D-Bus proxy) emit the status
            // change late, and without this the button keeps the old command
            // and a second click sends Pause again instead of resuming.
            m_playbackOptimisticValue = true;
            m_playbackOptimisticTimer.start();
        } else if (actionId == "media-pause") {
            m_services->mediaPause();
            m_playbackOptimisticValue = false;
            m_playbackOptimisticTimer.start();
        } else if (actionId == "media-next") {
            m_services->mediaNext();
        }
    }
    if (onActivityAction)
        onActivityAction(m_current.id, actionId);
    if (m_service)
        m_service->emitSignal("ActionTaken", m_current.id, actionId);
}

void Island::applyOptimisticPlayback(bool playing)
{
    // Keep the scrubber where the 1 s estimator/poll has advanced it in the
    // view; the registry copy still holds the position from the last rebuild.
    const double livePosition = m_view->activity().position;
    for (IslandActivity &activity : m_activities) {
        if (activity.id != "media")
            continue;
        activity.wantsFrames = playing;
        // The middle action is the play/pause toggle (previous, toggle, next).
        for (size_t i = 0; i < activity.actions.size(); ++i) {
            IslandActivity::Action &action = activity.actions[i];
            if (action.id != "media-play" && action.id != "media-pause")
                continue;
            action.id = playing ? "media-pause" : "media-play";
            action.icon = playing ? "media-playback-pause-symbolic"
                                  : "media-playback-start-symbolic";
            action.label = playing ? "\xE2\x8F\xB8" : "\xE2\x96\xB6";
            break;
        }
        activity.position = activity.length > 0
                ? std::clamp(livePosition, 0.0, activity.length)
                : std::max(0.0, livePosition);
        activity.progress = activity.length > 0
                ? IslandActivity::clampPercent(activity.position / activity.length * 100.0)
                : 0.0;
        break;
    }
    // Rebuild the card from the mutated activity so the toggle's bound
    // callback carries the new command id for the very next click.
    refreshSlots();
}

void Island::emitPropertiesChanged()
{
    if (m_service)
        m_service->emitPropertiesChanged({"Active", "Expanded"});
}

} // namespace bayu::shell