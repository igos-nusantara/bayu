// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/island/island_idle_hub.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>

#include "base/i18n.h"
#include "base/locale.h"
#include "base/url.h"
#include "shell/island/island_calendar.h"
#include "shell/island/island_painters.h"
#include "shell/island/island_style.h"
#include "ui/image_view.h"
#include "ui/label.h"
#include "ui/theme.h"

namespace bayu::shell {

using bayu::i18n::tr;

namespace {

double hubFontScale()
{
    return std::clamp(ui::Theme::current().fontPointSize / 9.0, 0.85, 1.15);
}

double hubFont(double px)
{
    return std::round(px * hubFontScale());
}

} // namespace

IslandIdleHub::IslandIdleHub(ui::View *parent,
                             std::function<void()> &onCalendarPrev,
                             std::function<void()> &onCalendarNext,
                             std::function<void(const std::string &)> &onHubToggle,
                             std::function<void(const std::string &)> &onNotificationTaken)
    : m_onCalendarPrev(m_onCalendarPrev)
    , m_onCalendarNext(onCalendarNext)
    , m_onHubToggle(onHubToggle)
    , m_onNotificationTaken(onNotificationTaken)
{
    // The idle hub's views (State 02): a mini calendar, a notification stack
    // and quick toggles + a battery row. Created once, hidden until the hub
    // is laid out; their text is filled by setIdleHubData.
    //
    // Column 1 — the mini calendar. The month nav are 24 px circular hit
    // targets; their chevrons are crisp vector strokes drawn in paint(), not
    // font glyphs whose coverage varies.
    m_hubMonth = parent->addChild<ui::Label>();
    m_hubMonth->setFontSize(hubFont(13));
    m_hubMonth->setWeight(700);
    m_hubMonth->setTextAlignment(ui::Label::TextAlignment::Center);
    m_hubMonth->setFontFeatures({{"tnum", 1}});
    m_hubMonth->setColor(ui::ColorRecipe(islandText()));
    m_hubMonth->setVisible(false);
    m_hubCalPrev = parent->addChild<IslandActionView>();
    m_hubCalPrev->setCircular(true, 24);
    m_hubCalPrev->setChevron(-1);
    m_hubCalPrev->setVisible(false);
    m_hubCalPrev->onTaken = [this] {
        if (m_onCalendarPrev)
            m_onCalendarPrev();
    };
    m_hubCalNext = parent->addChild<IslandActionView>();
    m_hubCalNext->setCircular(true, 24);
    m_hubCalNext->setChevron(1);
    m_hubCalNext->setVisible(false);
    m_hubCalNext->onTaken = [this] {
        if (m_onCalendarNext)
            m_onCalendarNext();
    };
    for (int i = 0; i < 7; ++i) { // weekday headers
        ui::Label *wd = parent->addChild<ui::Label>();
        wd->setFontSize(hubFont(11));
        wd->setWeight(600);
        wd->setTextAlignment(ui::Label::TextAlignment::Center);
        wd->setColor(ui::ColorRecipe(islandMutedText()));
        wd->setVisible(false);
        m_hubWeekdays.push_back(wd);
    }
    for (int i = 0; i < 42; ++i) { // date cells, tabular numerals
        ui::Label *d = parent->addChild<ui::Label>();
        d->setFontSize(hubFont(12));
        d->setFontFeatures({{"tnum", 1}});
        d->setTextAlignment(ui::Label::TextAlignment::Center);
        d->setVerticallyCentered(true);
        d->setColor(ui::ColorRecipe(islandText()));
        d->setVisible(false);
        m_hubDates.push_back(d);
    }
    m_hubFooter = parent->addChild<ui::Label>();
    m_hubFooter->setFontSize(hubFont(12));
    m_hubFooter->setColor(ui::ColorRecipe(islandMutedText()));
    m_hubFooter->setVisible(false);
    // The unified section eyebrows: 10.5 px, semibold, tracked (0.06 em),
    // muted #8E95A8 — identical across all three columns.
    m_hubNotifHeader = parent->addChild<ui::Label>();
    m_hubNotifHeader->setFontSize(hubFont(11));
    m_hubNotifHeader->setWeight(600);
    m_hubNotifHeader->setLetterSpacing(0.6);
    m_hubNotifHeader->setFontFeatures({{"tnum", 1}});
    m_hubNotifHeader->setColor(ui::ColorRecipe(islandMutedText()));
    m_hubNotifHeader->setVisible(false);
    m_hubQuickHeader = parent->addChild<ui::Label>();
    m_hubQuickHeader->setFontSize(hubFont(11));
    m_hubQuickHeader->setWeight(600);
    m_hubQuickHeader->setLetterSpacing(0.6);
    m_hubQuickHeader->setColor(ui::ColorRecipe(islandMutedText()));
    m_hubQuickHeader->setVisible(false);
    // "Hapus Semua": a clean ghost text button, no heavy dark pill.
    m_hubClearAll = parent->addChild<IslandActionView>();
    m_hubClearAll->setStyle(IslandActionView::Style::Ghost);
    m_hubClearAll->setVisible(false);
    m_hubClearAll->onTaken = [this] {
        if (m_onNotificationTaken)
            m_onNotificationTaken("clear");
    };
    // Column 2 — three notification cards: a translucent card surface with the
    // app icon, bold title, tabular time and body preview over it.
    for (int i = 0; i < 3; ++i) {
        IslandActionView *row = parent->addChild<IslandActionView>();
        row->setStyle(IslandActionView::Style::Card);
        row->setVisible(false);
        const std::string id = std::to_string(i);
        row->onTaken = [this, id] {
            if (m_onNotificationTaken)
                m_onNotificationTaken(id);
        };
        m_hubNotifRows.push_back(row);
        ui::ImageView *icon = parent->addChild<ui::ImageView>();
        icon->setFillMode(ui::ImageView::FillMode::PreserveAspectCrop);
        icon->setCornerRadius(8);
        icon->setVisible(false);
        m_hubNotifIcons.push_back(icon);
        ui::Label *title = parent->addChild<ui::Label>();
        title->setFontSize(hubFont(13.5));
        title->setWeight(700);
        title->setElide(ui::Label::Elide::Right);
        title->setColor(ui::ColorRecipe(islandText()));
        title->setVisible(false);
        m_hubNotifTitles.push_back(title);
        ui::Label *time = parent->addChild<ui::Label>();
        time->setFontSize(hubFont(12));
        time->setFontFeatures({{"tnum", 1}});
        time->setTextAlignment(ui::Label::TextAlignment::Right);
        time->setColor(ui::ColorRecipe(islandMutedText()));
        time->setVisible(false);
        m_hubNotifTimes.push_back(time);
        ui::Label *body = parent->addChild<ui::Label>();
        body->setFontSize(hubFont(12.5));
        body->setElide(ui::Label::Elide::Right);
        body->setColor(ui::ColorRecipe(islandMutedText()));
        body->setVisible(false);
        m_hubNotifBodies.push_back(body);
    }
    m_hubNotifEmpty = parent->addChild<ui::Label>();
    m_hubNotifEmpty->setFontSize(hubFont(13));
    m_hubNotifEmpty->setTextAlignment(ui::Label::TextAlignment::Center);
    m_hubNotifEmpty->setColor(ui::ColorRecipe(islandMutedText()));
    m_hubNotifEmpty->setVisible(false);
    // Column 3 — the 2x2 quick toggles: 12 px rounded rectangles, each with a
    // crisp vector icon (set in setIdleHubData) and a lit active state.
    for (int i = 0; i < 4; ++i) {
        IslandActionView *toggle = parent->addChild<IslandActionView>();
        toggle->setStyle(IslandActionView::Style::Toggle);
        toggle->setVisible(false);
        m_hubToggles.push_back(toggle);
    }
    m_hubBattery = parent->addChild<ui::Label>();
    m_hubBattery->setFontSize(hubFont(12));
    m_hubBattery->setFontFeatures({{"tnum", 1}});
    m_hubBattery->setColor(ui::ColorRecipe(islandMutedText()));
    m_hubBattery->setVisible(false);
    // The collapsed pill's badge count, over the amber disc painted in paint().
    m_hubBadgeLabel = parent->addChild<ui::Label>();
    m_hubBadgeLabel->setFontSize(9);
    m_hubBadgeLabel->setWeight(700);
    m_hubBadgeLabel->setTextAlignment(ui::Label::TextAlignment::Center);
    m_hubBadgeLabel->setVerticallyCentered(true);
    m_hubBadgeLabel->setFontFeatures({{"tnum", 1}});
    m_hubBadgeLabel->setColor(ui::ColorRecipe(ui::Color::rgb(0x0E101Au)));
    m_hubBadgeLabel->setVisible(false);
}

void IslandIdleHub::setData(const IslandIdleHubData &data)
{
    m_hubData = data;
    const base::Locale &loc = base::Locale::system();

    // Column 1 — the mini calendar: the month header and the weekday headers.
    std::string month = loc.monthName(data.calMonth, base::Locale::FormatType::Long);
    for (char &c : month)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    m_hubMonth->setText(month + " " + std::to_string(data.calYear));
    for (int i = 0; i < 7; ++i) {
        // The grid is Sunday-first; dayName is 1-based with Sunday = 7.
        const int dayIndex = (i == 0) ? 7 : i;
        m_hubWeekdays[i]->setText(loc.standaloneDayName(dayIndex, base::Locale::FormatType::Narrow));
    }
    const int64_t nowSec = std::chrono::duration_cast<std::chrono::seconds>(
                               std::chrono::system_clock::now().time_since_epoch())
                               .count();
    m_hubFooter->setText(tr("Today: ") +
                         loc.toString(base::DateTime::fromSecondsSinceEpoch(nowSec),
                                      base::Locale::FormatType::Short));

    // Column 2 — the notification stack. The eyebrow is uppercased to match
    // the unified section-header style.
    std::string notifHeader = std::string(tr("Notifications")) + " (" + std::to_string(data.unreadCount) + ")";
    for (char &c : notifHeader)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    m_hubNotifHeader->setText(notifHeader);
    m_hubClearAll->setLabel(tr("Clear all"));
    const size_t shown = std::min(m_hubNotifTitles.size(), data.notifications.size());
    for (size_t i = 0; i < m_hubNotifTitles.size(); ++i) {
        const bool has = i < shown;
        m_hubNotifRows[i]->setVisible(has);
        m_hubNotifTitles[i]->setVisible(has);
        m_hubNotifTimes[i]->setVisible(has);
        m_hubNotifBodies[i]->setVisible(has && !data.notifications[i].body.empty());
        if (has) {
            m_hubNotifTitles[i]->setText(data.notifications[i].title);
            m_hubNotifTimes[i]->setText(data.notifications[i].timeText);
            m_hubNotifBodies[i]->setText(data.notifications[i].body);
            // The app icon is an icon name or a local file; only a resolvable
            // path is shown — a bare icon name falls back to the vector bell
            // the island paints, so the left edge is never a blank gap.
            std::string icon = data.notifications[i].appIcon;
            if (base::url::isLocalFile(icon))
                icon = base::url::toLocalFile(icon).value_or(icon);
            else if (!icon.starts_with("/"))
                icon.clear();
            m_hubNotifIcons[i]->setSource(icon);
            m_hubNotifIcons[i]->setVisible(!icon.empty());
        } else {
            m_hubNotifIcons[i]->setVisible(false);
        }
    }
    m_hubNotifEmpty->setText(tr("No notifications"));
    m_hubNotifEmpty->setVisible(data.notifications.empty());

    // Column 3 — the quick toggles and the battery row. Each toggle is a
    // 12 px rounded rectangle with a crisp vector icon; the two stateful ones
    // light up (active) while their feature is on. Each label is a tr()
    // literal so xgettext extracts it.
    std::string quickHeader = tr("Quick controls");
    for (char &c : quickHeader)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    m_hubQuickHeader->setText(quickHeader);
    static const char *const kToggleIds[] = {"dnd", "nightlight", "timer", "audio"};
    const bool toggleStates[] = {data.doNotDisturb, data.nightLight, data.timerActive,
                                  data.audioOutputs.size() > 1};
    for (size_t i = 0; i < m_hubToggles.size() && i < 4; ++i) {
        const char *label = nullptr;
        IslandActionView::ToggleIcon icon = IslandActionView::ToggleIcon::None;
        switch (i) {
        case 0:
            label = tr("Do Not Disturb");
            icon = IslandActionView::ToggleIcon::Moon;
            break;
        case 1:
            label = tr("Night Light");
            icon = IslandActionView::ToggleIcon::Sun;
            break;
        case 2:
            label = data.timerActive ? tr("Stop timer") : tr("Start timer");
            icon = IslandActionView::ToggleIcon::Stopwatch;
            break;
        default:
            label = tr("Audio output");
            icon = IslandActionView::ToggleIcon::Speaker;
            break;
        }
        m_hubToggles[i]->setLabel(label);
        m_hubToggles[i]->setToggleIcon(icon);
        m_hubToggles[i]->setActive(toggleStates[i]);
        const std::string id = kToggleIds[i];
        m_hubToggles[i]->onTaken = [this, id] {
            if (m_onHubToggle)
                m_onHubToggle(id);
        };
    }
    std::string battery = std::string(tr("Battery")) + ": " + std::to_string(data.batteryPercent) + "%";
    if (!data.batteryStatus.empty())
        battery += " (" + data.batteryStatus + ")";
    m_hubBattery->setText(battery);

}


void IslandIdleHub::columnWidths(double &col1W, double &col2W, double &col3W) const
{
    // The calendar and the notification stack take comfortable fixed columns;
    // the quick controls size to their longest label so each tile's text fits
    // on one line (icon + 12 px lead + 8 px gap + label + 10 px trail). Before
    // the labels are set, a sensible estimate keeps the hub from collapsing.
    col1W = 210;
    col2W = 236;
    double maxLabel = 0;
    for (const IslandActionView *toggle : m_hubToggles)
        maxLabel = std::max(maxLabel, toggle->labelSize().width);
    if (maxLabel <= 0)
        maxLabel = 92;
    // 46 = 12 + 16 (icon) + 8 (gap) + 10 (trail). The floor keeps a typical
    // label on one line (no mid-word break); the cap stops one very long
    // label from stretching the hub unreasonably.
    double tileW = std::clamp(46.0 + maxLabel, 130.0, 195.0) * hubFontScale();
    col3W = 2 * tileW + 8; // two tiles per row with an 8 px gap
    col1W *= hubFontScale();
    col2W *= hubFontScale();
    islandFitIdleHubColumns(m_availableWidth, col1W, col2W, col3W);
}

void IslandIdleHub::hideAll()
{
    for (ui::Label *v : {m_hubMonth, m_hubFooter, m_hubNotifHeader, m_hubQuickHeader, m_hubNotifEmpty,
                         m_hubBattery})
        v->setVisible(false);
    for (ui::Label *v : m_hubWeekdays)
        v->setVisible(false);
    for (ui::Label *v : m_hubDates)
        v->setVisible(false);
    for (ui::Label *v : m_hubNotifTitles)
        v->setVisible(false);
    for (ui::Label *v : m_hubNotifTimes)
        v->setVisible(false);
    for (ui::Label *v : m_hubNotifBodies)
        v->setVisible(false);
    for (IslandActionView *v : m_hubNotifRows)
        v->setVisible(false);
    for (ui::ImageView *v : m_hubNotifIcons)
        v->setVisible(false);
    m_hubCalPrev->setVisible(false);
    m_hubCalNext->setVisible(false);
    m_hubClearAll->setVisible(false);
    for (IslandActionView *v : m_hubToggles)
        v->setVisible(false);
}

double IslandIdleHub::width() const
{
    double col1W, col2W, col3W;
    columnWidths(col1W, col2W, col3W);
    return col1W + col2W + col3W + 2 * IslandMetrics::kIdleHubColGap
        + 2 * IslandMetrics::kContentPaddingH;
}

void IslandIdleHub::layout(const ui::RectF &rect, double p)
{
    const double pad = IslandMetrics::kContentPaddingH;
    const double padV = IslandMetrics::kContentPaddingV;
    const double gap = IslandMetrics::kIdleHubColGap;
    // The columns size to their content: the calendar and the stack are fixed,
    // the quick controls grow with their labels (the card's width follows).
    double col1W, col2W, col3W;
    columnWidths(col1W, col2W, col3W);
    const double col1X = pad;
    const double col2X = pad + col1W + gap;
    const double col3X = col2X + col2W + gap;
    const double topY = padV;

    // Show the hub's views; the card/drawer views fade out (cardFade = 0).
    m_hubMonth->setVisible(true);
    m_hubCalPrev->setVisible(true);
    m_hubCalNext->setVisible(true);
    for (ui::Label *wd : m_hubWeekdays)
        wd->setVisible(true);
    for (ui::Label *d : m_hubDates)
        d->setVisible(true);
    m_hubFooter->setVisible(true);
    m_hubNotifHeader->setVisible(true);
    m_hubClearAll->setVisible(!m_hubData.notifications.empty());
    for (size_t i = 0; i < m_hubNotifRows.size(); ++i) {
        // Show a row whenever the notification exists, even if its summary is
        // empty (body/time still carry information) rather than silently
        // dropping it while the count says it is there.
        const bool has = i < m_hubData.notifications.size();
        m_hubNotifRows[i]->setVisible(has);
        // The icon shows when it resolved to a source; otherwise paint() draws
        // the vector-bell fallback, so the left edge is never blank.
        m_hubNotifIcons[i]->setVisible(has && !m_hubNotifIcons[i]->source().empty());
        m_hubNotifTitles[i]->setVisible(has);
        m_hubNotifTimes[i]->setVisible(has);
        m_hubNotifBodies[i]->setVisible(has && !m_hubData.notifications[i].body.empty());
    }
    m_hubNotifEmpty->setVisible(m_hubData.notifications.empty());
    for (IslandActionView *tg : m_hubToggles)
        tg->setVisible(true);
    m_hubBattery->setVisible(true);

    // Column 1 — the calendar: a header row (< month >), the weekday row, the
    // 6×7 date grid, and the footer on the same baseline as column 3's battery.
    const double headerH = 24; // the 24 px circular nav buttons
    const double navW = 24;
    m_hubCalPrev->setGeometry({col1X, topY, navW, navW});
    m_hubCalNext->setGeometry({col1X + col1W - navW, topY, navW, navW});
    m_hubMonth->setGeometry({col1X + navW, topY, col1W - 2 * navW, headerH});

    const double weekdayY = topY + headerH + 6;
    const double cellW = col1W / 7.0;
    const double cellH = 24;
    for (int i = 0; i < 7; ++i)
        m_hubWeekdays[i]->setGeometry({col1X + i * cellW, weekdayY, cellW, 16});

    const auto grid = islandCalendarMonth(m_hubData.calYear, m_hubData.calMonth, m_hubData.todayYear,
                                          m_hubData.todayMonth, m_hubData.todayDay);
    const double gridY = weekdayY + 18;
    m_hubTodayCell = -1;
    for (int i = 0; i < 42; ++i) {
        const int row = i / 7;
        const int col = i % 7;
        const IslandCalendarDay &day = grid.days[i];
        m_hubDates[i]->setGeometry({col1X + col * cellW, gridY + row * cellH, cellW, cellH});
        m_hubDates[i]->setText(day.isBlank() ? std::string() : std::to_string(day.day));
        // Today: a 26 px cyan -> violet gradient disc behind bold white text
        // (the disc is painted in paint()); the rest the muted body colour.
        m_hubDates[i]->setColor(ui::ColorRecipe(day.isToday ? ui::Color::rgb(0xFFFFFFu)
                                                           : islandText()));
        m_hubDates[i]->setWeight(day.isToday ? 700 : 400);
        if (day.isToday)
            m_hubTodayCell = i;
    }
    // The footer sits on the same bottom baseline as the battery row.
    m_hubFooter->setGeometry({col1X, rect.height - padV - 16, col1W, 16});

    // Column 2 — the notifications: the eyebrow with the ghost "clear all" on
    // its right, then three cards. Each card: a 28 px app icon at the left
    // (10 px in), the bold title with the tabular time at its right, the body
    // preview 3 px below; 10 px internal padding, 8 px between cards.
    m_hubNotifHeader->setGeometry({col2X, topY + 3, col2W * 0.55, 16});
    m_hubClearAll->setGeometry({col2X + col2W - 88, topY - 1, 88, 22});
    const double rowY = topY + 27;
    const double rowH = 48;
    const double rowGap = 8;
    for (size_t i = 0; i < m_hubNotifRows.size(); ++i) {
        if (!m_hubNotifRows[i]->isVisible())
            continue;
        const double y = rowY + i * (rowH + rowGap);
        m_hubNotifRows[i]->setGeometry({col2X, y, col2W, rowH});
        // The 28 px icon, 10 px in, vertically centred in the card.
        m_hubNotifIcons[i]->setGeometry({col2X + 10, y + (rowH - 28) / 2.0, 28, 28});
        // The text stack, 10 px right of the icon: title + tabular time on the
        // first line, body preview 3 px below.
        m_hubNotifTitles[i]->setGeometry({col2X + 48, y + 8, col2W - 48 - 44, 16});
        m_hubNotifTimes[i]->setGeometry({col2X + col2W - 44, y + 8, 36, 16});
        m_hubNotifBodies[i]->setGeometry({col2X + 48, y + 27, col2W - 48 - 10, 14});
    }
    m_hubNotifEmpty->setGeometry({col2X, rowY + 20, col2W, 20});

    // Column 3 — the quick controls header, the 2×2 toggles (46 px minimum,
    // 8 px gaps, 12 px corners) and the battery row with its vector glyph 8 px
    // left of the label.
    m_hubQuickHeader->setVisible(true);
    m_hubQuickHeader->setGeometry({col3X, topY + 3, col3W, 16});
    const double toggleW = (col3W - 8) / 2.0;
    const double toggleH = 46;
    const double togglesY = topY + 27;
    for (size_t i = 0; i < m_hubToggles.size() && i < 4; ++i) {
        const int tx = i % 2;
        const int ty = i / 2;
        m_hubToggles[i]->setGeometry({col3X + tx * (toggleW + 8), togglesY + ty * (toggleH + 8), toggleW, toggleH});
    }
    // The battery glyph (18×10) sits 8 px left of the label, which starts at
    // col3X + 26.
    m_hubBattery->setGeometry({col3X + 26, rect.height - padV - 16, col3W - 26, 16});

    // The header labels' tracked-uppercase styling.
    m_hubNotifHeader->setWeight(600);
}

} // namespace bayu::shell
