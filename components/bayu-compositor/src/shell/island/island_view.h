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
#include "shell/island/island_activity.h"
#include "shell/island/island_spring.h"
#include "shell/island/island_style.h"
#include "ui/frame_client.h"
#include "ui/label.h"
#include "ui/view.h"

namespace bayu::ui {
class Label;
class ImageView;
}

namespace bayu::shell {

// Steps the island's expansion on the window's frames, the way
// ui::Animation steps an eased one: it ticks only while the spring moves
// and stops ticking at rest, so an idle island costs nothing. One spring
// for the whole morph keeps the shape cohesive — the view interpolates
// width, height and radius from this single progress. The spring is the
// scroller's model (semi-implicit Euler, frame-rate independent); the
// tuning is the island's (island_spring.h).
class IslandMorph : public ui::FrameClient
{
public:
    explicit IslandMorph(ui::Window *window);

    // Springs the expansion progress toward 0 (collapsed pill) or 1
    // (expanded card), from wherever the spring is.
    void morphTo(double progress);
    // Jumps to the progress with no animation.
    void snap(double progress);
    double progress() const { return m_progress.position(); }

    // The progress each tick, and once when the spring rests.
    std::function<void(double)> onUpdate;
    std::function<void()> onSettled;

protected:
    void tick(uint64_t frameTimeNs) override;

private:
    IslandSpring m_progress;
    uint64_t m_lastNs = 0;
};

// Steps the collapsed bar's elastic gap. The gap between the bar's slots is
// a spring: when the bar's composition changes — a task joins or leaves —
// the view kicks it from a compressed or stretched position and it springs
// to its rest, gliding the slots apart or together with the island's spring
// feel instead of snapping. Because the bar's width is built from the gap,
// the whole bar breathes with it. Ticks only while the spring is in flight,
// so an idle bar costs nothing (the same discipline as IslandMorph).
class IslandGap : public ui::FrameClient
{
public:
    explicit IslandGap(ui::Window *window) : ui::FrameClient(window) {}

    // Kicks the gap from `from` toward its rest (IslandMetrics::kElasticGap)
    // and starts ticking until the spring settles.
    void kick(double from);
    // The gap's current position, in pixels.
    double position() const { return m_gap.position(); }

    // Called each tick and once when the spring rests, so the view
    // recomputes its geometry and relayouts.
    std::function<void()> onGap;

    void start() { startTicking(); }
    void stop() { stopTicking(); }

protected:
    void tick(uint64_t frameTimeNs) override;

private:
    IslandSpring m_gap{IslandMetrics::kElasticGap};
    uint64_t m_lastNs = 0;
};

// Steps the collapsed notch's hover breath: a subtle elastic 1.5 px expansion
// while the pointer is over the collapsed bar, damped with the island's
// spring model. Hover never expands the island; it only gives this cue.
class IslandBreath : public ui::FrameClient
{
public:
    explicit IslandBreath(ui::Window *window);

    void setHovered(bool hovered);
    double position() const { return m_breath.position(); }
    bool atRest() const { return m_breath.atRest(); }

    std::function<void()> onBreath;

protected:
    void tick(uint64_t frameTimeNs) override;

private:
    IslandSpring m_breath{0.0, 4.0, 0.85};
    uint64_t m_lastNs = 0;
};

// One action pill of the expanded card: a rounded rect with its label,
// the ink over the fill by the island's contrast rule. Taken on release.
class IslandActionView : public ui::View
{
public:
    explicit IslandActionView(std::string label = {});

    void setLabel(std::string label);
    // The fill's packed 0xRRGGBB; the label's ink follows it.
    void setFill(uint32_t rgb);
    // A round icon button (the media controls): a circle of `diameter` with
    // the glyph centred and a luminous ring, instead of the label-sized pill.
    void setCircular(bool circular, double diameter = 36);
    // The primary control (play/pause): a dark glass disc with a luminous
    // gradient ring. The secondary controls (skip) are transparent with a
    // subtle hover disc. Defaults to false.
    void setPrimary(bool primary);
    // An SVG icon file drawn in place of the label. The media controls use the
    // shell's symbolic icons rather than font glyphs, whose coverage varies by
    // font (the play/pause/skip glyphs are missing from many).
    void setIconFile(std::string file);

    // The button's visual style. Pill (default) is the label-sized capsule the
    // media controls use; Card and Toggle are the idle hub's rounded-rectangle
    // surfaces (10 px / 12 px corners, translucent fill + hairline border);
    // Ghost is a borderless text button (a subtle pill only on hover).
    enum class Style { Pill, Card, Toggle, Ghost };
    void setStyle(Style style);
    // Whether a Toggle-style button is on: lit with its cyan accent fill and a
    // glowing accent border instead of the resting translucent surface.
    void setActive(bool active);
    // The crisp 16 px vector icon a Toggle-style button draws at its left, so
    // no tile is text-only.
    enum class ToggleIcon { None, Moon, Sun, Stopwatch, Speaker };
    void setToggleIcon(ToggleIcon icon);
    // The label's natural (single-line) size, so the island can size a tile to
    // its text instead of breaking words mid-string.
    ui::SizeF labelSize() const;

    // A circular button's vector chevron: -1 points left, +1 points right
    // (0 draws none). Used by the idle hub's month navigation.
    void setChevron(int direction);

    // Taken on release; the island decides what it means.
    std::function<void()> onTaken;

    bool acceptsFocus() const override { return isEnabled() && isVisible(); }
    bool acceptsPointer() const override { return true; }
    ui::SizeF sizeHint() const override;

protected:
    bool keyPress(const ui::KeyEvent &event) override;
    void focusIn(ui::FocusReason reason) override;
    void focusOut() override;
    void paint(ui::Painter &painter) override;
    void layout() override;
    void pointerPress(const ui::PointerEvent &event) override;
    void pointerRelease(const ui::PointerEvent &event) override;
    void hoverChanged() override;

private:
    // Draws the Toggle-style button's 16 px vector icon centred at (cx, cy),
    // in `ink`: a crescent, a sun, a stopwatch or a speaker with sound waves.
    void paintToggleIcon(ui::Painter &painter, double cx, double cy, const ui::Color &ink) const;

    ui::Label *m_label = nullptr;
    uint32_t m_fill = 0x1A1A1A;
    bool m_circular = false;
    double m_diameter = 36;
    bool m_primary = false;
    std::string m_iconFile;
    bool m_pressed = false;
    Style m_style = Style::Pill;
    bool m_active = false;
    ToggleIcon m_toggleIcon = ToggleIcon::None;
    int m_chevron = 0;
};

// Steps the media visualizer while the activity wants continuous frames: it
// ticks the window's frames and calls onPulse, so an animated visualizer or
// equalizer redraws only while it is actually moving. An idle island never
// starts it, costing nothing.
class IslandPulse : public ui::FrameClient
{
public:
    explicit IslandPulse(ui::Window *window) : ui::FrameClient(window) {}

    // Called each frame the pulse ticks, with the seconds since the last.
    std::function<void(double)> onPulse;

    // FrameClient's ticking controls are protected; these are the public
    // handles IslandView uses to run or idle the pulse.
    void start() { startTicking(); }
    void stop() { stopTicking(); }

protected:
    void tick(uint64_t frameTimeNs) override
    {
        if (!onPulse)
            return;
        if (!m_lastNs) {
            m_lastNs = frameTimeNs;
            return;
        }
        const double dt = double(frameTimeNs - m_lastNs) / 1e9;
        m_lastNs = frameTimeNs;
        onPulse(dt);
    }

private:
    uint64_t m_lastNs = 0;
};

// One notification row of the idle hub's stack: the sending app's icon, its
// title and body preview, and a short time ("12:15").
struct IslandHubNotification
{
    std::string appIcon; // an icon name or a local file
    std::string title;
    std::string body;
    std::string timeText;
};

// A PipeWire audio output of the idle hub's quick controls.
struct IslandHubAudioOutput
{
    uint32_t id = 0;
    std::string name;
    bool isDefault = false;
};

// The data the idle hub draws: the calendar's month and today, the
// notification stack, and the quick-control states. The Island fills it from
// the session's services; the view only renders it, so the hub stays pure
// view data with no service dependency in the view.
struct IslandIdleHubData
{
    // The calendar's displayed month (1-12) and today, for the highlight.
    int calYear = 0;
    int calMonth = 12;
    int todayYear = 0;
    int todayMonth = 0;
    int todayDay = 0;

    std::vector<IslandHubNotification> notifications;
    int unreadCount = 0;

    // The quick toggles' states.
    bool doNotDisturb = false;
    bool nightLight = false;
    bool timerActive = false;
    std::vector<IslandHubAudioOutput> audioOutputs;

    // The bottom status row (UPower).
    int batteryPercent = 0;
    std::string batteryStatus; // e.g. "Mengisi" (charging)
    bool onBattery = false;
    bool charging = false; // drives the battery glyph's fill and lightning bolt
};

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
    // The expanded media card has no sine-wave visualizer; kept empty for
    // the existing hit-zone query so callers can assert it is inert.
    ui::RectF visualizerRect() const { return m_visualizerRect; }
    // Advances a media card's scrubber and timestamps in place — the light
    // per-second update while a track plays, without rebuilding the content
    // (MPRIS Position ticks do not otherwise reach the island).
    void updateScrubber(double position, double length);

    // The output width the idle hub must fit inside (0 = unknown/wide).
    void setAvailableWidth(double width);
    // The collapsed bar's arbitrated slots (Rule of 2 + Overflow): the primary
    // pill, the secondary bubble, the privacy dot and the overflow cluster.
    void setSlots(const IslandSlots &slots);
    const IslandSlots &slots() const { return m_slots; }
    // The collapsed notch's task composition (media, download, copy, …).
    const IslandBarPlan &barPlan() const { return m_barPlan; }
    // The collapsed overflow pill's hit rect (empty when nothing overflows).
    ui::RectF overflowRect() const { return m_barOverflowRect; }

    void setClockText(const std::string &text);
    const std::string &clockText() const { return m_clockText; }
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

    // The idle hub's data (calendar month, notification stack, quick-control
    // states); the Island fills it from the session's services.
    void setIdleHubData(const IslandIdleHubData &data);
    const IslandIdleHubData &idleHubData() const { return m_hubData; }
    // The collapsed idle pill's notification furniture: the unread count (the
    // glowing badge on the bell) and whether Do Not Disturb is on (the bell
    // becomes a crescent moon).
    void setIdleBadge(int unreadCount, bool dndActive);
    // The idle hub's interactions, out of the view:
    std::function<void()> onCalendarPrev;   // "<" — the previous month
    std::function<void()> onCalendarNext;   // ">" — the next month
    std::function<void(const std::string &)> onHubToggle; // "dnd", "nightlight", "timer" or an audio id
    std::function<void(const std::string &)> onNotificationTaken; // a row index, or "clear"

protected:
    void paint(ui::Painter &painter) override;
    void layout() override;
    bool acceptsPointer() const override { return true; }
    void pointerPress(const ui::PointerEvent &event) override;
    void pointerRelease(const ui::PointerEvent &event) override;
    void pointerMove(const ui::PointerEvent &event) override;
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
    bool onLevelHud(const ui::PointerEvent &event) const;
    // The collapsed bar's layout: the primary pill, secondary bubble, privacy
    // dot and overflow cluster, with spring elastic gaps.
    void layoutBar(double p);
    // The Quick Status Drawer's layout: a stacked list of the overflow tasks.
    void layoutDrawer(double p);
    // The idle hub's layout: the three columns (calendar, notifications,
    // quick controls) within the expanded card.
    void layoutIdleHub(double p);
    // The idle hub's dynamic width: the calendar and the notification stack
    // take comfortable fixed columns, while the quick controls size to their
    // longest label so each tile's text fits on one line. Shared by the
    // geometry, the layout and the painted column seams so they agree.
    double m_availableWidth = 0;
    void idleHubColumnWidths(double &col1W, double &col2W, double &col3W) const;
    double idleHubWidth() const;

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
    // The expanded media card's compact active-task rows (downloads / file
    // copies stacked under the playback controls).
    std::vector<IslandBarItem> m_expandedTaskItems;
    std::vector<ui::RectF> m_expandedTaskRings;
    std::vector<ui::RectF> m_expandedTaskBars;
    ui::RectF m_expandedTaskDivider;
    std::vector<ui::Label *> m_taskTitles;
    std::vector<ui::Label *> m_taskPercents;
    // The persistent clock+date chip beside a running task (collapsed pill,
    // compact card and expanded card), so the time never disappears while
    // something is running.
    ui::Label *m_clock = nullptr;
    std::string m_clockText;
    ui::SizeF m_clockSize;
    ui::RectF m_clockRect;
    // The idle pill's two-tier clock (State 01): date over time.
    ui::Label *m_idleDate = nullptr;
    ui::Label *m_idleTime = nullptr;
    ui::SizeF m_idleDateSize;
    ui::SizeF m_idleTimeSize;
    ui::RectF m_secondaryRect;
    ui::RectF m_privacyRect;
    // The Quick Status Drawer's stacked rows, one label per overflow task.
    std::vector<ui::Label *> m_drawerRows;
    // The idle hub's data and views (State 02): a mini calendar, a
    // notification stack and quick toggles + a battery row. Created once and
    // re-laid-out per setIdleHubData / morph.
    IslandIdleHubData m_hubData;
    // The collapsed idle pill's badge state (State 01): the unread count and
    // the Do Not Disturb flag. The count renders in a small label over the
    // amber badge disc painted in paint().
    int m_unreadCount = 0;
    bool m_dndActive = false;
    ui::Label *m_hubBadgeLabel = nullptr;
    ui::Label *m_hubMonth = nullptr;             // "DESEMBER 2026"
    IslandActionView *m_hubCalPrev = nullptr;    // "<"
    IslandActionView *m_hubCalNext = nullptr;    // ">"
    std::vector<ui::Label *> m_hubWeekdays;      // 7 single-letter headers
    std::vector<ui::Label *> m_hubDates;         // 42 date cells
    ui::Label *m_hubFooter = nullptr;            // "Hari ini: …"
    ui::Label *m_hubNotifHeader = nullptr;       // "PEMBERITAHUAN (N)"
    ui::Label *m_hubQuickHeader = nullptr;       // "KONTROL CEPAT"
    IslandActionView *m_hubClearAll = nullptr;   // "Hapus Semua"
    std::vector<ui::Label *> m_hubNotifTitles;   // row titles
    std::vector<ui::Label *> m_hubNotifTimes;    // row times
    ui::Label *m_hubNotifEmpty = nullptr;        // empty-state label
    std::vector<IslandActionView *> m_hubToggles; // 4 quick toggles
    ui::Label *m_hubBattery = nullptr;           // battery status row
    // The notification rows: a clickable pill behind each row's icon, title,
    // time and body preview; and the mini calendar's today cell's index.
    std::vector<IslandActionView *> m_hubNotifRows;
    std::vector<ui::Label *> m_hubNotifBodies;
    std::vector<ui::ImageView *> m_hubNotifIcons;
    int m_hubTodayCell = -1;
    // Measurements cached in rebuildContent, so layout() during a morph
    // costs no text measuring.
    ui::SizeF m_titleSize;
    // The collapsed title's 13 px measurement, separate from the expanded
    // card's 16 px measurement.
    ui::SizeF m_barTitleSize;
    bool m_titleCompact = true;
    // The collapsed pill's visible title width: the full title unless the bar
    // would exceed kMaxCollapsedWidth, in which case the remainder scrolls.
    double m_collapsedTitleWidth = 0;
    ui::SizeF m_eyebrowSize;
    ui::SizeF m_secondarySize;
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
};

} // namespace bayu::shell

#endif // BAYU_SHELL_ISLAND_ISLAND_VIEW_H_