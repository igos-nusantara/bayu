// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/island/island.h"

#include <algorithm>
#include <cmath>

#include "base/dbus.h"
#include "base/i18n.h"
#include "base/locale.h"
#include "base/logging.h"
#include "base/region.h"
#include "base/settings.h"
#include "core/main_loop.h"
#include "shell/common/file_thread.h"
#include "shell/controlcenter/control_center_services.h"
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

// A rounded-rectangle pointer input region, built as horizontal bands: the
// island's hit area follows its shape, so clicks past the rounded edges fall
// through to the windows below. Mirrors the dock's rounded region.
static base::Region islandInputRegion(const base::Rect &rect, double radius)
{
    base::Region region;
    radius = std::min(radius, std::min(double(rect.width()), double(rect.height())) / 2.0);
    for (int y = 0; y < rect.height(); ++y) {
        const double centre = y + 0.5;
        const double dy = centre < radius
                ? radius - centre
                : (centre > rect.height() - radius ? centre - (rect.height() - radius) : 0);
        const double inset = dy > 0 ? radius - std::sqrt(std::max(0.0, radius * radius - dy * dy)) : 0;
        const int left = int(std::lround(inset));
        if (rect.width() - 2 * left > 0)
            region |= base::Rect(rect.x() + left, rect.y() + y, rect.width() - 2 * left, 1);
    }
    return region;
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
    activity.title =
        base::Locale::system().toString(base::DateTime::fromSecondsSinceEpoch(seconds).time,
                                        base::Locale::FormatType::Short);
    // Below every task (privacy 25, agent 30, media 35, recording 40).
    activity.priority = 5;
    return activity;
}

Island::Island(Shell *shell, std::string settingsPath)
    : m_shell(shell)
    , m_settingsPath(std::move(settingsPath))
    , m_collapseTimer(core::mainLoop())
    , m_clockTimer(core::mainLoop())
{
    // The Settings > Desktop toggle, read now like the status bar's layout:
    // the island only shows while Shell/Island is on.
    m_islandEnabled = base::Settings(m_settingsPath).boolValue("Shell/Island", true);

    // The Notification role: an activity overlay that stacks above ordinary
    // windows and may take the keyboard, so Escape collapses it. (The Osd role
    // would refuse activation, leaving Escape unreachable.)
    m_window = std::make_unique<ShellWindow>(shell, wm::WindowRole::Notification);
    m_window->setFocusPolicy(wm::FocusPolicy::Normal);
    auto view = std::make_unique<IslandView>();
    m_view = view.get();
    m_window->setContentView(std::move(view));

    m_view->onGeometryChanged = [this](const IslandGeometry &geometry) {
        m_geometry = geometry;
        place();
        applyGlass();
    };
    m_view->onHoverChanged = [this](bool hovered) {
        if (!m_expanded) {
            if (hovered)
                setExpanded(true);
            return;
        }
        // Expanded: the collapse counts from the last hover change.
        m_collapseTimer.start();
    };
    m_view->onPressed = [this] { setExpanded(!m_expanded); };
    m_view->onActionTaken = [this](const std::string &id) { actionTaken(id); };
    // A scrubber press seeks the player to that fraction of the track.
    m_view->onSeek = [this](double fraction) {
        if (m_services && m_current.length > 0)
            m_services->mediaSeek(fraction * m_current.length);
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
    m_view->onOverflowTaken = [this] {
        m_view->setExpansion(IslandExpansion::Drawer);
        setExpanded(true);
    };

    // Escape collapses the expanded island, as the shell's other overlays.
    m_window->window()->addShortcut(ui::NoModifier, ui::key::Escape, [this] { setExpanded(false); });

    m_collapseTimer.setSingleShot(true);
    m_collapseTimer.setInterval(kCollapseDelay);
    m_collapseTimer.onTimeout = [this] { setExpanded(false); };

    m_subscriptions.push_back(m_shell->outputsChanged.connect([this] {
        if (m_window->isShown())
            place();
    }));

    // The idle clock baseline: the island always shows something useful, never
    // a blank bar. It sits below every task's priority, so a running activity
    // takes the primary slot and the clock falls back to secondary or overflow.
    m_activities.push_back(makeClockActivity());
    m_clockTimer.setSingleShot(false);
    m_clockTimer.setInterval(std::chrono::seconds(30));
    m_clockTimer.onTimeout = [this] { updateActivity(makeClockActivity()); };
    m_clockTimer.start();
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
        if (IslandActivity::fromVariantMap(activity, parsed))
            showActivity(std::move(parsed));
    });
    object->addMethod("Update", [this](dbus::VariantMap activity) {
        IslandActivity parsed;
        if (IslandActivity::fromVariantMap(activity, parsed))
            updateActivity(std::move(parsed));
    });
    object->addMethod("Hide", [this](std::string id) { hideActivity(std::move(id)); });
    // The Settings > Desktop toggle: turn the island on or off. It writes
    // Shell/Island so the choice survives the session.
    object->addMethod("SetEnabled", [this](bool enabled) { setIslandEnabled(enabled); });
    object->addProperty("Active", [this] { return m_current.toVariantMap(); });
    object->addProperty("Expanded", [this] { return m_expanded; });
    object->addProperty("Enabled", [this] { return m_islandEnabled; });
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
}

void Island::onServicesChanged()
{
    if (!m_services)
        return;

    // Media: mirror the MPRIS state as a media activity. `changed` also fires
    // for volume, Wi-Fi and the rest, so an unchanged media state is skipped.
    const MediaState media = m_services->media();
    if (media != m_lastMedia) {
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
            activity.position = media.position;
            activity.length = media.length;
            activity.progress =
                media.length > 0 ? IslandActivity::clampPercent(media.position / media.length * 100.0) : 0.0;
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

    // Privacy: a microphone or camera active shows the micro-dot indicator,
    // which takes the bar's rank-3 slot.
    const bool privacyActive = m_services->cameraEnabled() || m_services->microphoneEnabled();
    if (privacyActive != m_lastPrivacyActive) {
        m_lastPrivacyActive = privacyActive;
        if (privacyActive) {
            const bool camera = m_services->cameraEnabled();
            const bool mic = m_services->microphoneEnabled();
            IslandActivity activity;
            activity.id = "privacy";
            activity.category = IslandActivity::Category::CriticalAlert;
            activity.title = tr("Privacy");
            activity.subtitle = camera && mic
                ? tr("Camera and microphone are active")
                : (camera ? tr("Camera is active") : tr("Microphone is active"));
            // Below media (35) and recording (40), above the generic default.
            activity.priority = 25;
            updateActivity(std::move(activity));
        } else {
            hideActivity("privacy");
        }
    }
}

void Island::showActivity(IslandActivity activity)
{
    if (activity.id.empty())
        return;
    // The concurrent registry: replace in place when the id is already shown,
    // otherwise add. The bar re-arbitrates by priority.
    for (IslandActivity &existing : m_activities) {
        if (existing.id == activity.id) {
            existing = std::move(activity);
            refreshSlots();
            return;
        }
    }
    m_activities.push_back(std::move(activity));
    refreshSlots();
}

void Island::updateActivity(IslandActivity activity)
{
    showActivity(std::move(activity));
}

void Island::hideActivity(std::string id)
{
    auto it = std::find_if(m_activities.begin(), m_activities.end(),
                           [&id](const IslandActivity &a) { return a.id == id; });
    if (it == m_activities.end())
        return;
    m_activities.erase(it);
    refreshSlots();
}

void Island::refreshSlots()
{
    m_slots = islandArbitrate(m_activities);
    // The focused activity if it is still registered, else the primary.
    const IslandActivity *focused = nullptr;
    if (!m_focusedId.empty()) {
        for (const auto &a : m_activities)
            if (a.id == m_focusedId)
                focused = &a;
    }
    if (!focused)
        focused = m_slots.primary;
    m_current = focused ? *focused : IslandActivity{};
    m_view->setSlots(m_slots);
    m_view->setActivity(m_current, true);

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

void Island::setExpanded(bool expanded)
{
    if (expanded == m_expanded)
        return;
    m_expanded = expanded;
    if (!expanded)
        // Collapsing resets the expansion mode, so the next expansion shows
        // the primary card by default — unless a slot callback picks another.
        m_view->setExpansion(IslandExpansion::Card);
    m_view->setExpanded(expanded, true);
    if (expanded)
        m_collapseTimer.start();
    else
        m_collapseTimer.stop();
    emitPropertiesChanged();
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
    // The island docks into the top-centre of the primary output's top panel:
    // collapsed it sits flush inside the panel, expanded it springs down out
    // of the panel's bottom edge. The panel's exclusive zone is untouched, so
    // maximised windows below never resize or shift. output({}) is primary.
    const Shell::Output *output = m_shell->output({});
    if (!output)
        return;
    const base::Rect screen = output->bounds;
    const int width = int(std::lround(m_geometry.width));
    const int height = int(std::lround(m_geometry.height));
    // Centred horizontally; vertically, centred in the panel while it fits
    // inside it, flush with the screen's top once it protrudes below.
    const double top = screen.y() + std::max(0.0, (IslandMetrics::kDockPanelHeight - height) / 2.0);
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
    m_window->setInputRegion(islandInputRegion(base::Rect(0, 0, width, height), m_geometry.radius));
}

void Island::applyGlass()
{
    // The glassmorphism base: a dark, translucent backdrop blur. The view
    // paints the notch-shaped dark tint and luminous border over it, so the
    // blurred desktop shows through for the frosted-glass look.
    render::GlassParams glass = popupGlass(0.07, 0.07, 0.08, 0.55);
    m_window->setBackgroundBlur(
            base::Rect(0, 0, int(std::lround(m_geometry.width)), int(std::lround(m_geometry.height))),
            int(std::lround(m_geometry.radius)),
            glass);
}

void Island::actionTaken(const std::string &id)
{
    if (m_current.id.empty())
        return;
    if (id == "close") {
        hideActivity(m_current.id);
        return;
    }
    // The media controls drive the session's media service; its `changed`
    // comes back through onServicesChanged and refreshes the pill.
    if (m_services && m_current.id == "media") {
        if (id == "media-previous")
            m_services->mediaPrevious();
        else if (id == "media-play")
            m_services->mediaPlay();
        else if (id == "media-pause")
            m_services->mediaPause();
        else if (id == "media-next")
            m_services->mediaNext();
    }
    if (m_service)
        m_service->emitSignal("ActionTaken", m_current.id, id);
}

void Island::emitPropertiesChanged()
{
    if (m_service)
        m_service->emitPropertiesChanged({"Active", "Expanded"});
}

} // namespace bayu::shell