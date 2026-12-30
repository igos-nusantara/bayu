// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/island/island.h"

#include <algorithm>
#include <cmath>

#include "base/dbus.h"
#include "base/i18n.h"
#include "base/logging.h"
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

Island::Island(Shell *shell, std::string settingsPath)
    : m_shell(shell)
    , m_settingsPath(std::move(settingsPath))
    , m_collapseTimer(core::mainLoop())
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

    // Escape collapses the expanded island, as the shell's other overlays.
    m_window->window()->addShortcut(ui::NoModifier, ui::key::Escape, [this] { setExpanded(false); });

    m_collapseTimer.setSingleShot(true);
    m_collapseTimer.setInterval(kCollapseDelay);
    m_collapseTimer.onTimeout = [this] { setExpanded(false); };

    m_subscriptions.push_back(m_shell->outputsChanged.connect([this] {
        if (m_window->isShown())
            place();
    }));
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
        // Bring the island back with the activity it was showing, if any.
        if (!m_window->isShown() && !m_current.id.empty()) {
            IslandActivity activity = m_current;
            present(std::move(activity));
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
    const MediaState media = m_services->media();
    // Skip a no-op: `changed` also fires for volume, Wi-Fi and the rest, and
    // the media state may be unchanged, so the pill need not be rebuilt.
    if (media == m_lastMedia)
        return;
    m_lastMedia = media;
    if (!media.hasPlayer) {
        hideActivity("media");
        return;
    }
    IslandActivity activity;
    activity.id = "media";
    activity.category = IslandActivity::Category::Media;
    // The media card always carries a scrubber; the position and length fill
    // it (and the elapsed/remaining timestamps) when the player reports its
    // track length. Without a length, the track shows empty (indeterminate).
    activity.kind = IslandActivity::Kind::Progress;
    activity.position = media.position;
    activity.length = media.length;
    activity.progress =
        media.length > 0 ? IslandActivity::clampPercent(media.position / media.length * 100.0) : 0.0;
    // The visualizer and equalizer animate only while the music plays; a
    // paused player idles the frame pulse, costing nothing.
    activity.wantsFrames = media.playing;
    activity.title = media.title.empty() ? std::string(tr("Now playing")) : media.title;
    activity.subtitle = media.artist.empty() ? media.identity : media.artist;
    // The cover art, shown as a rounded square in the card; the view resolves
    // a file:// URL or a bare path to a local file.
    activity.artUrl = media.artUrl;
    // Between recording (40) and agent control (30): the music is the
    // island's headline, but a recording or an agent takes over.
    activity.priority = 35;
    // Icon buttons: the shell's symbolic icons render regardless of font
    // glyph coverage, with the play/pause one the glowing centre.
    activity.actions = {
        {"⏮", "media-skip-backward-symbolic", "media-previous"},
        {media.playing ? "⏸" : "▶",
         media.playing ? "media-playback-pause-symbolic" : "media-playback-start-symbolic",
         media.playing ? "media-pause" : "media-play"},
        {"⏭", "media-skip-forward-symbolic", "media-next"},
    };
    // updateActivity shows it if absent, or refreshes it in place if current
    // or queued, so repeated `changed` signals do not pile activities up.
    updateActivity(std::move(activity));
}

void Island::showActivity(IslandActivity activity)
{
    if (!m_current.id.empty() && activity.id == m_current.id) {
        updateActivity(std::move(activity));
        return;
    }
    if (m_current.id.empty()) {
        present(std::move(activity));
        return;
    }
    // Queued by priority: before the first activity that ranks no higher.
    auto it = m_queue.begin();
    while (it != m_queue.end() && it->priority >= activity.priority)
        ++it;
    m_queue.insert(it, std::move(activity));
    emitPropertiesChanged();
}

void Island::updateActivity(IslandActivity activity)
{
    if (m_current.id == activity.id) {
        m_current = std::move(activity);
        m_view->setActivity(m_current, true);
        if (m_window->isShown())
            place();
        emitPropertiesChanged();
        return;
    }
    for (IslandActivity &queued : m_queue) {
        if (queued.id == activity.id) {
            queued = std::move(activity);
            return;
        }
    }
    showActivity(std::move(activity));
}

void Island::hideActivity(std::string id)
{
    if (m_current.id == id) {
        m_current = IslandActivity{};
        m_expanded = false;
        m_collapseTimer.stop();
        advanceQueue();
        emitPropertiesChanged();
        return;
    }
    for (auto it = m_queue.begin(); it != m_queue.end(); ++it) {
        if (it->id == id) {
            m_queue.erase(it);
            return;
        }
    }
}

void Island::advanceQueue()
{
    if (!m_queue.empty()) {
        present(std::move(m_queue.front()));
        m_queue.pop_front();
        return;
    }
    // Nothing left: glide the island out, then hide it.
    playPresence(1.0, 0.0);
}

void Island::present(IslandActivity activity)
{
    m_current = std::move(activity);
    m_expanded = false;
    // The island appears at rest: the first activity snaps, the next ones
    // glide (updateActivity).
    m_view->setActivity(m_current, false);
    place();
    applyGlass();
    // The Settings > Desktop toggle: while it is off the island stays hidden,
    // but the activity is still tracked so re-enabling can show it.
    if (!m_islandEnabled)
        return;
    m_window->show();
    // …and springs in: it fades and scales up from a small, hidden state.
    playPresence(0.0, 1.0);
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
    m_view->setExpanded(expanded, true);
    if (expanded)
        m_collapseTimer.start();
    else
        m_collapseTimer.stop();
    emitPropertiesChanged();
}

IslandState Island::state() const
{
    // Split mode and transient alerts are wired in later increments; until
    // then the island is Hidden, Compact or Expanded.
    if (!m_window->isShown() || m_current.id.empty())
        return IslandState::Hidden;
    if (m_transient)
        return IslandState::TransientAlert;
    if (m_splitActive)
        return IslandState::Split;
    return m_expanded ? IslandState::Expanded : IslandState::Compact;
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