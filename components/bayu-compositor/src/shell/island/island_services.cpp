// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/island/island.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include "base/i18n.h"
#include "base/locale.h"
#include "shell/controlcenter/control_center_services.h"
#include "base/dbus.h"
#include "shell/downloads/downloads_monitor.h"
#include "shell/fileops/file_operations_monitor.h"
#include "shell/island/island_theme.h"
#include "shell/island/island_theme.h"
#include "shell/island/island_view.h"
#include "shell/notification/notification_models.h"
#include "shell/notification/notification_ui.h"
#include "shell/notification/notifications.h"
#include "shell/osd/osd.h"
#include "shell/screenshot/screen_capture.h"
#include "shell/shell_window.h"
#include "shell/updates/update_monitor.h"
#include "ui/animation.h"
#include "ui/theme.h"

namespace bayu::shell {

using bayu::i18n::tr;

// The bell-badge subscriptions (rowsInserted/rowsRemoved/modelReset), held by
// the Shell as a component so they die with the island's dependencies.
class IslandMonitorSubscriptions : public Component
{
public:
    IslandMonitorSubscriptions(Island *island, NotificationHistory &history)
    {
        m_subscriptions.push_back(history.rowsInserted.connect(
            [island](int, int) { island->refreshIdleBadge(); }));
        m_subscriptions.push_back(history.rowsRemoved.connect(
            [island](int, int) { island->refreshIdleBadge(); }));
        m_subscriptions.push_back(history.modelReset.connect(
            [island] { island->refreshIdleBadge(); }));
    }

private:
    std::vector<base::Subscription> m_subscriptions;
};

// --- Island: external services, data wiring & actions ---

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
        bool running = false;
        double elapsed = 0;
        for (const IslandActivity &activity : m_activities) {
            if (activity.id == "recording") {
                running = true;
                elapsed = activity.position;
                break;
            }
        }
        if (!running || m_recordingStartMs <= 0) {
            m_recordingStartMs = nowEpochMs();
            elapsed = 0;
        }
        IslandActivity activity;
        activity.id = "recording";
        activity.kind = IslandActivity::Kind::Status;
        activity.title = tr("Recording screen");
        activity.subtitle = tr("Bayu screen recorder");
        activity.priority = 40;
        activity.accent = kRecordingColor; // the mockup's recording coral
        activity.position = elapsed;
        activity.actions = {{tr("Stop"), "", "stop"}};
        showActivity(std::move(activity));
        m_recordingTick.stop();
        m_recordingTick.start();
    } else {
        m_recordingTick.stop();
        m_recordingStartMs = 0;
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
    std::vector<std::string> cameraUsers;
    std::vector<std::string> microphoneUsers;
    for (const DeviceUser &user : m_services->deviceUsers()) {
        camera = camera || user.camera;
        microphone = microphone || user.microphone;
        if (user.camera && !user.name.empty())
            cameraUsers.push_back(user.name);
        if (user.microphone && !user.name.empty())
            microphoneUsers.push_back(user.name);
    }
    // Compare the subtitle and the per-sensor app lists, so adding an app or
    // starting the second sensor refreshes the card.
    std::string privacySubtitle;
    if (camera && microphone)
        privacySubtitle = tr("Camera and microphone are active");
    else if (camera)
        privacySubtitle = tr("Camera is active");
    else if (microphone)
        privacySubtitle = tr("Microphone is active");
    auto join = [](const std::vector<std::string> &names) {
        std::string out;
        for (const std::string &name : names) {
            if (!out.empty())
                out += ",";
            out += name;
        }
        return out;
    };
    const std::string privacyKey = privacySubtitle + "|" + join(cameraUsers) + "|"
                                 + join(microphoneUsers);
    if (privacyKey == m_lastPrivacySubtitle)
        return;
    m_lastPrivacySubtitle = privacyKey;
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
    activity.cameraUsers = std::move(cameraUsers);
    activity.microphoneUsers = std::move(microphoneUsers);
    // Below media (35) and recording (40), above the generic default.
    activity.priority = 25;
    updateActivity(std::move(activity));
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
        const bool hubPrimary = m_slots.primary
                && (m_slots.primary->id == "clock"
                    || (m_slots.primary->id == "timer"
                        && m_view->expansion() == IslandExpansion::IdleHub));
        if (m_focusedId.empty() && hubPrimary) {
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
    if (data.timerActive) {
        const double remaining = std::max(0.0, (m_timerEndMs - nowEpochMs()) / 1000.0);
        data.timerText = islandFormatTime(remaining);
    }
    // The top utility bar's clock group, in the session's locale.
    data.clockTime = base::Locale::system().toString(now, "HH:mm");
    data.clockDate = base::Locale::system().toString(now, "EEE d MMM");
    // The active tab; the Island owns it (the hub's tab clicks land here).
    data.tab = m_hubTab;
    // The Ringkasan tab's Now Playing module, from the mirrored MPRIS media.
    const MediaState media = m_services ? m_services->media() : MediaState{};
    if (media.hasPlayer) {
        data.mediaTitle = media.title.empty() ? std::string(tr("Now playing")) : media.title;
        data.mediaArtist = media.artist.empty() ? media.identity : media.artist;
        data.mediaArtUrl = media.artUrl;
        data.mediaPlaying = media.playing;
        data.mediaLength = std::max(0.0, media.length);
        data.mediaPosition = media.length > 0
                ? std::clamp(m_lastPolledPosition >= 0 ? m_lastPolledPosition : media.position, 0.0,
                             media.length)
                : std::max(0.0, media.position);
    }
    // The live-task strip: downloads, file copies and recording (the focus
    // timer lives in the top bar's countdown pill, not the strip).
    for (const IslandActivity &activity : m_activities) {
        if (activity.id == "clock" || activity.id == "timer"
            || activity.id.rfind("privacy", 0) == 0)
            continue;
        IslandHubLiveTask task;
        task.id = activity.id;
        task.title = activity.title.empty() ? activity.id : activity.title;
        task.progress = std::clamp(activity.progress, 0.0, 100.0);
        task.recording = activity.id == "recording";
        task.position = activity.position;
        if (!activity.actions.empty()) {
            task.actionId = activity.actions.front().id;
            task.actionLabel = activity.actions.front().label;
        }
        data.liveTasks.push_back(std::move(task));
    }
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
    if (id.rfind("tab:", 0) == 0) {
        m_hubTab = idleHubTabFromId(id.substr(4));
        refreshHubData();
        return;
    }
    if (id.rfind("media-", 0) == 0 && m_services) {
        if (id == "media-prev") {
            m_services->mediaPrevious();
        } else if (id == "media-next") {
            m_services->mediaNext();
        } else if (id == "media-play") {
            const bool playing = m_services->media().playing;
            if (playing) {
                m_services->mediaPause();
                m_playbackOptimisticValue = false;
            } else {
                m_services->mediaPlay();
                m_playbackOptimisticValue = true;
            }
            m_playbackOptimisticTimer.start();
            applyOptimisticPlayback(m_playbackOptimisticValue);
        }
        refreshHubData();
        return;
    }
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

void Island::actionTaken(const std::string &id)
{
    // Copy the id: hiding or rebuilding the activity can replace the action
    // callback that passed it, leaving the reference dangling.
    const std::string actionId = id;
    if (m_current.id.empty())
        return;
    actionTakenFor(m_current.id, actionId);
}

void Island::actionTakenFor(const std::string &activityId, const std::string &actionId)
{
    if (activityId.empty())
        return;
    if (activityId == "recording" && actionId == "stop") {
        if (stopRecording)
            stopRecording();
        setRecording(false);
        if (onActivityAction)
            onActivityAction(activityId, actionId);
        if (m_service)
            m_service->emitSignal("ActionTaken", activityId, actionId);
        return;
    }
    if (actionId == "close") {
        // The clock is the persistent baseline; its close action is ignored.
        if (activityId != "clock") {
            hideActivity(activityId);
            if (onActivityAction)
                onActivityAction(activityId, actionId);
        }
        return;
    }
    // The media controls drive the session's media service; its `changed`
    // comes back through onServicesChanged and refreshes the pill.
    if (m_services && activityId == "media") {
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
        onActivityAction(activityId, actionId);
    if (m_service)
        m_service->emitSignal("ActionTaken", activityId, actionId);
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

// --- Island: shell-side monitor wiring (moved out of compositor_shell.cpp) ---

Island::Monitors Island::attachMonitors(Shell *shell, Island *island, NotificationUi *notifications,
                                        ScreenCapture *screenshot, Osd *osd, UpdateMonitor *updates,
                                        const std::string &settingsPath)
{
    Monitors monitors;
    base::dbus::Connection *bus = shell->bus();

    // The file manager's operations (copy/move/delete/archive) as island live
    // activities, with a Cancel action wired back to the task.
    monitors.fileOperations = std::make_unique<FileOperationsMonitor>(bus);
    monitors.fileOperations->showActivity = [island](const IslandActivity &activity) {
        island->showActivity(activity);
    };
    monitors.fileOperations->hideActivity = [island](const std::string &id) { island->hideActivity(id); };
    // Downloads registered over org.bayu.Downloads (and the system update
    // download) as island live activities, with a Cancel action wired back.
    monitors.downloads = std::make_unique<DownloadsMonitor>(bus);
    monitors.downloads->showActivity = [island](const IslandActivity &activity) {
        island->showActivity(activity);
    };
    monitors.downloads->hideActivity = [island](const std::string &id) { island->hideActivity(id); };
    island->onActivityAction = [fileOperations = monitors.fileOperations.get(),
                                downloads = monitors.downloads.get()](const std::string &activityId,
                                                                      const std::string &actionId) {
        if (downloads->handleAction(activityId, actionId))
            return true;
        return fileOperations->handleAction(activityId, actionId);
    };

    // The collapsed pill's bell badge follows the notification history.
    auto &history = notifications->notifications().history();
    shell->addComponent(std::make_unique<IslandMonitorSubscriptions>(island, history));

    // The internal triggers, as the status bar's stop buttons.
    island->stopRecording = [screenshot] { screenshot->stopRecording(); };
    island->setRecording(screenshot->isRecording());
    monitors.recordingSub = screenshot->recordingChanged.connect(
            [island, screenshot] { island->setRecording(screenshot->isRecording()); });
    island->setLevelSource(osd);

    // The system update download shows on the island's download card.
    monitors.updates.reset(updates);
    auto updateDownloadId = std::make_shared<std::string>();
    monitors.updates->downloadProgress = [downloads = monitors.downloads.get(),
                                          updateDownloadId](const std::string &package, int percentage) {
        base::dbus::VariantMap properties;
        properties["name"] = package;
        properties["progress"] = double(std::clamp(percentage, 0, 100));
        if (updateDownloadId->empty())
            *updateDownloadId = downloads->create(properties);
        else
            downloads->update(*updateDownloadId, properties);
    };
    monitors.updates->downloadFinished = [downloads = monitors.downloads.get(), updateDownloadId](
                                                 bool success, bool canceled, const std::string &error) {
        if (updateDownloadId->empty())
            return;
        downloads->finish(*updateDownloadId, canceled, canceled || success ? std::string() : error);
        updateDownloadId->clear();
    };
    monitors.downloads->onCancelRequested = [updates = monitors.updates.get(),
                                             updateDownloadId](const std::string &id) {
        if (!updateDownloadId->empty() && *updateDownloadId == id)
            updates->cancelDownload();
    };
    return monitors;
}

void Island::startMonitors(Monitors &monitors, Island *island)
{
    // A development instance must not take the session's services over.
    if (!island->m_shell->compositor())
        return;
    monitors.updates->registerService();
    monitors.updates->start();
    monitors.fileOperations->start();
    monitors.downloads->registerService();
}

} // namespace bayu::shell
