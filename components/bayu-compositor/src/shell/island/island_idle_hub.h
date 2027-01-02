// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_ISLAND_ISLAND_IDLE_HUB_H_
#define BAYU_SHELL_ISLAND_ISLAND_IDLE_HUB_H_

#include <algorithm>
#include <cctype>
#include <functional>
#include <string>
#include <vector>

#include "shell/island/island_action_view.h"
#include "shell/island/island_style.h"
#include "shell/island/island_theme.h"
#include "ui/image_view.h"
#include "ui/label.h"
#include "ui/view.h"

namespace bayu::ui {
class Label;
class ImageView;
}

namespace bayu::shell {

// One notification row of the idle hub's stack: the sending app's icon, its
// title and body preview, and a short time ("12:15").
struct IslandHubNotification
{
    std::string appIcon; // an icon name or a local file
    std::string title;
    std::string body;
    std::string timeText;
    std::string appName; // the grouping key when present (else the icon)
};

// One live task (download / file-copy / recording) of the Ringkasan tab's
// live-task strip; filled from the island's activity registry.
struct IslandHubLiveTask
{
    std::string id;
    std::string title;
    double progress = 0; // 0..100
    bool recording = false;
    // The recording's elapsed seconds, drawn as the row's "MM:SS" timer.
    double position = 0;
    // The activity's own first action ("stop", "close", ...), so the row's pill
    // cancels the task through the island's existing action dispatcher.
    std::string actionId;
    std::string actionLabel;
};

// The row's semantic ink from the mockup palette: recording coral, download
// cyan, every other transfer violet.
inline uint32_t islandLiveTaskAccent(const IslandHubLiveTask &task)
{
    if (task.recording)
        return kRecordingColor;
    return task.id.find("download") != std::string::npos ? kDownloadColor : kFileCopyColor;
}

// One notification group: the flat stack folded by app, preserving first-seen
// order. Pure data for tests and the grouped layout.
struct IslandHubNotifGroup
{
    std::string appIcon;
    std::string appName;
    std::vector<const IslandHubNotification *> items;
};

// The grouping key of one notification: the app name when the sender provides
// one, else the app icon (legacy callers only fill the icon).
inline std::string islandHubNotificationKey(const IslandHubNotification &notification)
{
    return notification.appName.empty() ? notification.appIcon : notification.appName;
}

// The Notifikasi tab's category pills.
enum class IslandHubNotifFilter { Semua, Pesan, Sistem };

// The category of one notification: a chat client's sender is a message, every
// other sender is a system notification.
// shortcut: the sender has no category field, so chat apps are recognised by
// name; give IslandHubNotification a category once the service provides one.
inline IslandHubNotifFilter islandHubNotificationFilter(const IslandHubNotification &notification)
{
    std::string key = islandHubNotificationKey(notification);
    std::transform(key.begin(), key.end(), key.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    for (const char *hint : {"pesan", "chat", "message", "telegram", "whatsapp", "signal",
                            "discord", "slack", "element", "matrix", "teams"}) {
        if (key.find(hint) != std::string::npos)
            return IslandHubNotifFilter::Pesan;
    }
    return IslandHubNotifFilter::Sistem;
}

// The groups a filter pill keeps; the items stay pointers into the hub's own
// stack, so a row still maps back to its notification index.
inline std::vector<IslandHubNotifGroup> islandFilterHubGroups(
        const std::vector<IslandHubNotifGroup> &groups, IslandHubNotifFilter filter)
{
    if (filter == IslandHubNotifFilter::Semua)
        return groups;
    std::vector<IslandHubNotifGroup> kept;
    for (const IslandHubNotifGroup &group : groups) {
        if (!group.items.empty() && islandHubNotificationFilter(*group.items.front()) == filter)
            kept.push_back(group);
    }
    return kept;
}

inline std::vector<IslandHubNotifGroup> islandGroupHubNotifications(
        const std::vector<IslandHubNotification> &notifications)
{
    std::vector<IslandHubNotifGroup> groups;
    for (const IslandHubNotification &notification : notifications) {
        const std::string key = islandHubNotificationKey(notification);
        IslandHubNotifGroup *group = nullptr;
        for (IslandHubNotifGroup &candidate : groups) {
            if (islandHubNotificationKey(*candidate.items.front()) == key) {
                group = &candidate;
                break;
            }
        }
        if (!group) {
            groups.push_back(IslandHubNotifGroup{notification.appIcon, {}, {}});
            group = &groups.back();
        }
        if (group->appName.empty())
            group->appName = notification.appName.empty() ? notification.title : notification.appName;
        group->items.push_back(&notification);
    }
    return groups;
}

// The next expanded group after clicking `groupIndex`: a single-item group
// never expands; clicking the open group collapses it; another expands it.
inline int islandToggleHubGroup(int expandedGroup, int groupIndex, size_t itemCount)
{
    if (groupIndex < 0 || itemCount <= 1)
        return expandedGroup;
    return expandedGroup == groupIndex ? -1 : groupIndex;
}

// The stack after clearing every notification in `groupKey`.
inline std::vector<IslandHubNotification> islandRemoveHubGroup(
        const std::vector<IslandHubNotification> &notifications, const std::string &groupKey)
{
    std::vector<IslandHubNotification> remaining;
    for (const IslandHubNotification &notification : notifications) {
        if (islandHubNotificationKey(notification) != groupKey)
            remaining.push_back(notification);
    }
    return remaining;
}

// A PipeWire audio output of the idle hub's quick controls.
struct IslandHubAudioOutput
{
    uint32_t id = 0;
    std::string name;
    bool isDefault = false;
};

// One row of the Kalender tab's agenda card: a short time and its title.
struct IslandHubAgendaItem
{
    std::string time;
    std::string title;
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
    // The Kalender tab's agenda rows (the v3 spec shows two example rows).
    std::vector<IslandHubAgendaItem> agendaItems;

    std::vector<IslandHubNotification> notifications;
    int unreadCount = 0;

    // The quick toggles' states.
    bool doNotDisturb = false;
    bool nightLight = false;
    bool timerActive = false;
    std::string timerText; // "MM:SS" while the focus timer runs
    std::vector<IslandHubAudioOutput> audioOutputs;

    // The topbar's battery pill (UPower).
    int batteryPercent = 0;
    std::string batteryStatus; // e.g. "Mengisi" (charging)
    bool onBattery = false;
    bool charging = false; // drives the battery glyph's fill and lightning bolt

    // The top utility bar's clock: time and the short date.
    std::string clockTime;
    std::string clockDate;

    // The active media player (MPRIS); empty title = no player, the tab
    // shows the clean idle placeholder.
    std::string mediaTitle;
    std::string mediaArtist;
    std::string mediaArtUrl;
    bool mediaPlaying = false;
    double mediaPosition = 0;
    double mediaLength = 0;

    // The live-task strip (downloads / file copies / recording), max 2 rows.
    std::vector<IslandHubLiveTask> liveTasks;

    // The active tab; the Island owns it, the hub only renders it.
    IdleHubTab tab = IdleHubTab::Ringkasan;
};

// The idle hub sub-component (State 02): a 44 px top utility bar (clock,
// segmented tabs, quick-icon strip) over three tab bodies: Ringkasan (Now
// Playing + live tasks, grouped notifications, mini calendar), Notifikasi
// (full grouped list) and Kalender (roomy month calendar + today summary).
// The island's furniture around the hub stays in IslandView::paint.
class IslandIdleHub
{
public:
    // Builds the hub's views on `parent` and wires the island's public
    // callbacks (held by reference, so IslandView's setters keep working).
    IslandIdleHub(ui::View *parent,
                  std::function<void()> &onCalendarPrev,
                  std::function<void()> &onCalendarNext,
                  std::function<void(const std::string &)> &onHubToggle,
                  std::function<void(const std::string &)> &onNotificationTaken,
                  std::function<void(const std::string &, const std::string &)> &onLiveTaskAction);

    // The output width the hub must fit inside (0 = unknown/wide).
    void setAvailableWidth(double width) { m_availableWidth = width; }
    // Fills the hub's views from `data`.
    void setData(const IslandIdleHubData &data);
    // The collapsed pill's badge count text (over the amber disc).
    void setBadgeText(const std::string &text) { m_hubBadgeLabel->setText(text); }

    const IslandIdleHubData &data() const { return m_hubData; }

    // The three columns' content-driven widths (Ringkasan's 39/36/25 split).
    void columnWidths(double &col1W, double &col2W, double &col3W) const;
    // The hub's dynamic width: the columns plus the gaps and padding.
    double width() const;
    // Lays the hub out in `rect` at morph progress `p`, showing its views.
    void layout(const ui::RectF &rect, double p);
    // Hides every hub view (when another expansion mode is showing).
    void hideAll();

    // Accessors for IslandView::paint's hub furniture.
    int todayCell() const { return m_hubTodayCell; }
    ui::Label *dateCell(int i) const { return m_hubDates[size_t(i)]; }
    size_t notifRowCount() const { return m_hubNotifRows.size(); }
    IslandActionView *notifRow(size_t i) const { return m_hubNotifRows[i]; }
    ui::ImageView *notifIcon(size_t i) const { return m_hubNotifIcons[i]; }
    ui::Label *notifTitle(size_t i) const { return m_hubNotifTitles[i]; }
    ui::Label *notifBody(size_t i) const { return m_hubNotifBodies[i]; }
    IslandActionView *notifOpenButton(size_t i) const { return m_rowOpenBtns[i]; }
    IslandActionView *notifClearButton(size_t i) const { return m_rowClearBtns[i]; }
    bool notifRowShowsIcon(size_t i) const { return i < m_notifRowIconSlot.size() && m_notifRowIconSlot[i]; }
    ui::Label *badgeLabel() const { return m_hubBadgeLabel; }
    IdleHubTab tab() const { return m_hubData.tab; }
    double topBarHeight() const { return m_topBarHeight; }
    bool hasMedia() const { return !m_hubData.mediaTitle.empty(); }
    ui::ImageView *mediaArt() const { return m_mediaArt; }

    // Geometry of the painted hub panels and interactive tracks.
    ui::RectF nowPlayingRect() const { return m_nowPlayingRect; }
    ui::RectF mediaArtRect() const { return m_mediaArtRect; }
    ui::RectF mediaEmptyIconRect() const { return m_mediaEmptyIconRect; }
    // The active card's 20x13 equalizer, top right over the cover art.
    ui::RectF mediaEqRect() const { return m_mediaEqRect; }
    // The empty state's "Putar Terakhir" pill.
    IslandActionView *mediaPlayLast() const { return m_mediaPlayLast; }
    ui::RectF scrubberRect() const { return m_scrubberRect; }
    ui::RectF calendarCardRect() const { return m_calendarCardRect; }
    ui::RectF summaryCardRect() const { return m_summaryCardRect; }
    ui::RectF agendaCardRect() const { return m_agendaCardRect; }
    ui::RectF focusTimerCardRect() const { return m_focusTimerCardRect; }
    ui::RectF focusButtonRect() const { return m_focusButtonRect; }
    const std::vector<ui::RectF> &agendaRowRects() const { return m_agendaRowRects; }
    ui::Label *monthLabel() const { return m_hubMonth; }
    ui::Label *weekdayLabel(int i) const { return m_hubWeekdays[size_t(i)]; }
    ui::Label *footerLabel() const { return m_hubFooter; }
    ui::Label *focusLabel() const { return m_hubFocusLabel; }
    ui::Label *agendaTitleLabel() const { return m_agendaTitle; }
    ui::Label *agendaTimeLabel(int i) const { return m_agendaTimes[size_t(i)]; }
    ui::Label *agendaItemTitle(int i) const { return m_agendaItemTitles[size_t(i)]; }
    IslandActionView *calPrevButton() const { return m_hubCalPrev; }
    IslandActionView *calNextButton() const { return m_hubCalNext; }
    IslandActionView *focusButton() const { return m_hubFocusBtn; }
    IslandActionView *timerPresetButton(int minutes) const;
    IslandActionView *timerStartPauseButton() const { return m_focusStartPause; }
    IslandActionView *timerResetButton() const { return m_focusReset; }
    ui::Label *timerLabel() const { return m_focusTimerLabel; }
    ui::Label *timerTextLabel() const { return m_focusTimerText; }
    int selectedCell() const { return m_selectedCell; }
    int selectedDay() const { return m_selectedDay; }
    int timerPresetMin() const { return m_timerPresetMin; }
    int timerSeconds() const { return m_timerSeconds; }
    bool timerRunning() const { return m_timerRunning; }
    // Routes a hub-card press at `point` (shared by the real child buttons and
    // the island's own fallback routing / pointer tests).
    bool handleClick(const ui::PointF &point);
    const std::vector<ui::RectF> &liveTaskRects() const { return m_liveTaskRects; }
    // The live-task rows' title, percentage and cancel pill, in the same order.
    ui::Label *liveTaskTitle(size_t i) const { return m_liveTaskTitles[i]; }
    const std::vector<ui::RectF> &liveTaskCancelRects() const { return m_liveTaskCancelRects; }
    IslandActionView *liveTaskCancel(size_t i) const { return m_liveTaskCancels[i]; }

    // The top utility bar's segmented-tab hit rects (view coordinates), so
    // pointer routing can target them without exposing the views.
    const std::vector<ui::RectF> &tabRects() const { return m_tabRects; }
    // The quick-icon strip's hit rects, in the tabs' fixed order:
    // dnd, nightlight, timer, audio, battery.
    const std::vector<ui::RectF> &quickRects() const { return m_quickRects; }
    // The notification groups' hit rects (head + item rows) in the same
    // order as islandGroupHubNotifications(data().notifications).
    const std::vector<ui::RectF> &groupHeadRects() const { return m_groupHeadRects; }
    const std::vector<ui::RectF> &groupItemRects() const { return m_groupItemRects; }
    // The Notifikasi tab's filter pills: Semua, Pesan, Sistem.
    const std::vector<ui::RectF> &filterRects() const { return m_notifFilterRects; }
    IslandHubNotifFilter notifFilter() const { return m_notifFilter; }
    // The unread count's pill in the notifications header (empty when zero).
    ui::RectF notifBadgeRect() const { return m_notifBadgeRect; }
    // The expanded group index; -1 = all collapsed.
    int expandedGroup() const { return m_expandedGroup; }
    void setExpandedGroup(int group) { m_expandedGroup = group; }
    void toggleGroup(int group);
    // The Notifikasi tab's active category pill; it filters the list.
    void setNotifFilter(IslandHubNotifFilter filter);

private:
    void ensureRowButtons(size_t row);
    void layoutNotificationRows(double x, double y, double width, double availableHeight,
                                double rowH, double rowGap);
    void updateCalendarTexts();
    void updateTimerUi();
    void shiftMonth(int delta);
    void setTimerPreset(int minutes);
    void toggleFocusTimer();
    void resetFocusTimer();
    void selectDay(int day);

    IslandIdleHubData m_hubData;
    ui::View *m_parent = nullptr;
    ui::Label *m_hubBadgeLabel = nullptr;
    ui::Label *m_hubMonth = nullptr;             // "DESEMBER 2026"
    IslandActionView *m_hubCalPrev = nullptr;    // "<"
    IslandActionView *m_hubCalNext = nullptr;    // ">"
    IslandActionView *m_hubFocusBtn = nullptr;   // "Fokus →" -> Kalender tab
    ui::Label *m_hubCalTitle = nullptr;          // "Hari ini" on the Kalender tab
    std::vector<ui::Label *> m_hubWeekdays;      // 7 single-letter headers
    std::vector<ui::Label *> m_hubDates;         // 42 date cells
    ui::Label *m_hubFooter = nullptr;            // mini calendar footer date
    ui::Label *m_hubFocusLabel = nullptr;        // "Fokus →" inside the footer button
    ui::Label *m_agendaTitle = nullptr;          // "AGENDA · 2 JANUARI 2027"
    std::vector<ui::Label *> m_agendaTimes;      // two agenda rows' times
    std::vector<ui::Label *> m_agendaItemTitles; // two agenda rows' titles
    std::vector<ui::RectF> m_agendaRowRects;
    ui::RectF m_focusButtonRect;
    ui::RectF m_agendaCardRect;
    ui::RectF m_focusTimerCardRect;
    ui::Label *m_focusTimerLabel = nullptr;      // "SESI FOKUS"
    ui::Label *m_focusTimerText = nullptr;       // "25:00"
    std::vector<IslandActionView *> m_focusPresetButtons; // 15m / 25m / 45m
    IslandActionView *m_focusStartPause = nullptr; // "Mulai" / "Jeda"
    IslandActionView *m_focusReset = nullptr;    // "Reset"
    int m_timerPresetMin = 25;
    int m_timerSeconds = 25 * 60;
    bool m_timerRunning = false;
    int m_selectedDay = 0;
    int m_selectedCell = -1;
    std::vector<int> m_cellDays;                 // 42 displayed day numbers (0 = blank)
    ui::Label *m_hubNotifHeader = nullptr;       // "NOTIFIKASI"
    ui::Label *m_hubNotifBadge = nullptr;        // the unread count inside a pill
    IslandActionView *m_hubClearAll = nullptr;   // "Bersihkan" / "Bersihkan semua"
    std::vector<IslandActionView *> m_notifFilterButtons; // Semua / Pesan / Sistem
    std::vector<ui::Label *> m_hubNotifTitles;   // row titles
    std::vector<ui::Label *> m_hubNotifTimes;    // row times
    ui::Label *m_hubNotifEmpty = nullptr;        // empty-state label
    // The notification rows: grouped heads + expanded item rows.
    std::vector<IslandActionView *> m_hubNotifRows;
    std::vector<ui::Label *> m_hubNotifBodies;
    std::vector<ui::ImageView *> m_hubNotifIcons;
    std::vector<IslandActionView *> m_rowOpenBtns;
    std::vector<IslandActionView *> m_rowClearBtns;
    std::vector<bool> m_notifRowIconSlot;
    std::vector<std::string> m_rowClickActions;
    std::vector<std::string> m_rowOpenActions;
    std::vector<std::string> m_rowClearActions;
    std::vector<int> m_rowToggleGroup;
    int m_hubTodayCell = -1;
    double m_availableWidth = 0;
    std::function<void()> &m_onCalendarPrev;
    std::function<void()> &m_onCalendarNext;
    std::function<void(const std::string &)> &m_onHubToggle;
    std::function<void(const std::string &)> &m_onNotificationTaken;
    std::function<void(const std::string &, const std::string &)> &m_onLiveTaskAction;
    // The top utility bar's views: the clock group, the three segmented tabs
    // and the quick-icon strip (DND / night / timer / audio / battery).
    ui::Label *m_topTime = nullptr;
    ui::Label *m_topDate = nullptr;
    std::vector<IslandActionView *> m_tabButtons; // Ringkasan/Notifikasi/Kalender
    std::vector<std::string> m_tabButtonTexts;    // tr() titles
    std::vector<IslandActionView *> m_quickButtons; // dnd,night,timer,audio
    ui::Label *m_batteryText = nullptr;
    // Now Playing (Ringkasan zone 1).
    ui::ImageView *m_mediaArt = nullptr;
    ui::Label *m_mediaTitle = nullptr;
    ui::Label *m_mediaArtist = nullptr;
    ui::Label *m_mediaCurTime = nullptr;
    ui::Label *m_mediaDuration = nullptr;
    ui::Label *m_mediaEmptyTitle = nullptr;
    ui::Label *m_mediaEmptySubtitle = nullptr;
    IslandActionView *m_mediaPrev = nullptr;
    IslandActionView *m_mediaPlay = nullptr;
    IslandActionView *m_mediaNext = nullptr;
    IslandActionView *m_mediaPlayLast = nullptr;
    // The live-task strip (max 2 rows): title, status/percentage and the
    // cancel/stop pill.
    std::vector<ui::Label *> m_liveTaskTitles;
    std::vector<ui::Label *> m_liveTaskPercents;
    std::vector<IslandActionView *> m_liveTaskCancels;
    // Hit rects (view coordinates) laid out each frame for pointer routing
    // and tests.
    std::vector<ui::RectF> m_tabRects;
    std::vector<ui::RectF> m_quickRects;
    std::vector<ui::RectF> m_groupHeadRects;
    std::vector<ui::RectF> m_groupItemRects;
    std::vector<ui::RectF> m_notifFilterRects;
    std::vector<ui::RectF> m_liveTaskRects;
    std::vector<ui::RectF> m_liveTaskCancelRects;
    ui::RectF m_notifBadgeRect;
    ui::RectF m_nowPlayingRect;
    ui::RectF m_mediaArtRect;
    ui::RectF m_mediaEmptyIconRect;
    ui::RectF m_mediaEqRect;
    ui::RectF m_scrubberRect;
    ui::RectF m_calendarCardRect;
    ui::RectF m_summaryCardRect;
    double m_topBarHeight = 0;
    // The expanded notification group; -1 = all collapsed.
    int m_expandedGroup = -1;
    // The Notifikasi tab's active category pill.
    IslandHubNotifFilter m_notifFilter = IslandHubNotifFilter::Semua;
};

} // namespace bayu::shell

#endif // BAYU_SHELL_ISLAND_ISLAND_IDLE_HUB_H_
