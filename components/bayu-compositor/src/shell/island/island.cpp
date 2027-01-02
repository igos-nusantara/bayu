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
int64_t nowEpochMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

// The local timer activity for `remainingMs` left of its 25 minutes: a
// progress activity counting down, started from the idle hub's quick controls.
IslandActivity makeTimerActivity(int64_t remainingMs)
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
    m_view->onDismiss = [this] { setExpanded(false); };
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
    // The idle hub's media scrubber.
    m_view->onHubSeek = [this](double fraction) {
        const double length = m_view->idleHubData().mediaLength;
        if (!m_services || length <= 0)
            return;
        const double position = std::clamp(fraction, 0.0, 1.0) * length;
        m_services->mediaSeek(position);
        m_lastRealPosition = position;
        m_positionAnchor = std::chrono::steady_clock::now();
        m_lastPolledPosition = position;
        refreshHubData();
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
    // The Hub Grid pill opens the idle hub even while tasks are running, so
    // the calendar / notifications / quick controls stay one click away.
    m_view->onOpenHub = [this] {
        m_focusedId.clear();
        m_view->setExpansion(IslandExpansion::IdleHub);
        refreshHubData();
        if (!m_expanded)
            setExpanded(true);
    };
    // A drawer row opens that activity as the focused card; its inline action
    // cancels/dismisses only that activity and leaves the drawer open when
    // other activities remain.
    m_view->onDrawerRowTaken = [this](const std::string &id) {
        for (const IslandActivity &activity : m_activities) {
            if (activity.id != id)
                continue;
            m_focusedId = id;
            m_current = activity;
            m_view->setActivity(m_current, true);
            m_view->setExpansion(IslandExpansion::Card);
            if (!m_expanded)
                setExpanded(true);
            return;
        }
    };
    m_view->onDrawerRowActionTaken = [this](const std::string &id, const std::string &actionId) {
        actionTakenFor(id, actionId);
    };
    // The Ringkasan tab's live-task pills cancel through the same dispatcher.
    m_view->onHubTaskAction = [this](const std::string &id, const std::string &actionId) {
        actionTakenFor(id, actionId);
    };

    // Escape collapses the expanded island, as the shell's other overlays.
    m_window->window()->addShortcut(ui::NoModifier, ui::key::Escape, [this] { setExpanded(false); });
    // Clicking outside the island's input region (or anywhere outside the
    // expanded card) moves focus away: retract back to the collapsed notch.
    m_window->window()->onActiveChanged = [this] {
        if (islandDismissesOnFocusLoss(m_expanded, m_levelHudKind.has_value(),
                                        m_window->window()->isActive()))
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
        auto rowOf = [](const std::string &value) { return std::atoi(value.c_str()); };
        const auto rows = hubNotifications ? hubNotifications() : std::vector<IslandHubNotification>{};
        if (action == "clear") {
            if (hubClearNotifications)
                hubClearNotifications();
        } else if (action.rfind("cleargroup:", 0) == 0) {
            const int row = rowOf(action.substr(11));
            if (row >= 0 && size_t(row) < rows.size() && hubDismissNotification) {
                const std::string key = islandHubNotificationKey(rows[size_t(row)]);
                for (int i = int(rows.size()) - 1; i >= 0; --i) {
                    if (islandHubNotificationKey(rows[size_t(i)]) == key)
                        hubDismissNotification(i);
                }
            }
        } else if (action.rfind("clear:", 0) == 0) {
            const int row = rowOf(action.substr(6));
            if (row >= 0 && hubDismissNotification)
                hubDismissNotification(row);
        } else if (action.rfind("open:", 0) == 0) {
            const int row = rowOf(action.substr(5));
            if (row >= 0) {
                if (hubActivateNotification)
                    hubActivateNotification(row);
                else if (hubDismissNotification)
                    hubDismissNotification(row);
            }
        } else {
            const int row = rowOf(action);
            if (row >= 0) {
                if (hubActivateNotification)
                    hubActivateNotification(row);
                else if (hubDismissNotification)
                    hubDismissNotification(row);
            }
        }
        refreshHubData();
    };

    // The recording card's live elapsed timer (MM:SS in the subtitle).
    m_recordingTick.setSingleShot(false);
    m_recordingTick.setInterval(std::chrono::seconds(1));
    m_recordingTick.onTimeout = [this] {
        if (m_recordingStartMs <= 0)
            return;
        const double elapsed = std::max(0.0, double(nowEpochMs() - m_recordingStartMs) / 1000.0);
        for (const IslandActivity &activity : m_activities) {
            if (activity.id != "recording")
                continue;
            IslandActivity updated = activity;
            updated.position = elapsed;
            updateActivity(std::move(updated));
            break;
        }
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
    m_view->setMaxExpandedHeight(screen.height());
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

void Island::emitPropertiesChanged()
{
    if (m_service)
        m_service->emitPropertiesChanged({"Active", "Expanded"});
}

} // namespace bayu::shell