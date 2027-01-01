// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_ISLAND_ISLAND_IDLE_HUB_H_
#define BAYU_SHELL_ISLAND_ISLAND_IDLE_HUB_H_

#include <functional>
#include <string>
#include <vector>

#include "shell/island/island_action_view.h"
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

// The idle hub sub-component (State 02): a mini calendar, a notification
// stack, the quick toggles and the battery row. It owns the hub's child
// views (attached to the IslandView parent), fills them from
// IslandIdleHubData, and lays them out in three columns. The island's
// furniture around the hub (seams, the today disc, the bell fallback, the
// battery glyph) stays in IslandView::paint.
class IslandIdleHub
{
public:
    // Builds the hub's views on `parent` and wires the island's public
    // callbacks (held by reference, so IslandView's setters keep working).
    IslandIdleHub(ui::View *parent,
                  std::function<void()> &onCalendarPrev,
                  std::function<void()> &onCalendarNext,
                  std::function<void(const std::string &)> &onHubToggle,
                  std::function<void(const std::string &)> &onNotificationTaken);

    // The output width the hub must fit inside (0 = unknown/wide).
    void setAvailableWidth(double width) { m_availableWidth = width; }
    // Fills the hub's views from `data`.
    void setData(const IslandIdleHubData &data);
    // The collapsed pill's badge count text (over the amber disc).
    void setBadgeText(const std::string &text) { m_hubBadgeLabel->setText(text); }

    const IslandIdleHubData &data() const { return m_hubData; }

    // The three columns' content-driven widths, fitted to the available width.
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
    ui::Label *batteryLabel() const { return m_hubBattery; }
    ui::Label *badgeLabel() const { return m_hubBadgeLabel; }

private:
    IslandIdleHubData m_hubData;
    ui::Label *m_hubBadgeLabel = nullptr;
    ui::Label *m_hubMonth = nullptr;             // "DESEMBER 2026"
    IslandActionView *m_hubCalPrev = nullptr;    // "<"
    IslandActionView *m_hubCalNext = nullptr;    // ">"
    std::vector<ui::Label *> m_hubWeekdays;      // 7 single-letter headers
    std::vector<ui::Label *> m_hubDates;         // 42 date cells
    ui::Label *m_hubFooter = nullptr;            // "Hari ini: ..."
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
    double m_availableWidth = 0;
    std::function<void()> &m_onCalendarPrev;
    std::function<void()> &m_onCalendarNext;
    std::function<void(const std::string &)> &m_onHubToggle;
    std::function<void(const std::string &)> &m_onNotificationTaken;
};

} // namespace bayu::shell

#endif // BAYU_SHELL_ISLAND_ISLAND_IDLE_HUB_H_
