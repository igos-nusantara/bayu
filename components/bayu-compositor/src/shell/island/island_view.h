// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_ISLAND_ISLAND_VIEW_H_
#define BAYU_SHELL_ISLAND_ISLAND_VIEW_H_

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "base/timer.h"
#include "shell/island/island_action_view.h"
#include "shell/island/island_anim.h"
#include "shell/island/island_idle_hub.h"
#include "shell/island/island_activity.h"
#include "shell/island/island_spring.h"
#include "shell/island/island_style.h"
#include "ui/frame_client.h"
#include "ui/label.h"
#include "ui/theme.h"
#include "ui/view.h"

namespace bayu::ui {
class Label;
class ImageView;
}

namespace bayu::shell {

// What the expanded island shows: the focused activity's rich card, a
// compact card for the secondary activity, the idle hub (calendar,
// notifications & quick controls) when nothing is running, or the Quick
// Status Drawer aggregating the overflow cluster's tasks.
enum class IslandExpansion {
    Card,    // the focused activity's rich card (the primary)
    Compact, // the focused secondary activity's compact card
    IdleHub, // the idle hub: mini calendar, notification stack & quick toggles
    Drawer,  // the Quick Status Drawer (the overflow tasks)
};

// The title's marquee label, which edge-fades its own glyphs while scrolling.
class MarqueeLabel;

// The island's surface: the pill and the card. It paints the icon and the
// progress track, holds the text and the action pills, and hears the
// pointer and the hover; what the island does with them is the Island's.
class IslandView : public ui::View
{
public:
    IslandView();
    ~IslandView() override;

    // The activity to show, rebuilding the content; `animate` glides the
    // geometry to it instead of snapping.
    void setActivity(const IslandActivity &activity, bool animate);
    const IslandActivity &activity() const { return m_activity; }

    // The current scrubber track rect in view coordinates (empty when the
    // activity has no scrubber). Lets tests and automation target the bar.
    ui::RectF scrubberRect() const { return m_progressRect; }
    // The expanded media card's 20x13 equalizer rect (empty when not media).
    ui::RectF mediaEqRect() const { return m_mediaEqRect; }
    // The expanded recording card's 24x13 equalizer rect.
    ui::RectF recordingEqRect() const { return m_recordingEqRect; }
    // The title label's laid-out slot (the media card ellipsis viewport).
    ui::RectF titleRect() const { return m_titleClip ? m_titleClip->geometry() : ui::RectF{}; }
    ui::RectF iconRect() const { return m_iconRect; }
    ui::RectF subtitleRect() const { return m_subtitle ? m_subtitle->geometry() : ui::RectF{}; }
    ui::RectF percentRect() const { return m_progress ? m_progress->geometry() : ui::RectF{}; }
    ui::RectF closeRect() const { return m_close ? m_close->geometry() : ui::RectF{}; }
    ui::RectF footerInfoRect() const
    {
        return m_progressRemaining ? m_progressRemaining->geometry() : ui::RectF{};
    }
    std::string heroMetricText() const { return m_progress ? m_progress->text() : std::string(); }
    std::string footerInfoText() const
    {
        return m_progressRemaining ? m_progressRemaining->text() : std::string();
    }
    // The expanded media card has no sine-wave visualizer; kept empty for
    // the existing hit-zone query so callers can assert it is inert.
    ui::RectF visualizerRect() const { return m_visualizerRect; }
    // Advances a media card's scrubber and timestamps in place — the light
    // per-second update while a track plays, without rebuilding the content
    // (MPRIS Position ticks do not otherwise reach the island).
    void updateScrubber(double position, double length);

    // The output width the idle hub must fit inside (0 = unknown/wide).
    void setAvailableWidth(double width);
    // The output height the expanded hub may occupy (0 = unbounded), so the
    // 740 × 310 hub shrinks on short displays instead of overflowing.
    void setMaxExpandedHeight(double height) { m_maxExpandedHeight = height; }
    // The collapsed bar's arbitrated slots (Rule of 2 + Overflow): the primary
    // pill, the secondary bubble, the privacy dot and the overflow cluster.
    void setSlots(const IslandSlots &slots);
    const IslandSlots &slots() const { return m_slots; }
    // The collapsed notch's task composition (media, download, copy, …).
    const IslandBarPlan &barPlan() const { return m_barPlan; }
    // The collapsed overflow pill's hit rect (empty when nothing overflows).
    ui::RectF overflowRect() const { return m_barOverflowRect; }
    // The Hub Grid pill's hit rect at the collapsed bar's right end (empty
    // while the bar shows no task).
    ui::RectF hubGridRect() const { return m_hubGridRect; }
    // The vertical divider between the wide media chip and the next module.
    ui::RectF barDividerRect() const { return m_barDividerRect; }

    void setClockText(const std::string &text);
    const std::string &clockText() const { return m_clockText; }
    // The idle pill's two clock tiers: the date (carrying the middot
    // separator) and the time.
    std::string idleDateText() const { return m_idleDate->text(); }
    std::string idleSeparatorText() const { return m_idleDot->text(); }
    std::string idleTimeText() const { return m_idleTime->text(); }
    // Their laid-out rects, so the equal gaps around the separator can be
    // verified.
    ui::RectF idleDateRect() const { return m_idleDate->geometry(); }
    ui::RectF idleSeparatorRect() const { return m_idleDot->geometry(); }
    ui::RectF idleTimeRect() const { return m_idleTime->geometry(); }
    // The clock+date chip and the collapsed multi-task modules, exposed so
    // tests can verify simultaneous multi-task rendering without overlap.
    ui::RectF clockRect() const { return m_clockRect; }
    const std::vector<ui::RectF> &barChips() const { return m_barChips; }
    const std::vector<ui::RectF> &barIcons() const { return m_barIcons; }
    const std::vector<ui::RectF> &barRings() const { return m_barRings; }
    ui::RectF barWaveRect() const { return m_barWaveRect; }
    ui::RectF barOverflowRect() const { return m_barOverflowRect; }
    const std::vector<ui::RectF> &expandedTaskRings() const { return m_expandedTaskRings; }

    // Collapsed (the bar) or expanded (the card or drawer).
    void setExpanded(bool expanded, bool animate);
    bool expanded() const { return m_expanded; }
    // What the expanded island shows; the Island sets it (a card for the
    // primary or secondary slot, the drawer for the overflow cluster, the
    // idle hub when nothing is running).
    void setExpansion(IslandExpansion expansion);
    IslandExpansion expansion() const { return m_expansion; }
    // The geometry drawn now, during a morph.
    const IslandGeometry &drawnGeometry() const { return m_drawn; }
    // Entrance/exit: presence 0 (hidden, small) to 1 (shown, full) — the
    // island fades and scales in on show and out on hide.
    void setPresence(double presence);

    // The island's decisions, out of the view.
    std::function<void(const IslandGeometry &)> onGeometryChanged;
    std::function<void(bool)> onHoverChanged;
    std::function<void()> onPressed;
    // Escape collapses the expanded card/idle hub/drawer back to the bar.
    std::function<void()> onDismiss;
    std::function<void(const std::string &)> onActionTaken;
    // The scrubber: taken with the fraction (0..1) of the track pressed.
    std::function<void(double)> onSeek;
    // The level HUD's track: taken with the fraction (0..1) dragged.
    std::function<void(double)> onLevelChanged;
    // Whether a level HUD drag is in progress (so its auto-hide waits).
    bool isAdjustingLevel() const { return m_adjustingLevel; }
    // The level HUD's track rect (empty when the activity is not a level HUD),
    // so tests and automation can target it.
    ui::RectF levelHudRect() const { return m_activity.levelHud ? m_progressRect : ui::RectF{}; }
    // The collapsed bar's secondary bubble, privacy icons and overflow cluster,
    // taken on click: the former focuses a compact card, the privacy icons
    // focus the privacy card, the latter opens the drawer.
    std::function<void()> onSecondaryTaken;
    std::function<void()> onPrivacyTaken;
    std::function<void()> onOverflowTaken;
    // The Hub Grid pill opens the idle hub even while tasks are running.
    std::function<void()> onOpenHub;
    // The Quick Status Drawer: a row press focuses that activity's card, its
    // inline action button cancels/dismisses that activity only.
    std::function<void(const std::string &activityId)> onDrawerRowTaken;
    std::function<void(const std::string &activityId, const std::string &actionId)> onDrawerRowActionTaken;

    // Laid-out drawer / privacy-card targets, exposed for hit tests and tests.
    const std::vector<ui::RectF> &drawerRowRects() const { return m_drawerRowRects; }
    const std::vector<ui::RectF> &drawerActionRects() const { return m_drawerActionRects; }
    const std::vector<ui::Color> &drawerRowColors() const { return m_drawerRowColors; }
    ui::RectF drawerTitleRect() const
    {
        return m_drawerTitle ? m_drawerTitle->geometry() : ui::RectF{};
    }
    ui::RectF drawerCloseRect() const
    {
        return m_drawerClose ? m_drawerClose->geometry() : ui::RectF{};
    }
    std::string drawerTitleText() const
    {
        return m_drawerTitle ? m_drawerTitle->text() : std::string();
    }
    std::vector<std::string> drawerRowIds() const { return m_drawerIds; }
    const std::vector<ui::RectF> &privacyRowRects() const { return m_privacyRowRects; }
    const std::vector<ui::Color> &privacyRowColors() const { return m_privacyRowColors; }
    std::string privacyDetailText(bool camera) const;
    ui::RectF privacyNameRect(bool camera) const
    {
        const size_t i = camera ? 0 : 1;
        return i < m_privacyNames.size() ? m_privacyNames[i]->geometry() : ui::RectF{};
    }
    ui::RectF privacyDetailRect(bool camera) const
    {
        const size_t i = camera ? 0 : 1;
        return i < m_privacyDetails.size() ? m_privacyDetails[i]->geometry() : ui::RectF{};
    }
    ui::RectF privacyStatusRect(bool camera) const
    {
        const size_t i = camera ? 0 : 1;
        return i < m_privacyStatuses.size() ? m_privacyStatuses[i]->geometry() : ui::RectF{};
    }
    std::string subtitleText() const { return m_subtitle ? m_subtitle->text() : std::string(); }

    // The idle hub's data (calendar month, notification stack, quick-control
    // states); the Island fills it from the session's services.
    void setIdleHubData(const IslandIdleHubData &data);
    const IslandIdleHubData &idleHubData() const { return m_idleHub.data(); }
    const IslandIdleHub &idleHub() const { return m_idleHub; }
    IslandIdleHub &idleHub() { return m_idleHub; }
    // The collapsed idle pill's badge state (State 01): the unread count and
    // the Do Not Disturb flag, rendered in paint() over the amber badge disc.
    int m_unreadCount = 0;
    bool m_dndActive = false;
    // The collapsed idle pill's notification furniture: the unread count (the
    // glowing badge on the bell) and whether Do Not Disturb is on (the bell
    // becomes a crescent moon).
    void setIdleBadge(int unreadCount, bool dndActive);
    // The idle hub's interactions, out of the view:
    std::function<void()> onCalendarPrev;   // "<" — the previous month
    std::function<void()> onCalendarNext;   // ">" — the next month
    std::function<void(const std::string &)> onHubToggle; // dnd/nightlight/timer/audio/tab:*/media-*
    std::function<void(const std::string &)> onNotificationTaken; // "open:N", "clear:N", "cleargroup:N" or "clear"
    // A live-task row's cancel/stop: the activity id and its own action id.
    std::function<void(const std::string &, const std::string &)> onHubTaskAction;
    // The hub's media scrubber: fraction (0..1) of the track.
    std::function<void(double)> onHubSeek;

protected:
    void paint(ui::Painter &painter) override;
    void layout() override;
    bool acceptsPointer() const override { return true; }
    void pointerPress(const ui::PointerEvent &event) override;
    void pointerRelease(const ui::PointerEvent &event) override;
    void pointerMove(const ui::PointerEvent &event) override;
    bool scroll(const ui::ScrollEvent &event) override;
    bool keyPress(const ui::KeyEvent &event) override;
    void hoverChanged() override;

private:
    void rebuildContent();
    void computeGeometry();
    void updateGeometry(bool animate);
    // Rebuilds the collapsed multi-task composition from the arbitrated slots,
    // fitting it inside the screen width and folding extras into +N.
    void refreshBarPlan();
    // Active download / file-copy rows stacked under the expanded media card.
    size_t expandedTaskCount() const;
    double barChipWidth(const IslandBarItem &item) const;
    // Seeks on a press over the media scrubber, when the card has one.
    void seekAt(const ui::PointerEvent &event);
    bool onScrubber(const ui::PointerEvent &event) const;
    // Writes the level on a press or drag over the level HUD's track.
    void levelAt(const ui::PointerEvent &event);
    // Applies and reports a clamped level fraction (drag or wheel).
    void setLevelFraction(double fraction);
    void hubSeekAt(const ui::PointerEvent &event);
    bool onLevelHud(const ui::PointerEvent &event) const;
    // The collapsed bar's layout: the primary pill, secondary bubble, privacy
    // dot and overflow cluster, with spring elastic gaps.
    void layoutBar(double p);
    // The Quick Status Drawer's layout: a stacked list of the overflow tasks.
    void layoutDrawer(double p);
    // The idle hub's dynamic width: the calendar and the notification stack
    // take comfortable fixed columns, while the quick controls size to their
    // longest label so each tile's text fits on one line. Shared by the
    // geometry, the layout and the painted column seams so they agree.
    double m_availableWidth = 0;
    double m_maxExpandedHeight = 0;

    IslandActivity m_activity;
    IslandSlots m_slots;
    bool m_expanded = false;
    IslandExpansion m_expansion = IslandExpansion::Card;
    // A title too long for its visible viewport scrolls as a marquee. The
    // label sits inside a clipping child view (m_titleClip) sized to the
    // title's slot; the timer slides the full-width label within it a fraction
    // of a pixel per tick, so the text moves smoothly and its measured width
    // (m_titleSize) never feeds back into the pill/card geometry.
    void resetMarquee();
    void updateMarquee(double viewportWidth);
    base::Timer m_marqueeTimer;
    std::string m_marqueeText;
    double m_marqueeViewport = -1;
    double m_marqueeOffset = 0;
    int m_marqueeHold = 0;
    bool m_marqueeActive = false;
    IslandGeometry m_drawn;
    // The morph's two ends, and where the morph is now (0 collapsed, 1 expanded).
    IslandGeometry m_collapsedGeometry;
    IslandGeometry m_expandedGeometry;
    double m_morphProgress = 0;
    std::unique_ptr<IslandMorph> m_morph;
    // The bar's elastic gap between slots: a spring driven by IslandGap,
    // kicked whenever the bar's composition changes. Null until the window
    // exists; computeGeometry falls back to the rest gap without it.
    std::unique_ptr<IslandGap> m_gap;
    // The number of bar slots last seen by setSlots, so a composition change
    // can kick the gap spring.
    int m_shownCount = 0;

    // The content's views and what paint() needs from layout().
    ui::ImageView *m_art = nullptr;
    // The expanded media card's 1 px artwork hairline, drawn over the ImageView.
    ui::View *m_artFrame = nullptr;
    ui::Label *m_eyebrow = nullptr;
    // The title's clipping viewport: the label inside is full title width and
    // slides horizontally as the marquee; the viewport itself is positioned by
    // layout() and sized to the visible title slot.
    ui::View *m_titleClip = nullptr;
    MarqueeLabel *m_title = nullptr;
    ui::Label *m_subtitle = nullptr;
    ui::Label *m_progress = nullptr;
    // The scrubber's remaining-time timestamp, right of the elapsed one.
    ui::Label *m_progressRemaining = nullptr;
    IslandActionView *m_close = nullptr;
    std::vector<IslandActionView *> m_actions;
    // The collapsed bar's secondary bubble and overflow cluster; the bar's
    // per-slot hit rects (secondary, privacy dot, overflow) for pointer routing.
    ui::Label *m_secondary = nullptr;
    IslandActionView *m_overflow = nullptr;
    // The collapsed multi-task notch: the plan of task chips and the labels
    // that belong to the non-media chips (percentages / compact titles).
    IslandBarPlan m_barPlan;
    std::vector<ui::Label *> m_barLabels;
    std::vector<double> m_barLabelWidths;
    // Hover micro-feedback: the damped 1.5 px breath, never an expansion.
    std::unique_ptr<IslandBreath> m_breath;
    double m_breathValue = 0;
    // Layout results the collapsed paint pass uses for chips, rings, play-ring
    // fallback and waveform.
    std::vector<ui::RectF> m_barChips;
    std::vector<ui::RectF> m_barIcons;
    std::vector<ui::RectF> m_barRings;
    ui::RectF m_barWaveRect;
    ui::RectF m_barOverflowRect;
    // The vertical divider after the wide media chip and the Hub Grid pill at
    // the bar's right end.
    ui::RectF m_barDividerRect;
    ui::RectF m_hubGridRect;
    // The expanded media card's compact active-task rows (downloads / file
    // copies stacked under the playback controls).
    std::vector<IslandBarItem> m_expandedTaskItems;
    std::vector<ui::RectF> m_expandedTaskRings;
    std::vector<ui::RectF> m_expandedTaskBars;
    std::vector<ui::RectF> m_expandedTaskRows;
    ui::RectF m_expandedTaskDivider;
    ui::RectF m_mediaEqRect;
    ui::RectF m_recordingEqRect;
    std::vector<ui::Label *> m_taskTitles;
    std::vector<ui::Label *> m_taskPercents;
    // The persistent clock+date chip beside a running task (collapsed pill,
    // compact card and expanded card), so the time never disappears while
    // something is running.
    ui::Label *m_clock = nullptr;
    std::string m_clockText;
    ui::SizeF m_clockSize;
    ui::RectF m_clockRect;
    // The idle pill's two-tier clock (State 01): date over time, with the
    // middot separator as its own label so the gaps either side match.
    ui::Label *m_idleDate = nullptr;
    ui::Label *m_idleDot = nullptr;
    ui::Label *m_idleTime = nullptr;
    ui::SizeF m_idleDateSize;
    ui::SizeF m_idleDotSize;
    ui::SizeF m_idleTimeSize;
    ui::RectF m_secondaryRect;
    ui::RectF m_privacyRect;
    // The Overflow Drawer's header, empty state and per-row 20 px close
    // buttons, plus the ordered activity rows (title/subtitle labels).
    ui::Label *m_drawerTitle = nullptr;
    IslandActionView *m_drawerClose = nullptr;
    ui::Label *m_drawerEmpty = nullptr;
    std::vector<const IslandActivity *> m_drawerActivities;
    std::vector<ui::Label *> m_drawerRows;
    std::vector<ui::Label *> m_drawerSubtitles;
    std::vector<IslandActionView *> m_drawerCloseButtons;
    std::vector<std::string> m_drawerIds;
    std::vector<ui::RectF> m_drawerRowRects;
    std::vector<ui::RectF> m_drawerActionRects;
    std::vector<ui::Color> m_drawerRowColors;
    // The privacy card's per-sensor rows: label "Kamera"/"Mikrofon", the app
    // list line and the semantic status pill, indexed 0 = camera, 1 = mic.
    std::vector<ui::Label *> m_privacyNames;
    std::vector<ui::Label *> m_privacyDetails;
    std::vector<ui::Label *> m_privacyStatuses;
    std::vector<ui::RectF> m_privacyRowRects;
    std::vector<ui::Color> m_privacyRowColors;
    // The idle hub sub-component (State 02): owns the hub's child views,
    // data and layout.
    IslandIdleHub m_idleHub;
    // Measurements cached in rebuildContent, so layout() during a morph
    // costs no text measuring.
    ui::SizeF m_titleSize;
    // The collapsed title's 13 px measurement, separate from the expanded
    // card's 16 px measurement.
    ui::SizeF m_barTitleSize;
    bool m_titleCompact = true;
    // The dense media chip's title elides with an ellipsis instead of
    // scrolling, as its mockup chip does.
    bool m_barTitleElide = false;
    // The collapsed pill's visible title width: the full title unless the bar
    // would exceed kMaxCollapsedWidth, in which case the remainder scrolls.
    double m_collapsedTitleWidth = 0;
    ui::SizeF m_eyebrowSize;
    ui::SizeF m_secondarySize;
    ui::SizeF m_progressSize;
    std::vector<double> m_actionWidths;
    std::vector<double> m_actionHeights;
    ui::RectF m_iconRect;
    ui::RectF m_progressRect;
    // The expanded media card no longer has a visualizer; kept empty so the
    // hit-zone query stays inert.
    ui::RectF m_visualizerRect;
    // The collapsed pill's mini visualizer: a compact waveform beside a media
    // pill's title, fading out as the island expands into the card.
    ui::RectF m_miniVisRect;
    // The media visualizer: its animation phase and the pulse that advances
    // it while the activity wants continuous frames.
    double m_visualizerPhase = 0;
    std::unique_ptr<IslandPulse> m_pulse;
    // The animated play-ring fallback (media art absent or still loading): a
    // spring damps the ring's glow and spin to rest when paused, and its phase
    // drives the rotating gradient ring while the track plays.
    std::unique_ptr<IslandSpring> m_ringSpring;
    double m_ringPhase = 0;
    // True while a scrubber press is down, so the seek follows the drag.
    bool m_seeking = false;
    // The last fraction sent while scrubbing, so pointer noise over the same
    // fraction does not spam the player with duplicate seeks.
    double m_lastSeekFraction = -1;
    // The same for a level HUD drag: pressed, and the last fraction sent.
    bool m_adjustingLevel = false;
    double m_lastLevelFraction = -1;
    // The idle hub's media scrubber drag.
    bool m_seekingHub = false;
    double m_lastHubSeekFraction = -1;
};

} // namespace bayu::shell

#endif // BAYU_SHELL_ISLAND_ISLAND_VIEW_H_