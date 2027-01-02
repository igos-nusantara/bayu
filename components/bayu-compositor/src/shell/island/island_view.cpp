// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/island/island_view.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>

#include "shell/island/island_calendar.h"
#include "shell/island/island_theme.h"
#include "shell/island/island_action_view.h"
#include "shell/island/island_painters.h"
#include "shell/island/island_anim.h"

#include "base/i18n.h"
#include "base/locale.h"
#include "base/url.h"
#include "shell/controlcenter/panel_style.h"
#include "ui/image_view.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"

namespace bayu::shell {

using bayu::i18n::tr;

namespace {

// The title row's gap between the icon and the title.
constexpr double kIconGap = 10;
// The persistent clock chip's leading gap from the task content.
constexpr double kClockChipGap = 10;
// The collapsed pill's gap between the icon and the title.
constexpr double kCollapsedGap = 8;
// The close button's side and the title's right gap to it.
constexpr double kCloseSize = 26;
constexpr double kTitleCloseGap = 8;
// The subtitle line's height and the percent label's width.
constexpr double kSubtitleHeight = 16;
constexpr double kPercentWidth = 44;
// The collapsed privacy indicators: one 14 px icon per active sensor.
constexpr double kPrivacyIconSize = 14;
constexpr double kPrivacyIconGap = 2;

// The expanded media card's 1 px cover-art hairline: added after the artwork
// ImageView so it paints over the decoded pixels.
class IslandArtFrame final : public ui::View
{
protected:
    void paint(ui::Painter &painter) override
    {
        painter.strokeRoundedRect(localRect(), 10, ui::Color::rgb(0xFFFFFFu).withAlpha(0.12), 1);
    }
};
} // namespace

// --- IslandView ---

IslandView::IslandView()
    : m_idleHub(this, onCalendarPrev, onCalendarNext, onHubToggle, onNotificationTaken, onHubTaskAction)
{

    setTracksHover(true);
    // Content clips to the morphing card, so the expanded-only rows are
    // revealed as the island grows instead of overflowing it.
    setClipsChildren(true);
    // The Dynamic Island look: a dark pill in both themes, so the content is
    // light over it — white title, a slightly dimmer subtitle and percent.
    // The album art: a rounded square covering its box, as Apple's cover art.
    // Shown when the activity carries an artUrl; otherwise the icon is drawn
    // as a tinted circle in paint().
    m_art = addChild<ui::ImageView>();
    m_art->setFillMode(ui::ImageView::FillMode::PreserveAspectCrop);
    m_art->setCornerRadius(10);
    m_artFrame = addChild<IslandArtFrame>();
    m_artFrame->setVisible(false);
    // The eyebrow: a small tracked uppercase line above the title (e.g.
    // "NOW PLAYING"), giving the card its typographic hierarchy.
    m_eyebrow = addChild<ui::Label>();
    m_eyebrow->setFontSize(11);
    m_eyebrow->setWeight(600);
    m_eyebrow->setElide(ui::Label::Elide::Right);
    m_eyebrow->setColor(ui::ColorRecipe(islandMutedText()));
    // The title's viewport clips the sliding label, so a long title scrolls
    // inside its slot instead of eliding or escaping into neighbouring zones.
    m_titleClip = addChild<ui::View>();
    m_titleClip->setClipsChildren(true);
    m_title = m_titleClip->addChild<MarqueeLabel>();
    m_title->setFontSize(13);
    m_title->setWeight(600);
    // No ellipsis: the clip viewport hides the overflow while scrolling.
    m_title->setElide(ui::Label::Elide::None);
    // Tabular numerals so the idle clock's digits never jitter as they tick.
    m_title->setFontFeatures({{"tnum", 1}});
    m_title->setColor(ui::ColorRecipe(islandText()));
    m_subtitle = addChild<ui::Label>();
    m_subtitle->setFontSize(IslandMetrics::kExpandedArtistSize);
    m_subtitle->setElide(ui::Label::Elide::Right);
    m_subtitle->setFontFeatures({{"tnum", 1}});
    m_subtitle->setColor(ui::ColorRecipe(islandMutedText()));
    m_progress = addChild<ui::Label>();
    m_progress->setFontSize(11);
    m_progress->setTextAlignment(ui::Label::TextAlignment::Right);
    m_progress->setFontFeatures({{"tnum", 1}});
    m_progress->setColor(ui::ColorRecipe(islandText()));
    // The scrubber's total-time timestamp, right of the track.
    m_progressRemaining = addChild<ui::Label>();
    m_progressRemaining->setFontSize(11);
    m_progressRemaining->setFontFeatures({{"tnum", 1}});
    m_progressRemaining->setTextAlignment(ui::Label::TextAlignment::Right);
    m_progressRemaining->setColor(ui::ColorRecipe(islandMutedText()));
    m_close = addChild<IslandActionView>("×");
    m_close->onTaken = [this] {
        if (onActionTaken)
            onActionTaken("close");
    };
    for (size_t i = 0; i < IslandActivity::kMaxActions; ++i)
        m_actions.push_back(addChild<IslandActionView>());
    // The collapsed bar's secondary bubble (a compact label) and overflow
    // cluster (a round button carrying the +N badge).
    m_secondary = addChild<ui::Label>();
    m_secondary->setFontSize(13);
    m_secondary->setWeight(600);
    m_secondary->setTextAlignment(ui::Label::TextAlignment::Center);
    m_secondary->setVerticallyCentered(true);
    m_secondary->setElide(ui::Label::Elide::Right);
    m_secondary->setColor(ui::ColorRecipe(islandText()));
    m_overflow = addChild<IslandActionView>();
    m_overflow->setCircular(true, IslandMetrics::kCollapsedHeight);
    m_overflow->setPrimary(true);
    m_overflow->setFill(0x141826u);
    m_overflow->onTaken = [this] {
        if (onOverflowTaken)
            onOverflowTaken();
    };
    m_overflow->setVisible(false);
    // The collapsed multi-task notch's labels: one per item slot (a media
    // slot leaves its label empty) plus the overflow "+N" label.
    for (int i = 0; i < int(IslandMetrics::kMaxCollapsedTasks) + 1; ++i) {
        ui::Label *label = addChild<ui::Label>();
        label->setFontSize(12);
        label->setWeight(600);
        label->setFontFeatures({{"tnum", 1}});
        label->setElide(ui::Label::Elide::None);
        label->setVerticallyCentered(true);
        label->setColor(ui::ColorRecipe(islandText()));
        label->setVisible(false);
        m_barLabels.push_back(label);
    }
    // The expanded media card's compact active-task rows: one title and one
    // tabular percentage per row (download / file-copy stacked under controls).
    for (int i = 0; i < IslandMetrics::kMaxExpandedTaskRows; ++i) {
        ui::Label *title = addChild<ui::Label>();
        title->setFontSize(12);
        title->setWeight(600);
        title->setElide(ui::Label::Elide::Right);
        title->setColor(ui::ColorRecipe(islandText()));
        title->setVisible(false);
        m_taskTitles.push_back(title);
        ui::Label *percent = addChild<ui::Label>();
        percent->setFontSize(12);
        percent->setWeight(600);
        percent->setFontFeatures({{"tnum", 1}});
        percent->setTextAlignment(ui::Label::TextAlignment::Right);
        percent->setColor(ui::ColorRecipe(islandAccent()));
        percent->setVisible(false);
        m_taskPercents.push_back(percent);
    }
    // The persistent clock+date chip: small, tabular, never elided.
    m_clock = addChild<ui::Label>();
    m_clock->setFontSize(12);
    m_clock->setWeight(600);
    m_clock->setFontFeatures({{"tnum", 1}});
    m_clock->setElide(ui::Label::Elide::None);
    m_clock->setVerticallyCentered(true);
    m_clock->setColor(ui::ColorRecipe(islandText()));
    m_clock->setVisible(false);
    // The idle pill's two-tier clock: the date (small, muted) above the
    // time (larger, semibold), both tabular.
    m_idleDate = addChild<ui::Label>();
    m_idleDate->setFontSize(11);
    m_idleDate->setWeight(400);
    m_idleDate->setFontFeatures({{"tnum", 1}});
    m_idleDate->setElide(ui::Label::Elide::None);
    m_idleDate->setColor(ui::ColorRecipe(islandText().withAlpha(0.68)));
    m_idleDate->setVisible(false);
    // The middot separator is its own label, so the gap either side of it is
    // the same value and the date/time pair stays optically symmetric.
    m_idleDot = addChild<ui::Label>();
    m_idleDot->setFontSize(11);
    m_idleDot->setWeight(400);
    m_idleDot->setElide(ui::Label::Elide::None);
    m_idleDot->setColor(ui::ColorRecipe(islandMutedText()));
    m_idleDot->setVisible(false);
    m_idleTime = addChild<ui::Label>();
    m_idleTime->setFontSize(14);
    m_idleTime->setWeight(600);
    m_idleTime->setFontFeatures({{"tnum", 1}});
    m_idleTime->setElide(ui::Label::Elide::None);
    m_idleTime->setColor(ui::ColorRecipe(islandText().withAlpha(0.94)));
    m_idleTime->setVisible(false);
    // The Overflow Drawer: a section-title header with a 20 px collapse
    // button, the empty-state line, and one title/subtitle row plus a 20 px
    // individual close button per running activity.
    m_drawerTitle = addChild<ui::Label>();
    m_drawerTitle->setFontSize(kDrawerTitleSize);
    m_drawerTitle->setWeight(650);
    m_drawerTitle->setLetterSpacing(0.63);
    m_drawerTitle->setVerticallyCentered(true);
    m_drawerTitle->setElide(ui::Label::Elide::Right);
    m_drawerTitle->setColor(ui::ColorRecipe(islandMutedText()));
    m_drawerTitle->setVisible(false);
    m_drawerEmpty = addChild<ui::Label>();
    m_drawerEmpty->setFontSize(12);
    m_drawerEmpty->setTextAlignment(ui::Label::TextAlignment::Center);
    m_drawerEmpty->setVerticallyCentered(true);
    m_drawerEmpty->setColor(ui::ColorRecipe(islandMutedText()));
    m_drawerEmpty->setText(tr("Tidak ada aktivitas aktif"));
    m_drawerEmpty->setVisible(false);
    for (int i = 0; i < 6; ++i) {
        ui::Label *row = addChild<ui::Label>();
        row->setFontSize(12);
        row->setWeight(600);
        row->setElide(ui::Label::Elide::Right);
        row->setColor(ui::ColorRecipe(islandText()));
        row->setVisible(false);
        m_drawerRows.push_back(row);
        ui::Label *sub = addChild<ui::Label>();
        sub->setFontSize(kDrawerSubtitleSize);
        sub->setElide(ui::Label::Elide::Right);
        sub->setColor(ui::ColorRecipe(islandMutedText()));
        sub->setVisible(false);
        m_drawerSubtitles.push_back(sub);
    }
    for (int i = 0; i < 6; ++i) {
        IslandActionView *close = addChild<IslandActionView>();
        close->setStyle(IslandActionView::Style::TinyIcon);
        close->setVisible(false);
        close->setEnabled(false);
        m_drawerCloseButtons.push_back(close);
    }
    m_drawerClose = addChild<IslandActionView>();
    m_drawerClose->setStyle(IslandActionView::Style::TinyIcon);
    m_drawerClose->onTaken = [this] {
        if (onDismiss)
            onDismiss();
    };
    m_drawerClose->setVisible(false);
    m_drawerClose->setEnabled(false);
    // The privacy card's two sensor rows (camera, microphone).
    for (int i = 0; i < 2; ++i) {
        ui::Label *name = addChild<ui::Label>();
        name->setFontSize(12);
        name->setWeight(600);
        name->setElide(ui::Label::Elide::Right);
        name->setColor(ui::ColorRecipe(islandText()));
        name->setVisible(false);
        m_privacyNames.push_back(name);
        ui::Label *detail = addChild<ui::Label>();
        detail->setFontSize(10.5);
        detail->setElide(ui::Label::Elide::Right);
        detail->setColor(ui::ColorRecipe(islandMutedText()));
        detail->setVisible(false);
        m_privacyDetails.push_back(detail);
        ui::Label *status = addChild<ui::Label>();
        status->setFontSize(10);
        status->setWeight(600);
        status->setTextAlignment(ui::Label::TextAlignment::Center);
        status->setVerticallyCentered(true);
        status->setColor(ui::ColorRecipe(islandPrivacySensorColor(i == 0)));
        status->setVisible(false);
        m_privacyStatuses.push_back(status);
    }
    // An empty activity snaps to the pill's minimum, so the first frame is
    // never zero-sized.
    updateGeometry(false);
}

IslandView::~IslandView() = default;

void IslandView::setActivity(const IslandActivity &activity, bool animate)
{
    m_activity = activity;
    rebuildContent();
    updateGeometry(animate);
}

void IslandView::updateScrubber(double position, double length)
{
    // Only a media card carries the elapsed/remaining scrubber; other
    // activities keep their percent.
    if (m_activity.category != IslandActivity::Category::Media)
        return;
    m_activity.position = position;
    m_activity.length = length;
    m_activity.progress = length > 0 ? IslandActivity::clampPercent(position / length * 100.0) : 0.0;
    // The timestamps are normally set in rebuildContent; refresh them here so
    // the scrubber advances without a full content rebuild.
    m_progress->setText(islandFormatTime(m_activity.position));
    if (length > 0) {
        m_progressRemaining->setText(islandFormatTime(length));
        m_progressRemaining->setVisible(true);
    } else {
        m_progressRemaining->setVisible(false);
    }
    requestPaint();
}

std::string IslandView::privacyDetailText(bool camera) const
{
    const size_t index = camera ? 0 : 1;
    return index < m_privacyDetails.size() ? m_privacyDetails[index]->text() : std::string();
}

void IslandView::setClockText(const std::string &text)
{
    if (text == m_clockText)
        return;
    m_clockText = text;
    m_clock->setText(text);
    // The idle pill splits the same text into its two tiers: date and time,
    // with the middot separator as its own label so both gaps match. Any dot
    // the chip text already carries is dropped; the separator is added once.
    std::string date, time;
    islandSplitClockTitle(text, date, time);
    for (;;) {
        while (!date.empty() && date.back() == ' ')
            date.pop_back();
        if (date.size() >= 2 && date.compare(date.size() - 2, 2, "\xC2\xB7") == 0) {
            date.erase(date.size() - 2);
            continue;
        }
        break;
    }
    const bool separated = !date.empty() && !time.empty();
    m_idleDate->setText(date);
    m_idleDot->setText(separated ? "\xC2\xB7" : std::string());
    m_idleTime->setText(time);
    m_idleDateSize = date.empty() ? ui::SizeF{} : m_idleDate->preferredSize();
    m_idleDotSize = separated ? m_idleDot->preferredSize() : ui::SizeF{};
    m_idleTimeSize = time.empty() ? ui::SizeF{} : m_idleTime->preferredSize();
    m_clockSize = text.empty() ? ui::SizeF{} : m_clock->preferredSize();
    refreshBarPlan();
    computeGeometry();
    m_drawn = lerpGeometry(m_collapsedGeometry, m_expandedGeometry, m_morphProgress);
    if (onGeometryChanged)
        onGeometryChanged(m_drawn);
    requestLayout();
    requestPaint();
}

void IslandView::setExpanded(bool expanded, bool animate)
{
    if (expanded == m_expanded)
        return;
    m_expanded = expanded;
    if (expanded && m_breath)
        m_breath->setHovered(false);
    if (!expanded) {
        m_adjustingLevel = false;
        m_lastLevelFraction = -1;
    }
    updateGeometry(animate);
}

void IslandView::setExpansion(IslandExpansion expansion)
{
    if (expansion == m_expansion)
        return;
    m_expansion = expansion;
    // Both the content's styling and the geometry follow the expansion mode,
    // so a switch rebuilds them; updateGeometry(false) snaps to the new
    // shape, and the caller's setExpanded(true) animates from there.
    rebuildContent();
    updateGeometry(false);
}

void IslandView::setSlots(const IslandSlots &slots)
{
    m_slots = slots;
    // The secondary bubble names the second activity; the overflow cluster
    // carries the +N badge.
    if (m_slots.secondary) {
        const std::string &title = m_slots.secondary->title;
        m_secondary->setText(title.empty() ? m_slots.secondary->id : title);
        m_secondarySize = m_secondary->preferredSize();
    } else {
        m_secondary->setText({});
        m_secondarySize = ui::SizeF{};
    }
    m_overflow->setLabel(m_barPlan.overflowCount > 0
                                  ? "+" + std::to_string(m_barPlan.overflowCount)
                                  : std::string());
    // The Overflow Drawer's rows: every running activity in the spec's
    // row_order (recording, media, download, filecopy, privacy), with a
    // concise subtitle and an individual 20 px close button.
    m_drawerActivities = islandDrawerItems(m_slots);
    m_drawerIds.clear();
    std::string drawerTitle = tr("Aktivitas Berjalan");
    for (char &c : drawerTitle)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    drawerTitle += " (" + std::to_string(m_drawerActivities.size()) + ")";
    m_drawerTitle->setText(drawerTitle);
    for (size_t i = 0; i < m_drawerRows.size(); ++i) {
        if (i < m_drawerActivities.size()) {
            const IslandActivity &a = *m_drawerActivities[i];
            m_drawerRows[i]->setText(a.title.empty() ? a.id : a.title);
            std::string sub;
            const int rank = islandDrawerRowRank(a);
            if (rank == 0) {
                sub = islandFormatTime(a.position);
            } else if (rank == 1) {
                sub = a.subtitle;
                if (sub.find("Sedang diputar") == std::string::npos)
                    sub = sub.empty() ? std::string(tr("Sedang diputar"))
                                      : sub + " \xC2\xB7 " + tr("Sedang diputar");
            } else if (rank == 2) {
                sub = a.kind == IslandActivity::Kind::Progress
                        ? std::string(tr("Mengunduh")) + " \xC2\xB7 " + percentText(a.progress)
                        : a.subtitle;
            } else if (rank == 3) {
                sub = a.kind == IslandActivity::Kind::Progress
                        ? percentText(a.progress) + " " + tr("selesai")
                        : a.subtitle;
            } else if (rank == 4) {
                std::vector<std::string> apps;
                auto appendApp = [&apps](const std::string &app) {
                    if (!app.empty() && std::find(apps.begin(), apps.end(), app) == apps.end())
                        apps.push_back(app);
                };
                for (const std::string &app : a.cameraUsers)
                    appendApp(app);
                for (const std::string &app : a.microphoneUsers)
                    appendApp(app);
                for (const std::string &app : apps) {
                    if (!sub.empty())
                        sub += ", ";
                    sub += app;
                }
                if (sub.empty())
                    sub = a.subtitle;
            } else {
                if (a.kind == IslandActivity::Kind::Progress)
                    sub = percentText(a.progress);
                if (!a.subtitle.empty())
                    sub = sub.empty() ? a.subtitle : sub + " \xC2\xB7 " + a.subtitle;
            }
            m_drawerSubtitles[i]->setText(sub);
            m_drawerIds.push_back(a.id);
            m_drawerCloseButtons[i]->onTaken = [this, id = a.id] {
                if (onDrawerRowActionTaken)
                    onDrawerRowActionTaken(id, "close");
            };
        } else {
            m_drawerRows[i]->setText({});
            m_drawerSubtitles[i]->setText({});
            m_drawerCloseButtons[i]->onTaken = nullptr;
        }
    }
    // Kick the elastic gap when the bar's composition changes: a task joins
    // and the slots spring apart from a compressed gap, or one leaves and
    // they spring together from a stretched one. The bar's width is built
    // from the gap, so the whole bar breathes with it.
    int shown = 0;
    if (m_slots.primary)
        ++shown;
    if (m_slots.secondary && m_secondarySize.width > 0)
        ++shown;
    if (m_slots.privacy)
        ++shown;
    if (!m_slots.overflow.empty())
        ++shown;
    if (shown != m_shownCount) {
        const double from = shown > m_shownCount ? IslandMetrics::kElasticGap * 0.5
                                                 : IslandMetrics::kElasticGap * 1.5;
        m_shownCount = shown;
        if (window()) {
            if (!m_gap)
                m_gap = std::make_unique<IslandGap>(window());
            m_gap->onGap = [this] {
                computeGeometry();
                m_drawn = lerpGeometry(m_collapsedGeometry, m_expandedGeometry, m_morphProgress);
                if (onGeometryChanged)
                    onGeometryChanged(m_drawn);
                requestLayout();
                requestPaint();
            };
            m_gap->kick(from);
        }
    }
    updateGeometry(true);
}

void IslandView::setIdleBadge(int unreadCount, bool dndActive)
{
    if (unreadCount == m_unreadCount && dndActive == m_dndActive)
        return;
    m_unreadCount = unreadCount;
    m_dndActive = dndActive;
    // The crisp count over the amber unread pill; two digits fit, larger
    // counts collapse to "99+".
    if (m_idleHub.badgeLabel())
        m_idleHub.badgeLabel()->setText(unreadCount > 99 ? "99+" : std::to_string(unreadCount));
    // The indicator only reserves bar width while it is shown, so the idle
    // pill's geometry follows the badge state.
    computeGeometry();
    m_drawn = lerpGeometry(m_collapsedGeometry, m_expandedGeometry, m_morphProgress);
    if (onGeometryChanged)
        onGeometryChanged(m_drawn);
    requestLayout();
    requestPaint();
}

void IslandView::setIdleHubData(const IslandIdleHubData &data)
{
    m_idleHub.setData(data);
    requestLayout();
    requestPaint();
}

void IslandView::setPresence(double presence)
{
    presence = std::clamp(presence, 0.0, 1.0);
    setOpacity(presence);
    ui::Transform transform;
    transform.scale = kPresenceScaleMin + (1.0 - kPresenceScaleMin) * presence;
    setTransform(transform);
}

void IslandView::rebuildContent()
{
    // The album art: resolve the activity's artUrl to a local file, as the
    // control centre's media tile does — file:// URLs and bare paths become a
    // path; remote (http) art is skipped, leaving the drawn icon.
    std::string art;
    if (base::url::isLocalFile(m_activity.artUrl))
        art = base::url::toLocalFile(m_activity.artUrl).value_or(std::string());
    else if (m_activity.artUrl.starts_with("/"))
        art = m_activity.artUrl;
    m_art->setSource(art);
    const bool mediaCardStyle = m_activity.category == IslandActivity::Category::Media
                                && m_expansion == IslandExpansion::Card;
    const bool transferCardStyle = m_expansion != IslandExpansion::Drawer
                                   && m_expansion != IslandExpansion::IdleHub
                                   && islandIsTransferActivity(m_activity);
    const bool recordingCardStyle = m_activity.id == "recording"
                                    && m_expansion != IslandExpansion::Drawer
                                    && m_expansion != IslandExpansion::IdleHub;
    const bool privacyCardStyle = m_activity.id.rfind("privacy", 0) == 0
                                  && m_expansion != IslandExpansion::Drawer
                                  && m_expansion != IslandExpansion::IdleHub;
    // The eyebrow: a small tracked uppercase line naming the activity's kind.
    std::string eyebrow;
    switch (m_activity.category) {
    case IslandActivity::Category::Media:
        eyebrow = tr("Now playing");
        break;
    case IslandActivity::Category::LiveProgress:
        eyebrow = tr("In progress");
        break;
    case IslandActivity::Category::ActiveCallRecording:
        eyebrow = tr("Recording");
        break;
    case IslandActivity::Category::CriticalAlert:
        eyebrow = tr("Alert");
        break;
    case IslandActivity::Category::TransientHUD:
    case IslandActivity::Category::Idle:
        break;
    }
    if (transferCardStyle)
        eyebrow.clear();
    for (char &c : eyebrow)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    m_eyebrow->setText(eyebrow);
    m_title->setText(recordingCardStyle ? tr("Merekam Layar")
                     : (privacyCardStyle ? tr("Sensor Privasi Aktif") : m_activity.title));
    if (m_activity.id == "recording") {
        std::string line = islandFormatTime(std::max(0.0, m_activity.position));
        if (!m_activity.subtitle.empty())
            line += " · " + m_activity.subtitle;
        m_subtitle->setText(line);
        m_subtitle->setColor(ui::ColorRecipe(ui::Color::rgb(kRecordingColor)));
    } else {
        m_subtitle->setText(transferCardStyle ? islandTransferMeta(m_activity)
                                              : m_activity.subtitle);
        m_subtitle->setColor(ui::ColorRecipe(
                transferCardStyle && islandTransferFailed(m_activity)
                        ? islandTransferAccent(m_activity)
                        : (mediaCardStyle || transferCardStyle) ? islandTheme().textSecondary
                                                                : islandMutedText()));
    }
    m_subtitle->setFontSize(transferCardStyle ? 12.0
                            : (recordingCardStyle ? kRecordingCardSubtitleSize
                                                  : IslandMetrics::kExpandedArtistSize));
    m_subtitle->setWeight(transferCardStyle ? 500 : (recordingCardStyle ? 600 : 400));
    if (m_privacyNames.size() == 2 && privacyCardStyle) {
        const auto detail = [](const std::vector<std::string> &users) {
            std::string line = "Digunakan oleh ";
            if (users.empty())
                return line + "—";
            for (size_t i = 0; i < users.size(); ++i) {
                if (i > 0)
                    line += ", ";
                line += users[i];
            }
            return line;
        };
        m_privacyNames[0]->setText(privacyHasSensor(m_activity, "camera")
                                           ? std::string("Kamera") : std::string());
        m_privacyDetails[0]->setText(detail(m_activity.cameraUsers));
        m_privacyStatuses[0]->setText("Aktif");
        m_privacyNames[1]->setText(privacyHasSensor(m_activity, "microphone")
                                           ? std::string("Mikrofon") : std::string());
        m_privacyDetails[1]->setText(detail(m_activity.microphoneUsers));
        m_privacyStatuses[1]->setText("Aktif");
    }
    // The scrubber: the media card shows elapsed (and, when the player reports
    // its track length, remaining) timestamps; the other activities show a
    // percent.
    if (m_activity.category == IslandActivity::Category::Media) {
        m_progress->setFontSize(mediaCardStyle ? IslandMetrics::kMediaCardTimeSize : 11);
        m_progress->setWeight(400);
        m_progressRemaining->setFontSize(mediaCardStyle ? IslandMetrics::kMediaCardTimeSize : 11);
        m_progressRemaining->setWeight(400);
        m_progress->setText(islandFormatTime(m_activity.position));
        m_progress->setTextAlignment(ui::Label::TextAlignment::Left);
        m_progress->setColor(ui::ColorRecipe(islandMutedText()));
        m_progressRemaining->setTextAlignment(ui::Label::TextAlignment::Right);
        m_progressRemaining->setColor(ui::ColorRecipe(islandMutedText()));
        if (m_activity.length > 0) {
            m_progressRemaining->setText(islandFormatTime(m_activity.length));
            m_progressRemaining->setVisible(true);
        } else {
            m_progressRemaining->setVisible(false);
        }
    } else if (m_activity.kind == IslandActivity::Kind::Progress) {
        if (transferCardStyle) {
            // The Live Activity card folds the percentage into the single
            // metadata line; no separate hero metric or footer remains.
            m_progress->setFontSize(12.0);
            m_progress->setWeight(600);
            m_progress->setText({});
            m_progress->setColor(ui::ColorRecipe(islandTransferAccent(m_activity)));
            m_progressSize = {};
            m_progressRemaining->setFontSize(11.0);
            m_progressRemaining->setWeight(400);
            m_progressRemaining->setText({});
            m_progressRemaining->setTextAlignment(ui::Label::TextAlignment::Left);
            m_progressRemaining->setColor(ui::ColorRecipe(islandMutedText()));
        } else {
            const bool osdHud = islandLevelHudIsOsd(m_activity);
            m_progress->setFontSize(osdHud ? kOsdHudPctSize : 11);
            m_progress->setWeight(osdHud ? 650 : 400);
            m_progressRemaining->setFontSize(11.0);
            m_progressRemaining->setWeight(400);
            char percent[8];
            std::snprintf(percent, sizeof percent, "%d%%",
                          int(std::lround(m_activity.progress)));
            m_progress->setText(percent);
            m_progress->setTextAlignment(ui::Label::TextAlignment::Right);
            m_progress->setColor(ui::ColorRecipe(islandText()));
            m_progressSize = {};
            m_progressRemaining->setText({});
            m_progressRemaining->setTextAlignment(ui::Label::TextAlignment::Right);
            m_progressRemaining->setColor(ui::ColorRecipe(islandMutedText()));
        }
        m_progressRemaining->setVisible(false);
    } else {
        m_progress->setFontSize(11);
        m_progress->setWeight(400);
        m_progressRemaining->setFontSize(11);
        m_progressRemaining->setWeight(400);
        m_progress->setText({});
        m_progress->setColor(ui::ColorRecipe(islandMutedText()));
        m_progressSize = {};
        m_progressRemaining->setText({});
        m_progressRemaining->setVisible(false);
    }
    // Every pill inside the obsidian notch is dark-on-dark in both themes:
    // a translucent white surface with a hairline, never a Light-Mode white
    // plate over the obsidian shell.
    constexpr uint32_t kPillFill = 0x1B1E28u; // ~7% white over the obsidian shell
    m_overflow->setFill(kPillFill);
    m_close->setStyle((mediaCardStyle || transferCardStyle || privacyCardStyle)
                              ? IslandActionView::Style::TinyIcon
                              : IslandActionView::Style::Pill);
    m_close->setPillBorder(0);
    m_close->setFill(kPillFill);
    const uint32_t transferSemantic = islandTransferAccent(m_activity).argb() & 0xFFFFFFu;
    const bool transferActive = transferCardStyle && !islandTransferFailed(m_activity)
                                && !islandTransferComplete(m_activity);
    m_actionWidths.clear();
    m_actionHeights.clear();
    for (size_t i = 0; i < m_actions.size(); ++i) {
        if (i < m_activity.actions.size()) {
            const IslandActivity::Action &action = m_activity.actions[i];
            IslandActionView *view = m_actions[i];
            view->setLabel(action.label);
            // Reset recycled action views to the default pill before applying
            // this activity's own style.
            view->setStyle(IslandActionView::Style::Pill);
            view->setCircular(false);
            view->setMediaControl(false, false);
            view->setPrimary(false);
            view->setActive(false);
            view->setAccent(0);
            view->setToggleIcon(IslandActionView::ToggleIcon::None);
            view->setCircleOutline(true);
            view->setCircleSurface(0, 0.0, 0.0, 0);
            view->setPillHeight(IslandMetrics::kActionHeight);
            view->setPillShape(0, false);
            view->setLabelFont(12.0, 400);
            view->setFill(m_activity.id == "recording" ? kRecordingColor : kPillFill);
            view->setPillBorder(0);
            view->setPillInk(0);
            view->setIconFile({});
            if (recordingCardStyle) {
                // single.recording stop_btn: a full-width 34 px coral button
                // with 10 px corners, a 10 px white stop glyph and 12 px/650
                // "Hentikan Rekaman" ink (no outline).
                const bool stop = action.id == "stop";
                if (stop)
                    view->setLabel(tr("Hentikan Rekaman"));
                view->setFill(kRecordingColor);
                view->setPillInk(0xFFFFFFu);
                view->setPillBorder(0);
                view->setPillHeight(kRecordingCardButton);
                view->setPillShape(kRecordingCardRadius, stop);
                view->setLabelFont(12.0, 650);
            }
            if (m_activity.category == IslandActivity::Category::Media
                && m_expansion != IslandExpansion::Compact) {
                // The media controls follow single.media: the 28 px
                // play/pause disc in tokMedia, flanked by 26 px whiteA08
                // skips.
                const bool primary = m_activity.actions.size() == 3 && i == 1;
                view->setCircular(true, primary ? IslandMetrics::kMediaActionHeight
                                                : IslandMetrics::kMediaActionSmall);
                view->setMediaControl(true, primary);
            }
            if (transferCardStyle) {
                const bool secondaryAction = action.id == "cancel" || action.id == "close"
                                          || action.id == "dismiss";
                const bool primaryAction = !secondaryAction
                        && (action.id == "open-folder" || action.id == "open"
                            || action.label.rfind("Buka", 0) == 0);
                if (primaryAction) {
                    // Buka Folder: one 32 px solid tokMedia circle with a crisp
                    // white folder glyph, no outline.
                    view->setStyle(IslandActionView::Style::Toggle);
                    view->setCircular(true, IslandMetrics::kTransferCardButton);
                    view->setCircleOutline(false);
                    view->setActive(true);
                    view->setAccent(0xFFFFFFu);
                    view->setToggleIcon(IslandActionView::ToggleIcon::Folder);
                    view->setCircleSurface(kMediaColor, 1.0, 1.0, kMediaHoverColor);
                    view->setFill(kMediaColor);
                } else if (transferActive) {
                    // Active controls: two 32 px borderless circular buttons.
                    view->setStyle(IslandActionView::Style::Toggle);
                    view->setCircular(true, IslandMetrics::kTransferCardButton);
                    view->setCircleOutline(false);
                    view->setActive(true);
                    if (secondaryAction) {
                        view->setAccent(islandTheme().textPrimary.argb() & 0xFFFFFFu);
                        view->setToggleIcon(IslandActionView::ToggleIcon::Clear);
                        view->setCircleSurface(0xFFFFFFu, 0.10, 0.18);
                    } else {
                        const bool paused = action.id == "resume" || action.id == "play"
                                            || action.label.rfind("Lanjut", 0) == 0;
                        view->setAccent(transferSemantic);
                        view->setToggleIcon(paused ? IslandActionView::ToggleIcon::Play
                                                   : IslandActionView::ToggleIcon::Pause);
                        view->setCircleSurface(transferSemantic, 0.20, 0.28);
                    }
                } else {
                    // Error close: one 32 px whiteA10 (hover A18) circle with
                    // the textPrimary vector x, no outline.
                    view->setStyle(IslandActionView::Style::Toggle);
                    view->setCircular(true, IslandMetrics::kTransferCardButton);
                    view->setCircleOutline(false);
                    view->setActive(true);
                    view->setAccent(islandTheme().textPrimary.argb() & 0xFFFFFFu);
                    view->setToggleIcon(IslandActionView::ToggleIcon::Clear);
                    view->setCircleSurface(0xFFFFFFu, 0.10, 0.18);
                    view->setFill(0xFFFFFFu);
                }
            }
            // The shell's symbolic icons rather than font glyphs, whose
            // coverage varies by font (the play/pause/skip glyphs are missing
            // from many); the icon stands in for the label.
            if (!transferCardStyle && !action.icon.empty())
                view->setIconFile(panel::artwork(action.icon, islandDark()));
            view->onTaken = [this, id = action.id] {
                if (onActionTaken)
                    onActionTaken(id);
            };
            m_actionWidths.push_back(view->preferredSize().width);
            m_actionHeights.push_back(view->preferredSize().height);
        } else {
            m_actions[i]->onTaken = nullptr;
            m_actionWidths.push_back(0);
            m_actionHeights.push_back(0);
        }
    }
    // Cache the measurements layout() needs every morph tick, so a morph
    // costs no text measuring. Measure the notch title (13 px medium) and the
    // expanded title (14.5 px semibold for the media card, 15 px otherwise),
    // then restore the live state.
    const double expandedTitleSize = mediaCardStyle ? IslandMetrics::kMediaCardTitleSize
                                     : (transferCardStyle ? 14.0
                                     : (recordingCardStyle ? kRecordingCardTitleSize
                                     : (privacyCardStyle ? 12.0
                                                         : IslandMetrics::kExpandedTitleSize)));
    const int expandedTitleWeight = (mediaCardStyle || recordingCardStyle || privacyCardStyle)
                                            ? 650 : 600;
    m_title->setFontSize(13);
    m_title->setWeight(600);
    m_barTitleSize = m_title->preferredSize();
    m_title->setFontSize(expandedTitleSize);
    m_title->setWeight(expandedTitleWeight);
    m_titleSize = m_title->preferredSize();
    m_title->setFontSize(m_titleCompact ? 13 : expandedTitleSize);
    m_title->setWeight(m_titleCompact ? 600 : expandedTitleWeight);
    m_eyebrowSize = m_eyebrow->preferredSize();
    resetMarquee();
    // The media visualizer pulses while the activity wants continuous frames
    // (an animated visualizer or equalizer); otherwise it stays idle. The
    // play-ring spring keeps ticking through the pause transition too, so the
    // ring eases its glow and spin to rest instead of freezing.
    if (!m_ringSpring)
        m_ringSpring = std::make_unique<IslandSpring>(m_activity.wantsFrames ? 1.0 : 0.0);
    else
        m_ringSpring->setTarget(m_activity.wantsFrames ? 1.0 : 0.0);
    if ((m_activity.wants_frame_callback() || !m_ringSpring->atRest()) && window()) {
        if (!m_pulse)
            m_pulse = std::make_unique<IslandPulse>(window());
        m_pulse->onPulse = [this](double dt) {
            m_visualizerPhase += dt;
            if (m_ringSpring) {
                m_ringSpring->step(dt);
                m_ringPhase += dt * m_ringSpring->position();
            }
            requestPaint();
            // Once the ring has settled and the activity wants no frames, stop
            // pulsing so an idle island costs nothing.
            if (m_pulse && !m_activity.wants_frame_callback() && m_ringSpring && m_ringSpring->atRest())
                m_pulse->stop();
        };
        m_pulse->start();
    } else if (m_pulse) {
        m_pulse->stop();
    }
    requestPaint();
}

void IslandView::resetMarquee()
{
    // A new title (or a new measurement): restore the full text at rest and
    // force layout() to re-decide the viewport and whether it needs to scroll.
    const bool recordingCard = m_activity.id == "recording"
                               && m_expansion != IslandExpansion::Drawer
                               && m_expansion != IslandExpansion::IdleHub;
    const bool privacyCard = m_activity.id.rfind("privacy", 0) == 0
                             && m_expansion != IslandExpansion::Drawer
                             && m_expansion != IslandExpansion::IdleHub;
    m_marqueeText = recordingCard ? tr("Merekam Layar")
                  : (privacyCard ? tr("Sensor Privasi Aktif") : m_activity.title);
    m_title->setText(m_marqueeText);
    m_marqueeViewport = -1;
    m_marqueeOffset = 0;
    m_marqueeHold = 0;
    m_marqueeActive = false;
    m_marqueeTimer.stop();
}

void IslandView::updateMarquee(double viewportWidth)
{
    if (viewportWidth < 0)
        viewportWidth = 0;
    // The viewport is fixed for a state; only re-evaluate when the state or
    // the layout changes it (e.g. collapse/expand or a new title).
    if (std::abs(viewportWidth - m_marqueeViewport) < 0.5)
        return;
    m_marqueeViewport = viewportWidth;
    const double fullWidth = m_titleCompact ? m_barTitleSize.width : m_titleSize.width;
    const double distance = fullWidth - viewportWidth;
    if (distance <= 1.0) {
        // The whole title fits its slot: no scrolling, no timer.
        m_marqueeActive = false;
        m_marqueeTimer.stop();
        m_marqueeOffset = 0;
        m_title->setGeometry({0, 0, fullWidth, m_title->geometry().height});
        return;
    }
    // Scroll smoothly across the full title inside the clip viewport: pause
    // briefly at the start, slide, hold at the end, then loop. The label is
    // full title width; only its x offset changes, so the measured text never
    // feeds back into the pill or card width.
    m_marqueeActive = true;
    m_marqueeOffset = 0;
    m_marqueeHold = 36; // ~0.6 s pause at the start (16 ms ticks)
    m_marqueeTimer.setSingleShot(false);
    m_marqueeTimer.setInterval(std::chrono::milliseconds(16));
    m_marqueeTimer.onTimeout = [this] {
        if (!m_marqueeActive)
            return;
        // A paused track's title rests; playback resumes the scroll.
        if (m_activity.category == IslandActivity::Category::Media && !m_activity.wantsFrames)
            return;
        const double distance = std::max(0.0, m_titleSize.width - m_marqueeViewport);
        if (distance <= 0.0)
            return;
        if (m_marqueeHold > 0) {
            --m_marqueeHold;
            // Finished holding at the end: loop back to the start with the
            // same brief pause.
            if (m_marqueeHold == 0 && m_marqueeOffset >= distance - 0.5) {
                m_marqueeOffset = 0;
                m_marqueeHold = 36;
            }
        } else {
            m_marqueeOffset += 0.55; // ~34 px/s at 60 Hz
            if (m_marqueeOffset >= distance) {
                m_marqueeOffset = distance;
                m_marqueeHold = 90; // ~1.5 s hold at the end
            }
        }
        m_title->setGeometry({-m_marqueeOffset, 0, m_titleSize.width, m_titleSize.height});
        requestPaint();
    };
    m_marqueeTimer.start();
    m_title->setGeometry({0, 0, m_titleSize.width, m_titleSize.height});
}

void IslandView::pointerPress(const ui::PointerEvent &event)
{
    const auto inRect = [](const ui::RectF &r, const ui::PointF &pt) {
        return pt.x >= r.x && pt.x < r.x + r.width && pt.y >= r.y && pt.y < r.y + r.height;
    };
    if (onScrubber(event)) {
        m_seeking = true;
        m_lastSeekFraction = -1;
        seekAt(event);
        return;
    } else if (onLevelHud(event)) {
        m_adjustingLevel = true;
        m_lastLevelFraction = -1;
        levelAt(event);
        return;
    } else if (m_morphProgress < 0.5 && m_hubGridRect.width > 0
               && inRect(m_hubGridRect, event.position)) {
        if (onOpenHub)
            onOpenHub();
    } else if (m_morphProgress < 0.5 && m_slots.privacy && inRect(m_privacyRect, event.position)) {
        if (onPrivacyTaken)
            onPrivacyTaken();
    } else if (m_morphProgress < 0.5 && m_barOverflowRect.width > 0
               && inRect(m_barOverflowRect, event.position)) {
        if (onOverflowTaken)
            onOverflowTaken();
    } else if (m_expansion == IslandExpansion::Drawer && m_morphProgress >= 0.5) {
        for (size_t i = 0; i < m_drawerActionRects.size(); ++i) {
            if (inRect(m_drawerActionRects[i], event.position)) {
                if (onDrawerRowActionTaken && i < m_drawerIds.size())
                    onDrawerRowActionTaken(m_drawerIds[i], "close");
                return;
            }
        }
        for (size_t i = 0; i < m_drawerRowRects.size(); ++i) {
            if (inRect(m_drawerRowRects[i], event.position)) {
                if (onDrawerRowTaken && i < m_drawerIds.size())
                    onDrawerRowTaken(m_drawerIds[i]);
                return;
            }
        }
        if (onPressed)
            onPressed();
    } else if (m_expansion == IslandExpansion::IdleHub && m_morphProgress >= 0.5) {
        // The idle hub's top utility bar: the segmented tabs and the quick
        // strip take their presses; the battery pill cycles nothing (its
        // click falls through to the collapse path).
        const auto inRect = [](const ui::RectF &r, const ui::PointF &pt) {
            return pt.x >= r.x && pt.x < r.x + r.width && pt.y >= r.y && pt.y < r.y + r.height;
        };
        const ui::RectF track = m_idleHub.scrubberRect();
        if (track.width > 0 && m_idleHub.hasMedia() && m_idleHub.data().mediaLength > 0
            && event.position.x >= track.x && event.position.x <= track.x + track.width
            && event.position.y >= track.y - 10 && event.position.y <= track.y + track.height + 10) {
            m_seekingHub = true;
            m_lastHubSeekFraction = -1;
            hubSeekAt(event);
            return;
        }
        for (size_t i = 0; i < m_idleHub.quickRects().size(); ++i) {
            if (inRect(m_idleHub.quickRects()[i], event.position)) {
                static const char *const kQuickIds[] = {"dnd", "nightlight", "timer", "audio"};
                if (i < 4 && onHubToggle)
                    onHubToggle(kQuickIds[i]);
                return;
            }
        }
        for (size_t i = 0; i < m_idleHub.tabRects().size(); ++i) {
            if (inRect(m_idleHub.tabRects()[i], event.position)) {
                static const char *const kTabIds[] = {"ringkasan", "notifikasi", "kalender"};
                if (onHubToggle)
                    onHubToggle(std::string("tab:") + kTabIds[i]);
                return;
            }
        }
        if (m_idleHub.handleClick(event.position))
            return;
        if (onPressed) {
            const bool stillOpening = m_expanded && m_morphProgress < 0.5;
            if (!stillOpening)
                onPressed();
        }
    } else if (onPressed) {
        // While the expanded card is still morphing open, its controls are
        // faded out and disabled; a press that lands between them must not
        // toggle the card shut before the user can reach a button. Once open,
        // a background press collapses it as usual.
        const bool stillOpening = m_expanded && m_morphProgress < 0.5;
        if (!stillOpening)
            onPressed();
    }
}

void IslandView::pointerRelease(const ui::PointerEvent &event)
{
    if (m_seeking) {
        seekAt(event);
        m_seeking = false;
    }
    if (m_adjustingLevel) {
        levelAt(event);
        m_adjustingLevel = false;
    }
    if (m_seekingHub) {
        hubSeekAt(event);
        m_seekingHub = false;
    }
}

bool IslandView::scroll(const ui::ScrollEvent &event)
{
    const double delta = event.deltaY != 0.0 ? event.deltaY : double(event.value120Y);
    if (delta == 0.0)
        return false;
    // Wheel up (negative deltaY) raises the level and seeks forward.
    const double direction = delta < 0.0 ? 1.0 : -1.0;

    // shortcut: one wheel event is one ±5 % HUD step or ±5 s seek, without
    // acceleration or high-resolution scaling; add proportional steps if a
    // fine-grained wheel ever needs it.
    if (m_activity.levelHud) {
        if (!m_activity.levelHudInteractive)
            return false;
        const double current = std::clamp(m_activity.progress / 100.0, 0.0, 1.0);
        const double next = std::clamp(current + direction * 0.05, 0.0, 1.0);
        if (std::abs(next - current) < 1e-6)
            return true;
        setLevelFraction(next);
        return true;
    }

    constexpr double kMediaSeekStep = 5.0;
    if (m_expansion == IslandExpansion::IdleHub && m_idleHub.hasMedia() && onHubSeek) {
        const double length = m_idleHub.data().mediaLength;
        if (length > 0.0) {
            const double position =
                    std::clamp(m_idleHub.data().mediaPosition + direction * kMediaSeekStep, 0.0, length);
            onHubSeek(position / length);
            return true;
        }
    }
    if (m_activity.category == IslandActivity::Category::Media && m_activity.length > 0.0 && onSeek) {
        const double position =
                std::clamp(m_activity.position + direction * kMediaSeekStep, 0.0, m_activity.length);
        onSeek(position / m_activity.length);
        return true;
    }
    return false;
}

bool IslandView::keyPress(const ui::KeyEvent &event)
{
    if (event.key != ui::key::Escape || !m_expanded)
        return false;
    if (onDismiss)
        onDismiss();
    return true;
}

void IslandView::pointerMove(const ui::PointerEvent &event)
{
    // Scrubbing: the seek follows the pointer while the press is down.
    if (m_seeking)
        seekAt(event);
    if (m_seekingHub)
        hubSeekAt(event);
    // The level HUD follows the drag too.
    if (m_adjustingLevel)
        levelAt(event);
}

bool IslandView::onScrubber(const ui::PointerEvent &event) const
{
    // A generous vertical band around the thin track, so a near miss still
    // seeks; horizontally it is strictly the scrubber itself (column 1), so
    // the visualizer and controls beside it never start a seek.
    const double left = m_progressRect.x - 2;
    const double right = m_progressRect.x + m_progressRect.width + 2;
    return m_activity.category == IslandActivity::Category::Media && m_activity.length > 0 &&
           m_progressRect.width > 0 && m_morphProgress >= 0.5 &&
           event.position.x >= left && event.position.x <= right &&
           event.position.y >= m_progressRect.y - 12 && event.position.y <= m_progressRect.y + m_progressRect.height + 12;
}

void IslandView::seekAt(const ui::PointerEvent &event)
{
    if (m_progressRect.width <= 0)
        return;
    const double fraction = std::clamp((event.position.x - m_progressRect.x) / m_progressRect.width, 0.0, 1.0);
    if (std::abs(fraction - m_lastSeekFraction) < 0.001)
        return;
    m_lastSeekFraction = fraction;
    if (onSeek)
        onSeek(fraction);
}

bool IslandView::onLevelHud(const ui::PointerEvent &event) const
{
    // The level HUD's track: the same generous vertical band as the media
    // scrubber, horizontally strictly its own track.
    if (!m_activity.levelHud || !m_activity.levelHudInteractive || m_progressRect.width <= 0
        || m_morphProgress < 0.5)
        return false;
    const double left = m_progressRect.x - 2;
    const double right = m_progressRect.x + m_progressRect.width + 2;
    return event.position.x >= left && event.position.x <= right
           && event.position.y >= m_progressRect.y - 12
           && event.position.y <= m_progressRect.y + m_progressRect.height + 12;
}

void IslandView::hubSeekAt(const ui::PointerEvent &event)
{
    const ui::RectF track = m_idleHub.scrubberRect();
    if (track.width <= 0)
        return;
    const double fraction = std::clamp((event.position.x - track.x) / track.width, 0.0, 1.0);
    if (std::abs(fraction - m_lastHubSeekFraction) < 0.001)
        return;
    m_lastHubSeekFraction = fraction;
    if (onHubSeek)
        onHubSeek(fraction);
}

void IslandView::levelAt(const ui::PointerEvent &event)
{
    if (!m_activity.levelHud || !m_activity.levelHudInteractive || m_progressRect.width <= 0)
        return;
    const double fraction = std::clamp((event.position.x - m_progressRect.x) / m_progressRect.width, 0.0, 1.0);
    setLevelFraction(fraction);
}

void IslandView::setLevelFraction(double fraction)
{
    if (!m_activity.levelHud || !m_activity.levelHudInteractive)
        return;
    fraction = std::clamp(fraction, 0.0, 1.0);
    if (std::abs(fraction - m_lastLevelFraction) < 0.001)
        return;
    m_lastLevelFraction = fraction;
    // Follow the input right away; the Island writes the level and refreshes
    // the icon and text.
    m_activity.progress = IslandActivity::clampPercent(fraction * 100.0);
    char percent[8];
    std::snprintf(percent, sizeof percent, "%d%%", int(std::lround(m_activity.progress)));
    m_progress->setText(percent);
    requestPaint();
    if (onLevelChanged)
        onLevelChanged(fraction);
}

void IslandView::hoverChanged()
{
    const bool hovered = isHovered();
    if (window()) {
        if (!m_breath) {
            m_breath = std::make_unique<IslandBreath>(window());
            m_breath->onBreath = [this] {
                m_breathValue = m_breath ? m_breath->position() : 0.0;
                computeGeometry();
                m_drawn = lerpGeometry(m_collapsedGeometry, m_expandedGeometry, m_morphProgress);
                if (onGeometryChanged)
                    onGeometryChanged(m_drawn);
                requestLayout();
                requestPaint();
            };
        }
        // Hover only breathes the collapsed notch; an expanded island ignores
        // pointer overshoot so it never twitches while the card is open.
        m_breath->setHovered(!m_expanded && hovered);
    }
    if (onHoverChanged)
        onHoverChanged(hovered);
}

} // namespace bayu::shell