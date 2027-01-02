// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/island/island_idle_hub.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

#include "base/i18n.h"
#include "base/locale.h"
#include "base/url.h"
#include "shell/island/island_calendar.h"
#include "shell/island/island_painters.h"
#include "shell/island/island_style.h"
#include "ui/theme.h"

namespace bayu::shell {

using bayu::i18n::tr;

namespace {

constexpr size_t kNotifRowPool = 8;
constexpr size_t kLiveTaskRows = 2;

constexpr uint32_t kPresetInactiveFill = 0x202227u;
constexpr uint32_t kPresetInactiveBorder = 0x2A2C31u;
constexpr uint32_t kPresetActiveFill = 0x1D2E4Cu;
constexpr uint32_t kPresetActiveBorder = 0x26477Eu;
constexpr uint32_t kTimerBlue = 0x3B82F6u;
constexpr uint32_t kTimerAmber = 0xF59E0Bu;
constexpr uint32_t kResetFill = 0x24262Bu;

std::string formatFocusTimer(int seconds)
{
    const int clamped = std::max(0, seconds);
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d", clamped / 60, clamped % 60);
    return buffer;
}

double hubFontScale()
{
    return std::clamp(ui::Theme::current().fontPointSize / 9.0, 0.85, 1.15);
}

double hubFont(double px)
{
    return std::round(px * hubFontScale());
}

double hubPadX() { return 16; }
double hubPadV() { return 13; }

// Resolves an icon name or file URL to a local file for ImageView.
std::string resolveLocalIcon(std::string icon)
{
    if (base::url::isLocalFile(icon))
        return base::url::toLocalFile(icon).value_or(icon);
    if (!icon.empty() && !icon.starts_with("/"))
        return {};
    return icon;
}

} // namespace

IslandIdleHub::IslandIdleHub(ui::View *parent,
                             std::function<void()> &onCalendarPrev,
                             std::function<void()> &onCalendarNext,
                             std::function<void(const std::string &)> &onHubToggle,
                             std::function<void(const std::string &)> &onNotificationTaken,
                             std::function<void(const std::string &, const std::string &)> &onLiveTaskAction)
    : m_parent(parent)
    , m_onCalendarPrev(onCalendarPrev)
    , m_onCalendarNext(onCalendarNext)
    , m_onHubToggle(onHubToggle)
    , m_onNotificationTaken(onNotificationTaken)
    , m_onLiveTaskAction(onLiveTaskAction)
{
    // The collapsed pill's badge count (child of the parent view; position is
    // owned by IslandView::layout, not the hub).
    m_hubBadgeLabel = parent->addChild<ui::Label>();
    m_hubBadgeLabel->setFontSize(10);
    m_hubBadgeLabel->setWeight(600);
    m_hubBadgeLabel->setTextAlignment(ui::Label::TextAlignment::Center);
    m_hubBadgeLabel->setVerticallyCentered(true);
    m_hubBadgeLabel->setFontFeatures({{"tnum", 1}});
    // The amber unread-pill ink (tokNightSoft over the nightA18 fill).
    m_hubBadgeLabel->setColor(ui::ColorRecipe(ui::Color::rgb(0xFBBF24u)));
    m_hubBadgeLabel->setVisible(false);

    // --- The top utility bar: clock group, segmented tabs, quick strip.
    m_topTime = parent->addChild<ui::Label>();
    m_topTime->setFontSize(hubFont(14));
    m_topTime->setWeight(650);
    m_topTime->setLetterSpacing(-0.2);
    m_topTime->setFontFeatures({{"tnum", 1}});
    m_topTime->setColor(ui::ColorRecipe(islandText()));
    m_topTime->setVisible(false);
    m_topDate = parent->addChild<ui::Label>();
    m_topDate->setFontSize(hubFont(11.5));
    m_topDate->setWeight(500);
    m_topDate->setFontFeatures({{"tnum", 1}});
    m_topDate->setColor(ui::ColorRecipe(islandMutedText()));
    m_topDate->setVisible(false);

    static const char *const kTabIds[] = {"ringkasan", "notifikasi", "kalender"};
    static const char *const kTabTitles[] = {"Ringkasan", "Notifikasi", "Kalender"};
    (void)kTabIds;
    (void)kTabTitles;
    for (const char *title : {"Ringkasan", "Notifikasi", "Kalender"})
        m_tabButtonTexts.emplace_back(tr(title));
    for (size_t i = 0; i < m_tabButtonTexts.size(); ++i) {
        IslandActionView *tab = parent->addChild<IslandActionView>();
        tab->setStyle(IslandActionView::Style::Segmented);
        tab->setToggleIcon(IslandActionView::ToggleIcon::None);
        tab->setLabel(m_tabButtonTexts[i]);
        tab->setVisible(false);
        const std::string tabId = kTabIds[i];
        tab->onTaken = [this, tabId] {
            if (m_onHubToggle)
                m_onHubToggle(std::string("tab:") + tabId);
        };
        m_tabButtons.push_back(tab);
    }

    static const char *const kQuickIds[] = {"dnd", "nightlight", "timer", "audio"};
    for (const char *id : kQuickIds) {
        IslandActionView *btn = parent->addChild<IslandActionView>();
        btn->setStyle(IslandActionView::Style::Toggle);
        btn->setCircular(true, 28);
        btn->setVisible(false);
        const std::string quickId = id;
        btn->onTaken = [this, quickId] {
            if (m_onHubToggle)
                m_onHubToggle(quickId);
        };
        m_quickButtons.push_back(btn);
    }
    // The DND moon keeps the collapsed bar's indigo instead of the accent.
    m_quickButtons[0]->setAccent(kDndColor);
    m_batteryText = parent->addChild<ui::Label>();
    m_batteryText->setFontSize(hubFont(11));
    m_batteryText->setWeight(600);
    m_batteryText->setFontFeatures({{"tnum", 1}});
    m_batteryText->setTextAlignment(ui::Label::TextAlignment::Left);
    m_batteryText->setVerticallyCentered(true);
    m_batteryText->setVisible(false);

    // --- Ringkasan zone 1: Now Playing.
    m_mediaArt = parent->addChild<ui::ImageView>();
    m_mediaArt->setFillMode(ui::ImageView::FillMode::PreserveAspectCrop);
    m_mediaArt->setCornerRadius(10);
    m_mediaArt->setVisible(false);
    m_mediaTitle = parent->addChild<ui::Label>();
    m_mediaTitle->setFontSize(hubFont(13.5));
    m_mediaTitle->setWeight(700);
    m_mediaTitle->setElide(ui::Label::Elide::Right);
    m_mediaTitle->setColor(ui::ColorRecipe(islandText()));
    m_mediaTitle->setVisible(false);
    m_mediaArtist = parent->addChild<ui::Label>();
    m_mediaArtist->setFontSize(hubFont(11.5));
    m_mediaArtist->setElide(ui::Label::Elide::Right);
    m_mediaArtist->setColor(ui::ColorRecipe(islandMutedText()));
    m_mediaArtist->setVisible(false);
    m_mediaCurTime = parent->addChild<ui::Label>();
    m_mediaCurTime->setFontSize(hubFont(10.5));
    m_mediaCurTime->setFontFeatures({{"tnum", 1}});
    m_mediaCurTime->setColor(ui::ColorRecipe(islandMutedText()));
    m_mediaCurTime->setVisible(false);
    m_mediaDuration = parent->addChild<ui::Label>();
    m_mediaDuration->setFontSize(hubFont(10.5));
    m_mediaDuration->setFontFeatures({{"tnum", 1}});
    m_mediaDuration->setTextAlignment(ui::Label::TextAlignment::Right);
    m_mediaDuration->setColor(ui::ColorRecipe(islandMutedText()));
    m_mediaDuration->setVisible(false);
    m_mediaEmptyTitle = parent->addChild<ui::Label>();
    m_mediaEmptyTitle->setFontSize(hubFont(12.5));
    m_mediaEmptyTitle->setWeight(600);
    m_mediaEmptyTitle->setTextAlignment(ui::Label::TextAlignment::Center);
    m_mediaEmptyTitle->setColor(ui::ColorRecipe(islandText()));
    m_mediaEmptyTitle->setVisible(false);
    m_mediaEmptySubtitle = parent->addChild<ui::Label>();
    m_mediaEmptySubtitle->setFontSize(hubFont(11));
    m_mediaEmptySubtitle->setTextAlignment(ui::Label::TextAlignment::Center);
    m_mediaEmptySubtitle->setWrap(true);
    m_mediaEmptySubtitle->setColor(ui::ColorRecipe(islandMutedText()));
    m_mediaEmptySubtitle->setVisible(false);
    m_mediaPrev = parent->addChild<IslandActionView>();
    m_mediaPlay = parent->addChild<IslandActionView>();
    m_mediaNext = parent->addChild<IslandActionView>();
    for (IslandActionView *btn : {m_mediaPrev, m_mediaPlay, m_mediaNext}) {
        btn->setStyle(IslandActionView::Style::Toggle);
        btn->setCircular(true, 26);
        btn->setVisible(false);
    }
    m_mediaPlay->setCircular(true, 28);
    m_mediaPrev->setToggleIcon(IslandActionView::ToggleIcon::Prev);
    m_mediaPlay->setToggleIcon(IslandActionView::ToggleIcon::Play);
    m_mediaNext->setToggleIcon(IslandActionView::ToggleIcon::Next);
    m_mediaPrev->onTaken = [this] {
        if (m_onHubToggle)
            m_onHubToggle("media-prev");
    };
    m_mediaPlay->onTaken = [this] {
        if (m_onHubToggle)
            m_onHubToggle("media-play");
    };
    m_mediaNext->onTaken = [this] {
        if (m_onHubToggle)
            m_onHubToggle("media-next");
    };
    // The empty state's CTA: resume the last track (the session's media play).
    m_mediaPlayLast = parent->addChild<IslandActionView>();
    m_mediaPlayLast->setStyle(IslandActionView::Style::Pill);
    m_mediaPlayLast->setLabel(tr("Putar Terakhir"));
    m_mediaPlayLast->setFill(0x293B50u);
    // The spec's mini CTA: accent-soft ink over the blue wash, 1 px mediaA40.
    m_mediaPlayLast->setPillInk(0x93C5FDu);
    m_mediaPlayLast->setPillBorder(0x2C4C72u);
    m_mediaPlayLast->setVisible(false);
    m_mediaPlayLast->onTaken = [this] {
        if (m_onHubToggle)
            m_onHubToggle("media-play");
    };

    // --- Ringkasan zone 1: live-task strip (max 2 rows).
    for (size_t i = 0; i < kLiveTaskRows; ++i) {
        ui::Label *title = parent->addChild<ui::Label>();
        title->setFontSize(hubFont(11.5));
        title->setWeight(600);
        title->setElide(ui::Label::Elide::Right);
        title->setColor(ui::ColorRecipe(islandText()));
        title->setVisible(false);
        m_liveTaskTitles.push_back(title);
        ui::Label *percent = parent->addChild<ui::Label>();
        percent->setFontSize(hubFont(11));
        percent->setWeight(600);
        percent->setFontFeatures({{"tnum", 1}});
        percent->setTextAlignment(ui::Label::TextAlignment::Right);
        percent->setColor(ui::ColorRecipe(islandMutedText()));
        percent->setVisible(false);
        m_liveTaskPercents.push_back(percent);
        IslandActionView *cancel = parent->addChild<IslandActionView>();
        cancel->setStyle(IslandActionView::Style::Pill);
        cancel->setVisible(false);
        cancel->onTaken = [this, i] {
            if (i >= m_hubData.liveTasks.size() || !m_onLiveTaskAction)
                return;
            const IslandHubLiveTask &task = m_hubData.liveTasks[i];
            m_onLiveTaskAction(task.id, task.actionId.empty() ? "close" : task.actionId);
        };
        m_liveTaskCancels.push_back(cancel);
    }

    // --- Ringkasan zone 3 / Kalender: month calendar.
    m_hubMonth = parent->addChild<ui::Label>();
    m_hubMonth->setFontSize(hubFont(12));
    m_hubMonth->setWeight(700);
    m_hubMonth->setFontFeatures({{"tnum", 1}});
    m_hubMonth->setColor(ui::ColorRecipe(islandText()));
    m_hubMonth->setVisible(false);
    m_hubCalPrev = parent->addChild<IslandActionView>();
    m_hubCalPrev->setCircular(true, 20);
    m_hubCalPrev->setChevron(-1);
    m_hubCalPrev->setVisible(false);
    m_hubCalPrev->onTaken = [this] { shiftMonth(-1); };
    m_hubCalNext = parent->addChild<IslandActionView>();
    m_hubCalNext->setCircular(true, 20);
    m_hubCalNext->setChevron(1);
    m_hubCalNext->setVisible(false);
    m_hubCalNext->onTaken = [this] { shiftMonth(1); };
    static const char *const kWeekdayLabels[] = {"Mg", "Sn", "Sl", "Rb", "Km", "Jm", "Sb"};
    for (int i = 0; i < 7; ++i) {
        ui::Label *wd = parent->addChild<ui::Label>();
        wd->setText(kWeekdayLabels[i]);
        wd->setFontSize(hubFont(9));
        wd->setWeight(600);
        wd->setTextAlignment(ui::Label::TextAlignment::Center);
        wd->setColor(ui::ColorRecipe(islandMutedText()));
        wd->setVisible(false);
        m_hubWeekdays.push_back(wd);
    }
    for (int i = 0; i < 42; ++i) {
        ui::Label *d = parent->addChild<ui::Label>();
        d->setFontSize(hubFont(10.5));
        d->setFontFeatures({{"tnum", 1}});
        d->setTextAlignment(ui::Label::TextAlignment::Center);
        d->setVerticallyCentered(true);
        d->setColor(ui::ColorRecipe(islandText()));
        d->setVisible(false);
        m_hubDates.push_back(d);
    }
    m_cellDays.assign(42, 0);
    m_hubFooter = parent->addChild<ui::Label>();
    m_hubFooter->setFontSize(hubFont(10));
    m_hubFooter->setFontFeatures({{"tnum", 1}});
    m_hubFooter->setVerticallyCentered(true);
    m_hubFooter->setElide(ui::Label::Elide::Right);
    m_hubFooter->setColor(ui::ColorRecipe(ui::Color::rgb(0xC4C9D4u)));
    m_hubFooter->setVisible(false);
    m_hubFocusLabel = parent->addChild<ui::Label>();
    m_hubFocusLabel->setText(tr("Fokus →"));
    m_hubFocusLabel->setFontSize(hubFont(10));
    m_hubFocusLabel->setWeight(600);
    m_hubFocusLabel->setTextAlignment(ui::Label::TextAlignment::Right);
    m_hubFocusLabel->setVerticallyCentered(true);
    m_hubFocusLabel->setColor(ui::ColorRecipe(ui::Color::rgb(0x60A5FAu)));
    m_hubFocusLabel->setVisible(false);
    m_hubFocusBtn = parent->addChild<IslandActionView>();
    m_hubFocusBtn->setStyle(IslandActionView::Style::Ghost);
    m_hubFocusBtn->setVisible(false);
    m_hubFocusBtn->onTaken = [this] {
        // Locally switch as a fallback for standalone hub views; the Island's
        // callback refreshes the authoritative tab state in the live shell.
        m_hubData.tab = IdleHubTab::Kalender;
        if (m_onHubToggle)
            m_onHubToggle("tab:kalender");
        if (m_parent) {
            m_parent->requestLayout();
            m_parent->requestPaint();
        }
    };
    m_hubCalTitle = parent->addChild<ui::Label>();
    m_hubCalTitle->setFontSize(hubFont(11));
    m_hubCalTitle->setWeight(600);
    m_hubCalTitle->setLetterSpacing(0.6);
    m_hubCalTitle->setColor(ui::ColorRecipe(islandMutedText()));
    m_hubCalTitle->setVisible(false);

    // --- Kalender tab: agenda card.
    m_agendaTitle = parent->addChild<ui::Label>();
    m_agendaTitle->setFontSize(hubFont(10.5));
    m_agendaTitle->setWeight(650);
    m_agendaTitle->setLetterSpacing(0.6);
    m_agendaTitle->setColor(ui::ColorRecipe(islandMutedText()));
    m_agendaTitle->setVisible(false);
    for (int i = 0; i < 2; ++i) {
        ui::Label *time = parent->addChild<ui::Label>();
        time->setFontSize(hubFont(11.5));
        time->setWeight(600);
        time->setFontFeatures({{"tnum", 1}});
        time->setVerticallyCentered(true);
        time->setColor(ui::ColorRecipe(ui::Color::rgb(i == 0 ? 0x93C5FDu : 0x86EFACu)));
        time->setVisible(false);
        m_agendaTimes.push_back(time);
        ui::Label *title = parent->addChild<ui::Label>();
        title->setFontSize(hubFont(11.5));
        title->setVerticallyCentered(true);
        title->setElide(ui::Label::Elide::Right);
        title->setColor(ui::ColorRecipe(i == 0 ? islandText() : ui::Color::rgb(0xC4C9D4u)));
        title->setVisible(false);
        m_agendaItemTitles.push_back(title);
    }

    // --- Kalender tab: focus timer card.
    m_focusTimerLabel = parent->addChild<ui::Label>();
    std::string focusLabel = tr("Sesi Fokus");
    for (char &c : focusLabel)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    m_focusTimerLabel->setText(focusLabel);
    m_focusTimerLabel->setFontSize(hubFont(10));
    m_focusTimerLabel->setLetterSpacing(0.5);
    m_focusTimerLabel->setColor(ui::ColorRecipe(islandMutedText()));
    m_focusTimerLabel->setVisible(false);
    m_focusTimerText = parent->addChild<ui::Label>();
    m_focusTimerText->setFontSize(hubFont(20));
    m_focusTimerText->setWeight(700);
    m_focusTimerText->setFontFeatures({{"tnum", 1}});
    m_focusTimerText->setColor(ui::ColorRecipe(islandText()));
    m_focusTimerText->setVisible(false);
    static const int kPresetMinutes[] = {15, 25, 45};
    for (int minutes : kPresetMinutes) {
        IslandActionView *preset = parent->addChild<IslandActionView>();
        preset->setStyle(IslandActionView::Style::Pill);
        preset->setLabel(std::to_string(minutes) + "m");
        preset->setVisible(false);
        preset->onTaken = [this, minutes] { setTimerPreset(minutes); };
        m_focusPresetButtons.push_back(preset);
    }
    m_focusStartPause = parent->addChild<IslandActionView>();
    m_focusStartPause->setStyle(IslandActionView::Style::Pill);
    m_focusStartPause->setPillInk(0xFFFFFFu);
    m_focusStartPause->setVisible(false);
    m_focusStartPause->onTaken = [this] { toggleFocusTimer(); };
    m_focusReset = parent->addChild<IslandActionView>();
    m_focusReset->setStyle(IslandActionView::Style::Pill);
    m_focusReset->setLabel(tr("Reset"));
    m_focusReset->setFill(kResetFill);
    m_focusReset->setPillInk(0xC4C9D4u);
    m_focusReset->setVisible(false);
    m_focusReset->onTaken = [this] { resetFocusTimer(); };

    // --- Ringkasan zone 2 / Notifikasi: grouped notification stack.
    m_hubNotifHeader = parent->addChild<ui::Label>();
    m_hubNotifHeader->setFontSize(hubFont(11));
    m_hubNotifHeader->setWeight(600);
    m_hubNotifHeader->setLetterSpacing(0.6);
    m_hubNotifHeader->setFontFeatures({{"tnum", 1}});
    m_hubNotifHeader->setColor(ui::ColorRecipe(islandMutedText()));
    m_hubNotifHeader->setVisible(false);
    m_hubNotifBadge = parent->addChild<ui::Label>();
    m_hubNotifBadge->setFontSize(hubFont(10));
    m_hubNotifBadge->setWeight(650);
    m_hubNotifBadge->setFontFeatures({{"tnum", 1}});
    m_hubNotifBadge->setTextAlignment(ui::Label::TextAlignment::Center);
    m_hubNotifBadge->setColor(ui::ColorRecipe(islandAccent()));
    m_hubNotifBadge->setVisible(false);
    m_hubClearAll = parent->addChild<IslandActionView>();
    m_hubClearAll->setStyle(IslandActionView::Style::Ghost);
    m_hubClearAll->setLabel(tr("Bersihkan"));
    m_hubClearAll->setVisible(false);
    m_hubClearAll->onTaken = [this] {
        if (m_onNotificationTaken)
            m_onNotificationTaken("clear");
    };
    for (const char *label : {"Semua", "Pesan", "Sistem"}) {
        IslandActionView *pill = parent->addChild<IslandActionView>();
        pill->setStyle(IslandActionView::Style::Segmented);
        pill->setLabel(tr(label));
        pill->setVisible(false);
        const size_t index = m_notifFilterButtons.size();
        pill->onTaken = [this, index] { setNotifFilter(IslandHubNotifFilter(index)); };
        m_notifFilterButtons.push_back(pill);
    }
    m_hubNotifEmpty = parent->addChild<ui::Label>();
    m_hubNotifEmpty->setFontSize(hubFont(12.5));
    m_hubNotifEmpty->setTextAlignment(ui::Label::TextAlignment::Center);
    m_hubNotifEmpty->setColor(ui::ColorRecipe(islandMutedText()));
    m_hubNotifEmpty->setVisible(false);

    m_notifRowIconSlot.assign(kNotifRowPool, false);
    m_rowClickActions.assign(kNotifRowPool, {});
    m_rowOpenActions.assign(kNotifRowPool, {});
    m_rowClearActions.assign(kNotifRowPool, {});
    m_rowToggleGroup.assign(kNotifRowPool, -1);
    for (size_t i = 0; i < kNotifRowPool; ++i) {
        IslandActionView *row = parent->addChild<IslandActionView>();
        row->setStyle(IslandActionView::Style::Card);
        row->setVisible(false);
        row->onTaken = [this, i] {
            if (m_rowToggleGroup[i] >= 0)
                toggleGroup(m_rowToggleGroup[i]);
            else if (!m_rowClickActions[i].empty() && m_onNotificationTaken)
                m_onNotificationTaken(m_rowClickActions[i]);
        };
        m_hubNotifRows.push_back(row);
        ui::ImageView *icon = parent->addChild<ui::ImageView>();
        icon->setFillMode(ui::ImageView::FillMode::PreserveAspectCrop);
        icon->setCornerRadius(6);
        icon->setVisible(false);
        m_hubNotifIcons.push_back(icon);
        ui::Label *title = parent->addChild<ui::Label>();
        title->setFontSize(hubFont(12));
        title->setWeight(600);
        title->setElide(ui::Label::Elide::Right);
        title->setColor(ui::ColorRecipe(islandText()));
        title->setVisible(false);
        m_hubNotifTitles.push_back(title);
        ui::Label *time = parent->addChild<ui::Label>();
        time->setFontSize(hubFont(10.5));
        time->setFontFeatures({{"tnum", 1}});
        time->setTextAlignment(ui::Label::TextAlignment::Right);
        time->setColor(ui::ColorRecipe(islandMutedText()));
        time->setVisible(false);
        m_hubNotifTimes.push_back(time);
        ui::Label *body = parent->addChild<ui::Label>();
        body->setFontSize(hubFont(10.5));
        body->setElide(ui::Label::Elide::Right);
        body->setColor(ui::ColorRecipe(islandMutedText()));
        body->setVisible(false);
        m_hubNotifBodies.push_back(body);
        IslandActionView *openBtn = parent->addChild<IslandActionView>();
        openBtn->setStyle(IslandActionView::Style::Toggle);
        openBtn->setCircular(true, 20);
        openBtn->setToggleIcon(IslandActionView::ToggleIcon::Open);
        openBtn->setVisible(false);
        openBtn->onTaken = [this, i] {
            if (!m_rowOpenActions[i].empty() && m_onNotificationTaken)
                m_onNotificationTaken(m_rowOpenActions[i]);
        };
        m_rowOpenBtns.push_back(openBtn);
        IslandActionView *clearBtn = parent->addChild<IslandActionView>();
        clearBtn->setStyle(IslandActionView::Style::Toggle);
        clearBtn->setCircular(true, 20);
        clearBtn->setToggleIcon(IslandActionView::ToggleIcon::Clear);
        clearBtn->setVisible(false);
        clearBtn->onTaken = [this, i] {
            if (!m_rowClearActions[i].empty() && m_onNotificationTaken)
                m_onNotificationTaken(m_rowClearActions[i]);
        };
        m_rowClearBtns.push_back(clearBtn);
    }
    updateTimerUi();
}

IslandActionView *IslandIdleHub::timerPresetButton(int minutes) const
{
    static const int kPresetMinutes[] = {15, 25, 45};
    for (size_t i = 0; i < m_focusPresetButtons.size() && i < 3; ++i) {
        if (kPresetMinutes[i] == minutes)
            return m_focusPresetButtons[i];
    }
    return nullptr;
}

void IslandIdleHub::updateCalendarTexts()
{
    const base::Locale &loc = base::Locale::system();
    const std::string month = loc.monthName(m_hubData.calMonth, base::Locale::FormatType::Long);
    std::string monthUpper = month;
    for (char &c : monthUpper)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    m_hubMonth->setText(monthUpper + " " + std::to_string(m_hubData.calYear));
    m_hubFooter->setText(std::to_string(m_hubData.todayDay) + " " + loc.monthName(
            m_hubData.todayMonth, base::Locale::FormatType::Long) + " "
            + std::to_string(m_hubData.todayYear));
    std::string agenda = std::string(tr("Agenda")) + " · " + std::to_string(m_selectedDay) + " " + month
            + " " + std::to_string(m_hubData.calYear);
    for (char &c : agenda)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    m_agendaTitle->setText(agenda);
    m_hubCalTitle->setText(tr("Hari ini"));
}

void IslandIdleHub::updateTimerUi()
{
    m_focusTimerText->setText(formatFocusTimer(m_timerSeconds));
    m_focusStartPause->setLabel(m_timerRunning ? tr("Jeda") : tr("Mulai"));
    m_focusStartPause->setPillInk(0xFFFFFFu);
    m_focusStartPause->setFill(m_timerRunning ? kTimerAmber : kTimerBlue);
    static const int kPresetMinutes[] = {15, 25, 45};
    for (size_t i = 0; i < m_focusPresetButtons.size() && i < 3; ++i) {
        const bool active = kPresetMinutes[i] == m_timerPresetMin;
        m_focusPresetButtons[i]->setPillInk(active ? 0x93C5FDu : 0x8E95A4u);
        m_focusPresetButtons[i]->setFill(active ? kPresetActiveFill : kPresetInactiveFill);
        m_focusPresetButtons[i]->setPillBorder(active ? kPresetActiveBorder : kPresetInactiveBorder);
    }
}

void IslandIdleHub::shiftMonth(int delta)
{
    int month = m_hubData.calMonth + delta;
    int year = m_hubData.calYear;
    while (month < 1) {
        month += 12;
        --year;
    }
    while (month > 12) {
        month -= 12;
        ++year;
    }
    m_hubData.calYear = year;
    m_hubData.calMonth = month;
    m_selectedDay = std::min(m_selectedDay, islandDaysInMonth(year, month));
    updateCalendarTexts();
    if (delta < 0 && m_onCalendarPrev)
        m_onCalendarPrev();
    else if (delta > 0 && m_onCalendarNext)
        m_onCalendarNext();
    if (m_parent) {
        m_parent->requestLayout();
        m_parent->requestPaint();
    }
}

void IslandIdleHub::setTimerPreset(int minutes)
{
    m_timerPresetMin = minutes;
    m_timerSeconds = minutes * 60;
    m_timerRunning = false;
    updateTimerUi();
    if (m_parent) {
        m_parent->requestLayout();
        m_parent->requestPaint();
    }
}

void IslandIdleHub::toggleFocusTimer()
{
    m_timerRunning = !m_timerRunning;
    updateTimerUi();
    if (m_parent) {
        m_parent->requestLayout();
        m_parent->requestPaint();
    }
}

void IslandIdleHub::resetFocusTimer()
{
    m_timerSeconds = m_timerPresetMin * 60;
    m_timerRunning = false;
    updateTimerUi();
    if (m_parent) {
        m_parent->requestLayout();
        m_parent->requestPaint();
    }
}

void IslandIdleHub::selectDay(int day)
{
    if (day <= 0)
        return;
    m_selectedDay = day;
    updateCalendarTexts();
    if (m_parent) {
        m_parent->requestLayout();
        m_parent->requestPaint();
    }
}

bool IslandIdleHub::handleClick(const ui::PointF &point)
{
    const auto hits = [&point](const ui::RectF &r) {
        return r.width > 0 && r.height > 0 && point.x >= r.x && point.x < r.x + r.width
                && point.y >= r.y && point.y < r.y + r.height;
    };
    if (m_hubCalPrev->isVisible() && hits(m_hubCalPrev->geometry())) {
        shiftMonth(-1);
        return true;
    }
    if (m_hubCalNext->isVisible() && hits(m_hubCalNext->geometry())) {
        shiftMonth(1);
        return true;
    }
    if (m_hubFocusBtn->isVisible() && hits(m_hubFocusBtn->geometry())) {
        if (m_hubFocusBtn->onTaken)
            m_hubFocusBtn->onTaken();
        return true;
    }
    for (IslandActionView *preset : m_focusPresetButtons) {
        if (preset->isVisible() && hits(preset->geometry())) {
            if (preset->onTaken)
                preset->onTaken();
            return true;
        }
    }
    if (m_focusStartPause->isVisible() && hits(m_focusStartPause->geometry())) {
        toggleFocusTimer();
        return true;
    }
    if (m_focusReset->isVisible() && hits(m_focusReset->geometry())) {
        resetFocusTimer();
        return true;
    }
    if (m_hubData.tab == IdleHubTab::Kalender) {
        for (size_t i = 0; i < m_hubDates.size() && i < m_cellDays.size(); ++i) {
            if (m_cellDays[i] > 0 && m_hubDates[i]->isVisible() && hits(m_hubDates[i]->geometry())) {
                selectDay(m_cellDays[i]);
                return true;
            }
        }
    }
    return false;
}

void IslandIdleHub::toggleGroup(int group)
{
    const auto groups = islandFilterHubGroups(
            islandGroupHubNotifications(m_hubData.notifications), m_notifFilter);
    if (group < 0 || size_t(group) >= groups.size())
        return;
    m_expandedGroup = islandToggleHubGroup(m_expandedGroup, group, groups[size_t(group)].items.size());
    if (m_parent) {
        m_parent->requestLayout();
        m_parent->requestPaint();
    }
}

void IslandIdleHub::setNotifFilter(IslandHubNotifFilter filter)
{
    if (m_notifFilter == filter)
        return;
    m_notifFilter = filter;
    m_expandedGroup = -1;
    if (m_parent) {
        m_parent->requestLayout();
        m_parent->requestPaint();
    }
}

void IslandIdleHub::setData(const IslandIdleHubData &data)
{
    m_hubData = data;
    const base::Locale &loc = base::Locale::system();

    // --- The top utility bar: clock group.
    const int64_t nowSec = std::chrono::duration_cast<std::chrono::seconds>(
                               std::chrono::system_clock::now().time_since_epoch())
                               .count();
    const base::DateTime now = base::DateTime::fromSecondsSinceEpoch(nowSec);
    if (m_hubData.clockTime.empty())
        m_hubData.clockTime = loc.toString(now, "HH:mm");
    if (m_hubData.clockDate.empty())
        m_hubData.clockDate = loc.toString(now, "EEE d MMM");
    if (!m_hubData.todayYear) {
        m_hubData.todayYear = now.date.year;
        m_hubData.todayMonth = now.date.month;
        m_hubData.todayDay = now.date.day;
    }
    if (m_hubData.calYear <= 0)
        m_hubData.calYear = m_hubData.todayYear;
    if (m_hubData.calMonth < 1 || m_hubData.calMonth > 12)
        m_hubData.calMonth = m_hubData.todayMonth;
    m_topTime->setText(m_hubData.clockTime);
    m_topDate->setText(m_hubData.clockDate);

    // The segmented tabs; the active one lights up.
    const char *const tabIds[] = {"ringkasan", "notifikasi", "kalender"};
    for (size_t i = 0; i < m_tabButtons.size(); ++i)
        m_tabButtons[i]->setActive(m_hubData.tab == idleHubTabFromId(tabIds[i]));

    // The quick-icon strip: DND / night light / focus timer / audio output.
    const IslandActionView::ToggleIcon quickIcons[] = {
        IslandActionView::ToggleIcon::Moon, IslandActionView::ToggleIcon::Sun,
        IslandActionView::ToggleIcon::Stopwatch, IslandActionView::ToggleIcon::Speaker};
    const bool quickStates[] = {m_hubData.doNotDisturb, m_hubData.nightLight, m_hubData.timerActive,
                                m_hubData.audioOutputs.size() > 1};
    for (size_t i = 0; i < m_quickButtons.size(); ++i) {
        m_quickButtons[i]->setToggleIcon(quickIcons[i]);
        m_quickButtons[i]->setActive(quickStates[i]);
    }
    // The focus timer widens into a countdown pill while it runs.
    IslandActionView *timerBtn = m_quickButtons[2];
    if (m_hubData.timerActive && !m_hubData.timerText.empty()) {
        timerBtn->setCircular(false);
        timerBtn->setLabel(m_hubData.timerText);
    } else {
        timerBtn->setLabel({});
        timerBtn->setCircular(true, 28);
    }
    // The battery pill text and semantic ink: green over 20 %, amber at or
    // below (0xFF4ADE80 / 0xFFF59E0B).
    const bool lowBattery = m_hubData.batteryPercent <= 20;
    m_batteryText->setText(std::to_string(std::max(0, m_hubData.batteryPercent)) + "%");
    m_batteryText->setColor(ui::ColorRecipe(ui::Color::rgb(lowBattery ? 0xF59E0Bu : 0x4ADE80u)));

    // --- Calendar labels and the selected day default.
    if (m_selectedDay <= 0)
        m_selectedDay = m_hubData.todayDay > 0 ? m_hubData.todayDay : 1;
    m_selectedDay = std::clamp(m_selectedDay, 1, islandDaysInMonth(m_hubData.calYear, m_hubData.calMonth));
    updateCalendarTexts();
    for (int i = 0; i < 2; ++i) {
        if (size_t(i) < m_hubData.agendaItems.size()) {
            m_agendaTimes[size_t(i)]->setText(m_hubData.agendaItems[size_t(i)].time);
            m_agendaItemTitles[size_t(i)]->setText(m_hubData.agendaItems[size_t(i)].title);
        } else {
            m_agendaTimes[size_t(i)]->setText({});
            m_agendaItemTitles[size_t(i)]->setText({});
        }
    }
    updateTimerUi();

    // --- Notifications header/empty state.
    std::string notifHeader = tr("Notifikasi");
    for (char &c : notifHeader)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    m_hubNotifHeader->setText(notifHeader);
    m_hubNotifBadge->setText(std::to_string(std::max(0, m_hubData.unreadCount)));
    for (size_t i = 0; i < m_notifFilterButtons.size(); ++i)
        m_notifFilterButtons[i]->setActive(i == size_t(m_notifFilter));
    m_hubClearAll->setLabel(m_hubData.tab == IdleHubTab::Ringkasan ? tr("Bersihkan")
                                                                 : tr("Bersihkan semua"));
    m_hubNotifEmpty->setText(tr("Semua bersih"));

    // --- Now Playing.
    const bool hasMedia = !m_hubData.mediaTitle.empty();
    m_mediaTitle->setText(m_hubData.mediaTitle);
    m_mediaArtist->setText(m_hubData.mediaArtist);
    m_mediaEmptyTitle->setText(tr("Tidak ada media diputar"));
    m_mediaEmptySubtitle->setText(tr("Putar lagu atau video untuk menampilkan kontrol di sini"));
    m_mediaCurTime->setText(islandFormatTime(m_hubData.mediaPosition));
    m_mediaDuration->setText(islandFormatTime(m_hubData.mediaLength));
    m_mediaPlay->setToggleIcon(m_hubData.mediaPlaying ? IslandActionView::ToggleIcon::Pause
                                                      : IslandActionView::ToggleIcon::Play);
    m_mediaPlay->setActive(m_hubData.mediaPlaying);
    m_mediaPlayLast->setLabel(tr("Putar Terakhir"));
    for (size_t i = 0; i < kLiveTaskRows; ++i) {
        if (i >= m_hubData.liveTasks.size())
            continue;
        const IslandHubLiveTask &task = m_hubData.liveTasks[i];
        m_liveTaskTitles[i]->setText(task.title.empty() ? task.id : task.title);
        m_liveTaskTitles[i]->setWeight(task.recording ? 600 : 500);
        m_liveTaskPercents[i]->setText(task.recording ? islandFormatTime(task.position)
                                                      : std::to_string(int(std::lround(task.progress))) + "%");
        m_liveTaskPercents[i]->setColor(ui::ColorRecipe(ui::Color::rgb(islandLiveTaskAccent(task))));
        m_liveTaskCancels[i]->setLabel(
                !task.actionLabel.empty() ? task.actionLabel : (task.recording ? tr("Stop") : tr("Batal")));
        // The recording's stop pill is the danger coral with white ink; a
        // transfer's cancel is the quiet glass pill with secondary ink.
        m_liveTaskCancels[i]->setFill(task.recording ? kRecordingColor : 0x35353Cu);
        m_liveTaskCancels[i]->setPillInk(task.recording ? 0xFFFFFFu : 0xC4C9D4u);
    }
    const std::string art = resolveLocalIcon(m_hubData.mediaArtUrl);
    m_mediaArt->setSource(art);
    m_mediaArt->setVisible(hasMedia && !art.empty());
}

void IslandIdleHub::columnWidths(double &col1W, double &col2W, double &col3W) const
{
    // Spec v3 Ringkasan: 39 % / 36 % / 25 % of the body row (12 px gaps).
    const double hubW = m_availableWidth > 0 ? std::min(740.0, std::max(360.0, m_availableWidth - 24.0)) : 740.0;
    const double inner = std::max(0.0, hubW - 2 * hubPadX() - 2 * 12.0);
    col1W = inner * 0.39;
    col2W = inner * 0.36;
    col3W = inner - col1W - col2W;
}

double IslandIdleHub::width() const
{
    double col1W, col2W, col3W;
    columnWidths(col1W, col2W, col3W);
    return col1W + col2W + col3W + 2 * 12.0 + 2 * hubPadX();
}

void IslandIdleHub::hideAll()
{
    // The collapsed pill's badge is owned by IslandView::layout, not hidden here.
    for (ui::View *v : {static_cast<ui::View *>(m_topTime), static_cast<ui::View *>(m_topDate),
                         static_cast<ui::View *>(m_batteryText), static_cast<ui::View *>(m_mediaArt),
                         static_cast<ui::View *>(m_mediaTitle), static_cast<ui::View *>(m_mediaArtist),
                         static_cast<ui::View *>(m_mediaCurTime), static_cast<ui::View *>(m_mediaDuration),
                         static_cast<ui::View *>(m_mediaEmptyTitle), static_cast<ui::View *>(m_mediaEmptySubtitle),
                         static_cast<ui::View *>(m_hubMonth), static_cast<ui::View *>(m_hubFooter),
                         static_cast<ui::View *>(m_hubFocusLabel),
                         static_cast<ui::View *>(m_hubCalTitle), static_cast<ui::View *>(m_hubNotifHeader),
                         static_cast<ui::View *>(m_hubNotifBadge),
                         static_cast<ui::View *>(m_hubNotifEmpty),
                         static_cast<ui::View *>(m_agendaTitle),
                         static_cast<ui::View *>(m_focusTimerLabel),
                         static_cast<ui::View *>(m_focusTimerText),
                         static_cast<ui::View *>(m_focusStartPause),
                         static_cast<ui::View *>(m_focusReset),
                         static_cast<ui::View *>(m_mediaPrev), static_cast<ui::View *>(m_mediaPlay),
                         static_cast<ui::View *>(m_mediaNext), static_cast<ui::View *>(m_hubCalPrev),
                         static_cast<ui::View *>(m_hubCalNext), static_cast<ui::View *>(m_hubFocusBtn),
                         static_cast<ui::View *>(m_hubClearAll)})
        v->setVisible(false);
    m_mediaPlayLast->setVisible(false);
    for (IslandActionView *v : m_tabButtons)
        v->setVisible(false);
    for (IslandActionView *v : m_quickButtons)
        v->setVisible(false);
    for (IslandActionView *v : m_notifFilterButtons)
        v->setVisible(false);
    for (IslandActionView *v : m_focusPresetButtons)
        v->setVisible(false);
    for (ui::Label *v : m_agendaTimes)
        v->setVisible(false);
    for (ui::Label *v : m_agendaItemTitles)
        v->setVisible(false);
    for (ui::Label *v : m_hubWeekdays)
        v->setVisible(false);
    for (ui::Label *v : m_hubDates)
        v->setVisible(false);
    for (ui::Label *v : m_liveTaskTitles)
        v->setVisible(false);
    for (ui::Label *v : m_liveTaskPercents)
        v->setVisible(false);
    for (IslandActionView *v : m_liveTaskCancels)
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
    for (IslandActionView *v : m_rowOpenBtns)
        v->setVisible(false);
    for (IslandActionView *v : m_rowClearBtns)
        v->setVisible(false);
    for (size_t i = 0; i < kNotifRowPool; ++i) {
        m_notifRowIconSlot[i] = false;
        m_rowClickActions[i].clear();
        m_rowOpenActions[i].clear();
        m_rowClearActions[i].clear();
        m_rowToggleGroup[i] = -1;
    }
    m_tabRects.clear();
    m_quickRects.clear();
    m_groupHeadRects.clear();
    m_groupItemRects.clear();
    m_notifFilterRects.clear();
    m_liveTaskRects.clear();
    m_liveTaskCancelRects.clear();
    m_notifBadgeRect = {};
    m_nowPlayingRect = {};
    m_mediaArtRect = {};
    m_mediaEmptyIconRect = {};
    m_mediaEqRect = {};
    m_scrubberRect = {};
    m_calendarCardRect = {};
    m_summaryCardRect = {};
    m_agendaCardRect = {};
    m_focusTimerCardRect = {};
    m_focusButtonRect = {};
    m_agendaRowRects.clear();
    m_hubTodayCell = -1;
    m_selectedCell = -1;
}

void IslandIdleHub::layoutNotificationRows(double x, double y, double width, double availableHeight,
                                           double rowH, double rowGap)
{
    const auto groups = islandFilterHubGroups(
            islandGroupHubNotifications(m_hubData.notifications), m_notifFilter);
    const size_t maxRows = std::min(
            kNotifRowPool,
            size_t(std::max(1.0, std::floor((availableHeight + rowGap) / (rowH + rowGap)))));
    size_t flatRow = 0;

    auto flattenIndex = [this](const IslandHubNotification *item) -> long {
        if (!item || m_hubData.notifications.empty())
            return 0;
        return item - m_hubData.notifications.data();
    };

    for (size_t g = 0; g < groups.size() && flatRow < maxRows; ++g) {
        const IslandHubNotifGroup &group = groups[g];
        if (group.items.empty())
            continue;
        const bool expanded = m_expandedGroup == int(g);
        const long firstFlat = flattenIndex(group.items.front());
        const bool multi = group.items.size() > 1;

        // --- Head row.
        {
            const size_t r = flatRow;
            const double ry = y + double(r) * (rowH + rowGap);
            IslandActionView *row = m_hubNotifRows[r];
            row->setVisible(true);
            row->setGeometry({x, ry, width, rowH});
            m_groupHeadRects.push_back(row->geometry());
            m_notifRowIconSlot[r] = true;
            const std::string icon = resolveLocalIcon(group.appIcon);
            m_hubNotifIcons[r]->setSource(icon);
            m_hubNotifIcons[r]->setVisible(!icon.empty());
            m_hubNotifIcons[r]->setGeometry({x + 8, ry + (rowH - 24) / 2.0, 24, 24});

            const double btnY = ry + (rowH - 20) / 2.0;
            const double clearX = x + width - 8 - 20;
            const double openX = clearX - 3 - 20;
            m_rowClearBtns[r]->setVisible(true);
            m_rowClearBtns[r]->setGeometry({clearX, btnY, 20, 20});
            m_rowOpenBtns[r]->setVisible(true);
            m_rowOpenBtns[r]->setGeometry({openX, btnY, 20, 20});

            const IslandHubNotification &first = *group.items.front();
            const double textX = x + 40;
            const double actionsX = openX - 4;
            const double timeW = 40;
            m_hubNotifTitles[r]->setVisible(true);
            m_hubNotifTitles[r]->setText(group.appName.empty() ? first.title : group.appName);
            m_hubNotifTitles[r]->setGeometry({textX, ry + 6, std::max(0.0, actionsX - textX - timeW - 4), 16});
            m_hubNotifTimes[r]->setVisible(true);
            m_hubNotifTimes[r]->setText(first.timeText);
            m_hubNotifTimes[r]->setGeometry({actionsX - timeW, ry + 6, timeW, 15});
            const std::string preview = multi
                    ? std::to_string(group.items.size()) + " · "
                              + (first.title.empty() ? first.body
                                                     : (first.body.empty() ? first.title
                                                                           : first.title + " · " + first.body))
                    : (first.body.empty() ? first.title : first.body);
            m_hubNotifBodies[r]->setVisible(!preview.empty());
            m_hubNotifBodies[r]->setText(preview);
            m_hubNotifBodies[r]->setGeometry({textX, ry + 23, std::max(0.0, actionsX - textX), 14});

            m_rowToggleGroup[r] = multi ? int(g) : -1;
            m_rowClickActions[r] = multi ? std::string() : ("open:" + std::to_string(firstFlat));
            m_rowOpenActions[r] = "open:" + std::to_string(firstFlat);
            m_rowClearActions[r] = (multi ? "cleargroup:" : "clear:") + std::to_string(firstFlat);
            ++flatRow;
        }

        // --- Expanded child rows (all items in the group).
        if (expanded) {
            for (size_t it = 0; it < group.items.size() && flatRow < maxRows; ++it) {
                const size_t r = flatRow;
                const double ry = y + double(r) * (rowH + rowGap);
                const IslandHubNotification &item = *group.items[it];
                const long flat = flattenIndex(group.items[it]);
                IslandActionView *row = m_hubNotifRows[r];
                row->setVisible(true);
                row->setGeometry({x + 8, ry, std::max(0.0, width - 8), rowH});
                m_groupItemRects.push_back(row->geometry());
                m_hubNotifIcons[r]->setVisible(false);
                m_notifRowIconSlot[r] = false;

                const double btnY = ry + (rowH - 20) / 2.0;
                const double clearX = x + width - 8 - 20;
                const double openX = clearX - 3 - 20;
                m_rowClearBtns[r]->setVisible(true);
                m_rowClearBtns[r]->setGeometry({clearX, btnY, 20, 20});
                m_rowOpenBtns[r]->setVisible(true);
                m_rowOpenBtns[r]->setGeometry({openX, btnY, 20, 20});

                const double textX = x + 20;
                const double actionsX = openX - 4;
                const double timeW = 40;
                m_hubNotifTitles[r]->setVisible(true);
                m_hubNotifTitles[r]->setText(item.title);
                m_hubNotifTitles[r]->setGeometry({textX, ry + 5, std::max(0.0, actionsX - textX - timeW - 4), 15});
                m_hubNotifTimes[r]->setVisible(true);
                m_hubNotifTimes[r]->setText(item.timeText);
                m_hubNotifTimes[r]->setGeometry({actionsX - timeW, ry + 5, timeW, 14});
                m_hubNotifBodies[r]->setVisible(!item.body.empty());
                m_hubNotifBodies[r]->setText(item.body);
                m_hubNotifBodies[r]->setGeometry({textX, ry + 21, std::max(0.0, actionsX - textX), 14});

                m_rowToggleGroup[r] = -1;
                m_rowClickActions[r] = "open:" + std::to_string(flat);
                m_rowOpenActions[r] = "open:" + std::to_string(flat);
                m_rowClearActions[r] = "clear:" + std::to_string(flat);
                ++flatRow;
            }
        }
    }

    // Empty state.
    const bool noRows = groups.empty();
    m_hubNotifEmpty->setVisible(noRows);
    if (noRows)
        m_hubNotifEmpty->setGeometry({x, y + 26, width, 20});
}

void IslandIdleHub::layout(const ui::RectF &rect, double p)
{
    hideAll();
    const double s = std::clamp(std::min(rect.width / IslandMetrics::kIdleHubWidth,
                                         rect.height / IslandMetrics::kIdleHubHeight),
                                0.55, 1.15);
    const double padX = hubPadX();
    const double padTop = hubPadV();
    const double padBottom = 14;
    const double topBarH = std::min(IslandMetrics::kIdleHubTopBarHeight * s, rect.height * 0.4);
    m_topBarHeight = topBarH;

    // --- Top utility bar: 44 px tall, 16 px side padding, all blocks centred.
    const double barMidY = rect.y + topBarH / 2.0;
    // The shell's visual edge sits ~12 px inside the hub rect, so the clock
    // group gets 4 px of optical clearance from the wall.
    const double clockX = rect.x + padX + 4;
    m_topTime->setVisible(true);
    const double timeY = barMidY - 10;
    m_topTime->setGeometry({clockX, timeY, 56, 20});
    const double timeW = m_topTime->preferredSize().width;
    if (timeW > 0)
        m_topTime->setGeometry({clockX, timeY, timeW, 20});
    // Baseline-aligned with the clock: the smaller date sits 2 px lower.
    const double dateX = clockX + std::max(40.0, timeW) + 7;
    m_topDate->setVisible(true);
    m_topDate->setGeometry({dateX, timeY + 2, 96, 18});

    // Center segmented tabs: a 30 px capsule (3 px padding, 24 px pills, 2 px
    // gaps) centred on the bar.
    const double segPad = 3;
    const double segGap = 2;
    double tabWidths[3] = {0, 0, 0};
    double tabsTotal = 2 * segPad + 2 * segGap; // container padding + gaps
    for (size_t i = 0; i < m_tabButtons.size() && i < 3; ++i) {
        tabWidths[i] = std::max(28.0, m_tabButtons[i]->labelSize().width + 22);
        tabsTotal += tabWidths[i];
    }
    // Right quick-icon strip.
    double quickWidths[4] = {28, 28, 28, 28};
    if (m_hubData.timerActive && !m_hubData.timerText.empty())
        quickWidths[2] = std::max(64.0, 36 + m_quickButtons[2]->labelSize().width + 10);
    const double batteryW = 66;
    const double quickGap = 5;
    const double stripW = quickWidths[0] + quickWidths[1] + quickWidths[2] + quickWidths[3]
            + 4 * quickGap + batteryW;
    const double stripX = rect.x + rect.width - padX - stripW;
    const double clockRight = dateX + 70;
    const double tabsX = std::clamp(rect.x + (rect.width - tabsTotal) / 2.0,
                                    clockRight + 12, std::max(clockRight + 12, stripX - tabsTotal - 12));
    const double tabH = 24;
    m_tabRects.assign(m_tabButtons.size(), ui::RectF{});
    double tx = tabsX + segPad;
    for (size_t i = 0; i < m_tabButtons.size(); ++i) {
        m_tabButtons[i]->setVisible(true);
        m_tabButtons[i]->setGeometry({tx, barMidY - tabH / 2.0, tabWidths[i], tabH});
        m_tabRects[i] = m_tabButtons[i]->geometry();
        tx += tabWidths[i] + segGap;
    }
    const double quickH = 28;
    const double quickY = barMidY - quickH / 2.0;
    m_quickRects.assign(m_quickButtons.size() + 1, ui::RectF{});
    double qx = stripX;
    for (size_t i = 0; i < m_quickButtons.size(); ++i) {
        m_quickButtons[i]->setVisible(true);
        m_quickButtons[i]->setGeometry({qx, quickY, quickWidths[i], quickH});
        m_quickRects[i] = m_quickButtons[i]->geometry();
        qx += quickWidths[i] + quickGap;
    }
    m_batteryText->setVisible(true);
    const ui::RectF batteryRect{qx, quickY, batteryW, quickH};
    // The 16 px glyph at 8 px in, then 5 px to the percentage text.
    m_batteryText->setGeometry({qx + 8 + 16 + 5, barMidY - 9, batteryW - 29, 18});
    m_quickRects[m_quickButtons.size()] = batteryRect;

    // --- Body.
    const double bodyX = rect.x + padX;
    const double bodyY = rect.y + topBarH + padTop;
    const double bodyW = rect.width - 2 * padX;
    const double bodyH = std::max(0.0, rect.height - topBarH - padTop - padBottom);

    const bool ringkasan = m_hubData.tab == IdleHubTab::Ringkasan;
    const bool notifTab = m_hubData.tab == IdleHubTab::Notifikasi;
    const bool kalenderTab = m_hubData.tab == IdleHubTab::Kalender;

    // Calendar geometry is shared between the mini (right zone) and the
    // roomy Kalender tab.
    auto layoutCalendar = [&](const ui::RectF &card, bool roomy) {
        m_calendarCardRect = card;
        const double cpX = 12;
        const double cpY = roomy ? 11 : 10;
        const double innerX = card.x + cpX;
        const double innerW = std::max(0.0, card.width - 2 * cpX);
        const double headerY = card.y + cpY;
        const double headerH = 20;
        m_hubMonth->setVisible(true);
        m_hubMonth->setFontSize(hubFont(roomy ? 13 : 11.5));
        m_hubMonth->setWeight(650);
        const double navSide = 20;
        const double navGap = roomy ? 4 : 3;
        m_hubCalNext->setVisible(true);
        m_hubCalNext->setGeometry({innerX + innerW - navSide, headerY, navSide, navSide});
        m_hubCalPrev->setVisible(true);
        m_hubCalPrev->setGeometry({innerX + innerW - 2 * navSide - navGap, headerY, navSide, navSide});
        m_hubMonth->setGeometry({innerX, headerY, std::max(0.0, innerW - 2 * navSide - navGap - 6), headerH});

        const double weekdayY = headerY + headerH + (roomy ? 8 : 6);
        const double weekdayH = 12;
        const double cellW = innerW / 7.0;
        for (int i = 0; i < 7; ++i) {
            m_hubWeekdays[i]->setVisible(true);
            m_hubWeekdays[i]->setGeometry({innerX + i * cellW, weekdayY, cellW, weekdayH});
        }

        const double gridY = weekdayY + weekdayH + 1;
        const double footerH = roomy ? 0 : 22;
        const double footerGap = roomy ? 0 : 6;
        const double gridLimit = card.y + card.height - cpY - footerH - footerGap;
        const double gridAvail = std::max(40.0, gridLimit - gridY);
        const double rowGap = 1;
        const double cellH = std::clamp((gridAvail - 5 * rowGap) / 6.0, 8.0, roomy ? 34.0 : 24.0);
        const auto grid = islandCalendarMonth(m_hubData.calYear, m_hubData.calMonth,
                                              m_hubData.todayYear, m_hubData.todayMonth, m_hubData.todayDay);
        m_hubTodayCell = -1;
        m_selectedCell = -1;
        for (int i = 0; i < 42; ++i) {
            const int row = i / 7;
            const int col = i % 7;
            const IslandCalendarDay &day = grid.days[i];
            m_hubDates[i]->setVisible(true);
            m_hubDates[i]->setGeometry({innerX + col * cellW, gridY + row * (cellH + rowGap), cellW, cellH});
            m_hubDates[i]->setText(day.isBlank() ? std::string() : std::to_string(day.day));
            m_cellDays[size_t(i)] = day.day;
            const bool selected = !day.isBlank() && day.day == m_selectedDay;
            if (day.isToday) {
                m_hubDates[i]->setColor(ui::ColorRecipe(ui::Color::rgb(0xFFFFFFu)));
                m_hubDates[i]->setWeight(650);
            } else if (selected) {
                m_hubDates[i]->setColor(ui::ColorRecipe(ui::Color::rgb(0xFFFFFFu)));
                m_hubDates[i]->setWeight(600);
            } else {
                m_hubDates[i]->setColor(ui::ColorRecipe(islandTheme().textSecondary));
                m_hubDates[i]->setWeight(500);
            }
            if (day.isToday)
                m_hubTodayCell = i;
            if (selected)
                m_selectedCell = i;
        }
        if (!roomy) {
            const double footerY = card.y + card.height - cpY - footerH;
            m_hubFocusBtn->setVisible(true);
            m_focusButtonRect = {innerX, footerY, innerW, footerH};
            m_hubFocusBtn->setGeometry(m_focusButtonRect);
            m_hubFooter->setVisible(true);
            m_hubFocusLabel->setVisible(true);
            const double padX = 8;
            const double focusW = 54;
            const double gap = 6;
            m_hubFooter->setGeometry({innerX + padX, footerY,
                                      std::max(0.0, innerW - 2 * padX - focusW - gap), footerH});
            m_hubFocusLabel->setGeometry({innerX + innerW - padX - focusW, footerY, focusW, footerH});
        }
    };

    auto layoutNotifications = [&](double x, double y, double width, double availableHeight,
                                   double rowH, double rowGap, bool withFilters) {
        m_hubClearAll->setVisible(!m_hubData.notifications.empty());
        const double clearW = std::max(84.0, m_hubClearAll->labelSize().width + 4);
        m_hubClearAll->setGeometry({x + width - clearW, y - 2, clearW, 22});
        if (withFilters) {
            // The Notifikasi tab trades the section header for its category
            // pills: 22 px capsules, 6 px apart, 10 px above the list.
            m_hubNotifHeader->setVisible(false);
            m_hubNotifBadge->setVisible(false);
            double pillX = x;
            for (size_t i = 0; i < m_notifFilterButtons.size(); ++i) {
                const double pillW = std::max(34.0, m_notifFilterButtons[i]->labelSize().width + 22);
                m_notifFilterButtons[i]->setVisible(true);
                m_notifFilterButtons[i]->setGeometry({pillX, y - 1, pillW, 22});
                m_notifFilterRects.push_back(m_notifFilterButtons[i]->geometry());
                pillX += pillW + 6;
            }
            layoutNotificationRows(x, y + 32, width, availableHeight - 32, rowH, rowGap);
            return;
        }

        m_hubNotifHeader->setVisible(true);
        const double headerW = std::max(0.0, std::min(width * 0.6,
                                                      m_hubNotifHeader->preferredSize().width));
        m_hubNotifHeader->setGeometry({x, y, headerW, 18});
        const bool showBadge = m_hubData.unreadCount > 0;
        m_hubNotifBadge->setVisible(showBadge);
        if (showBadge) {
            const double badgeW = std::max(15.0, m_hubNotifBadge->preferredSize().width + 10);
            m_hubNotifBadge->setGeometry({x + headerW + 6, y + 1, badgeW, 15});
            m_notifBadgeRect = m_hubNotifBadge->geometry();
        }
        layoutNotificationRows(x, y + 29, width, availableHeight - 29, rowH, rowGap);
    };

    m_hubFooter->setFontSize(hubFont(10));
    m_hubFooter->setWeight(400);
    m_hubFooter->setColor(ui::ColorRecipe(ui::Color::rgb(0xC4C9D4u)));
    m_focusTimerLabel->setFontSize(hubFont(10));
    m_focusTimerText->setFontSize(hubFont(20));
    m_agendaTitle->setFontSize(hubFont(10.5));

    if (ringkasan) {
        const double gap = 12;
        const double innerW = std::max(0.0, bodyW - 2 * gap);
        const double colL = innerW * 0.39;
        const double colM = innerW * 0.36;
        const double colR = innerW - colL - colM;
        const double leftX = bodyX;
        const double midX = leftX + colL + gap;
        const double rightX = midX + colM + gap;

        // --- Zone 1: Now Playing + live tasks.
        const size_t liveCount = std::min(kLiveTaskRows, m_hubData.liveTasks.size());
        const double taskH = 34;
        const double taskGap = 6;
        const double tasksTotal = liveCount > 0 ? liveCount * taskH + (liveCount - 1) * taskGap + 6 : 0;
        const double cardH = std::max(80.0, bodyH - tasksTotal);
        m_nowPlayingRect = {leftX, bodyY, colL, cardH};
        const bool hasMedia = !m_hubData.mediaTitle.empty();
        if (hasMedia) {
            m_mediaArtRect = {leftX + 12, bodyY + 11, 52, 52};
            if (!m_mediaArt->source().empty()) {
                m_mediaArt->setVisible(true);
                m_mediaArt->setGeometry(m_mediaArtRect);
            }
            // The 20x13 equalizer sits at the card's top right, centred on the
            // cover art.
            m_mediaEqRect = {leftX + colL - 12 - 20, m_mediaArtRect.y + (52 - 13) / 2.0, 20, 13};
            const double metaX = m_mediaArtRect.x + 52 + 10;
            const double metaW = std::max(0.0, leftX + colL - 12 - 28 - metaX);
            m_mediaTitle->setVisible(true);
            m_mediaTitle->setGeometry({metaX, bodyY + 13, metaW, 18});
            m_mediaArtist->setVisible(true);
            m_mediaArtist->setGeometry({metaX, bodyY + 33, metaW, 16});

            const double controlH = 28;
            const double controlsY = bodyY + cardH - 11 - controlH;
            m_scrubberRect = {leftX + 12, controlsY - 7 - 5, std::max(0.0, colL - 24), 5};
            m_mediaPrev->setVisible(true);
            m_mediaPlay->setVisible(true);
            m_mediaNext->setVisible(true);
            const double btnsW = 26 + 6 + 28 + 6 + 26;
            const double bx = leftX + (colL - btnsW) / 2.0;
            m_mediaPrev->setGeometry({bx, controlsY + 1, 26, 26});
            m_mediaPlay->setGeometry({bx + 32, controlsY, 28, 28});
            m_mediaNext->setGeometry({bx + 66, controlsY + 1, 26, 26});
            m_mediaCurTime->setVisible(true);
            m_mediaCurTime->setGeometry({leftX + 12, controlsY + 7, 42, 14});
            m_mediaDuration->setVisible(true);
            m_mediaDuration->setGeometry({leftX + colL - 12 - 42, controlsY + 7, 42, 14});
        } else {
            const double iconSide = 36;
            m_mediaEmptyIconRect = {leftX + (colL - iconSide) / 2.0, bodyY + cardH / 2.0 - 46, iconSide, iconSide};
            m_mediaEmptyTitle->setVisible(true);
            m_mediaEmptyTitle->setGeometry({leftX + 10, bodyY + cardH / 2.0 - 2, colL - 20, 18});
            m_mediaEmptySubtitle->setVisible(true);
            m_mediaEmptySubtitle->setGeometry({leftX + 16, bodyY + cardH / 2.0 + 18, colL - 32, 32});
            // The CTA under the copy, kept inside the card's 11 px bottom pad.
            const double ctaH = 21;
            const double ctaW = std::max(70.0, m_mediaPlayLast->labelSize().width + 16);
            const double ctaY = std::min(bodyY + cardH / 2.0 + 56, bodyY + cardH - 11 - ctaH);
            m_mediaPlayLast->setVisible(true);
            m_mediaPlayLast->setGeometry({leftX + (colL - ctaW) / 2.0, ctaY, ctaW, ctaH});
        }
        for (size_t i = 0; i < liveCount; ++i) {
            const double ty = bodyY + cardH + 6 + i * (taskH + taskGap);
            m_liveTaskRects.push_back({leftX, ty, colL, taskH});
            // The 21 px action pill at the right of the row, then the
            // status/percentage and the title before it; the whole row centres
            // its content vertically (no progress bar under the text).
            const double pillH = 21;
            const double pillW = std::max(34.0, m_liveTaskCancels[i]->labelSize().width + 16);
            const ui::RectF pill{leftX + colL - 8 - pillW, ty + (taskH - pillH) / 2.0, pillW, pillH};
            m_liveTaskCancels[i]->setVisible(true);
            m_liveTaskCancels[i]->setGeometry(pill);
            m_liveTaskCancelRects.push_back(pill);
            const double statusW = 34;
            const double textY = ty + (taskH - 16) / 2.0;
            m_liveTaskPercents[i]->setVisible(true);
            m_liveTaskPercents[i]->setGeometry({pill.x - 6 - statusW, textY, statusW, 16});
            const double titleX = leftX + 10 + 16 + 7;
            m_liveTaskTitles[i]->setVisible(true);
            m_liveTaskTitles[i]->setGeometry(
                    {titleX, textY, std::max(0.0, pill.x - 6 - statusW - 6 - titleX), 16});
        }

        // --- Zone 2: grouped notifications.
        layoutNotifications(midX, bodyY, colM, bodyH, 44, 6, false);

        // --- Zone 3: mini calendar.
        layoutCalendar({rightX, bodyY, colR, bodyH}, false);
        m_hubFooter->setVisible(true);
        m_hubCalTitle->setVisible(false);
    } else if (notifTab) {
        layoutNotifications(bodyX, bodyY, bodyW, bodyH, 38, 5, true);
    } else if (kalenderTab) {
        const double gap = 14;
        const double calW = (bodyW - gap) * 0.48;
        layoutCalendar({bodyX, bodyY, calW, bodyH}, true);
        const double colX = bodyX + calW + gap;
        const double colW = bodyW - calW - gap;
        m_summaryCardRect = {colX, bodyY, colW, bodyH};
        const double focusH = 72;
        const double colGap = 10;
        const double agendaH = std::max(40.0, bodyH - focusH - colGap);
        m_agendaCardRect = {colX, bodyY, colW, agendaH};
        m_focusTimerCardRect = {colX, bodyY + agendaH + colGap, colW, focusH};

        // --- Agenda card: "AGENDA · 2 JANUARI 2027" + two rows.
        const double cardPadX = 12;
        const double cardPadY = 11;
        const double aInnerX = colX + cardPadX;
        const double aInnerW = std::max(0.0, colW - 2 * cardPadX);
        m_agendaTitle->setVisible(true);
        m_agendaTitle->setGeometry({aInnerX, bodyY + cardPadY, aInnerW, 14});
        const double listY = bodyY + cardPadY + 14 + 6;
        const double rowH = 24;
        const double rowGap = 6;
        for (int i = 0; i < 2; ++i) {
            const bool hasItem = size_t(i) < m_hubData.agendaItems.size();
            const ui::RectF row{aInnerX, listY + i * (rowH + rowGap), aInnerW, rowH};
            m_agendaRowRects.push_back(row);
            ui::Label *time = m_agendaTimes[size_t(i)];
            ui::Label *title = m_agendaItemTitles[size_t(i)];
            time->setVisible(hasItem);
            title->setVisible(hasItem);
            const double timeW = 38;
            const double contentX = row.x + 8;
            time->setGeometry({contentX, row.y + 5, timeW, rowH - 10});
            title->setGeometry({contentX + timeW + 8, row.y + 5,
                                std::max(0.0, row.width - 8 - timeW - 8 - 8), rowH - 10});
        }

        // --- Focus timer card: label + timer on the left, presets and actions
        // right-aligned on the right.
        const double fInnerX = colX + cardPadX;
        const double fInnerW = aInnerW;
        const double cardTop = m_focusTimerCardRect.y;
        const double rightY = cardTop + cardPadY;
        double presetWidths[3] = {0, 0, 0};
        double presetsTotal = 2 * 4;
        for (size_t i = 0; i < m_focusPresetButtons.size() && i < 3; ++i) {
            presetWidths[i] = std::max(34.0, m_focusPresetButtons[i]->labelSize().width + 20);
            presetsTotal += presetWidths[i];
        }
        double px = fInnerX + fInnerW - presetsTotal;
        for (size_t i = 0; i < m_focusPresetButtons.size() && i < 3; ++i) {
            m_focusPresetButtons[i]->setVisible(true);
            m_focusPresetButtons[i]->setGeometry({px, rightY, presetWidths[i], 22});
            px += presetWidths[i] + 4;
        }
        const double actionsY = rightY + 22 + 6;
        const double startW = std::max(48.0, m_focusStartPause->labelSize().width + 20);
        const double resetW = std::max(46.0, m_focusReset->labelSize().width + 16);
        const double resetX = fInnerX + fInnerW - resetW;
        const double startX = resetX - 5 - startW;
        m_focusStartPause->setVisible(true);
        m_focusStartPause->setGeometry({startX, actionsY, startW, 21});
        m_focusReset->setVisible(true);
        m_focusReset->setGeometry({resetX, actionsY, resetW, 21});

        const double labelH = 12;
        const double timerH = 24;
        const double blockH = labelH + 1 + timerH;
        const double leftY = cardTop + (focusH - blockH) / 2.0;
        const double leftW = std::max(0.0, std::min(100.0, startX - fInnerX - 8));
        m_focusTimerLabel->setVisible(true);
        m_focusTimerLabel->setGeometry({fInnerX, leftY, leftW, labelH});
        m_focusTimerText->setVisible(true);
        m_focusTimerText->setGeometry({fInnerX, leftY + labelH + 1, leftW, timerH});
    }
}

} // namespace bayu::shell
