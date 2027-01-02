// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/island/island_view.h"

#include <algorithm>
#include <cmath>

#include "shell/island/island_painters.h"
#include "shell/island/island_style.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"

namespace bayu::shell {

// --- IslandView: bar plan, geometry and layout ---

void IslandView::setAvailableWidth(double width)
{
    if (width == m_availableWidth)
        return;
    m_availableWidth = width;
    m_idleHub.setAvailableWidth(width);
    refreshBarPlan();
    computeGeometry();
    m_drawn = lerpGeometry(m_collapsedGeometry, m_expandedGeometry, m_morphProgress);
    if (onGeometryChanged)
        onGeometryChanged(m_drawn);
    requestLayout();
    requestPaint();
}

double IslandView::barChipWidth(const IslandBarItem &item) const
{
    if (!item.activity)
        return 0;
    if (item.role == IslandBarRole::Media) {
        // The dense adaptive mode shrinks media to the compact play-ring.
        if (m_barPlan.compactMedia)
            return 2 * kBarChipPadH + IslandMetrics::kBarMediaRingSize;
        const bool compactChip = m_barPlan.compactMediaChip;
        const double padH = compactChip ? kBarChipPadH : kBarMediaChipPadH;
        const double art = compactChip ? kBarCompactArt : IslandMetrics::kCollapsedIconSize;
        const double wave = compactChip ? kBarCompactWaveWidth : IslandMetrics::kBarWaveformWidth;
        const double titleMax = compactChip ? kBarCompactTitleMax : IslandMetrics::kBarTitleMaxWidth;
        const double natural = m_barTitleSize.width > 0 ? m_barTitleSize.width : m_titleSize.width;
        const double titleW = m_collapsedTitleWidth > 0
                ? m_collapsedTitleWidth
                : std::min(natural, titleMax);
        return 2 * padH + art + kBarIconGap + titleW + kBarTitleWaveGap + wave;
    }
    double labelW = 26.0;
    for (size_t i = 0; i < m_barPlan.items.size(); ++i) {
        if (m_barPlan.items[i].activity == item.activity) {
            if (i < m_barLabelWidths.size())
                labelW = std::max(26.0, m_barLabelWidths[i]);
            break;
        }
    }
    if (item.role == IslandBarRole::Recording)
        return 2 * kBarChipPadH + kPrivacyDotSize + kBarIconGap + labelW;
    return 2 * kBarChipPadH + IslandMetrics::kBarRingSize + kBarPercentGap + labelW;
}

void IslandView::refreshBarPlan()
{
    // Rule of 2 + Overflow: at most three task chips; lower-priority tasks
    // fold into the +N pill with a combined progress arc. The horizontal
    // budget may fold more tasks when the screen is narrow.
    const double gap = IslandMetrics::kModuleGap;
    const double budget = m_availableWidth > 0
            ? std::clamp(m_availableWidth - 24.0, IslandMetrics::kMinCollapsedWidth,
                          IslandMetrics::kMaxCollapsedWidth)
            : IslandMetrics::kMaxCollapsedWidth;
    m_barPlan = islandPlanBar(m_slots, IslandMetrics::kMaxCollapsedTasks);
    // The dense media chip (density.2) elides its title, never scrolls it.
    const bool elideBarTitle = !m_expanded && m_barPlan.compactMediaChip;
    if (elideBarTitle != m_barTitleElide) {
        m_barTitleElide = elideBarTitle;
        m_title->setElide(elideBarTitle ? ui::Label::Elide::Right : ui::Label::Elide::None);
    }
    m_barLabelWidths.assign(m_barPlan.items.size() + 1, 0.0);
    auto refreshLabels = [this] {
        for (size_t i = 0; i < m_barLabels.size(); ++i) {
            std::string text;
            if (i < m_barPlan.items.size()) {
                const IslandBarItem &item = m_barPlan.items[i];
                if (item.role == IslandBarRole::Recording && item.activity)
                    text = islandFormatTime(item.activity->position);
                else if (item.role != IslandBarRole::Media && item.activity)
                    text = percentText(item.activity->progress);
            } else if (i == m_barPlan.items.size() && m_barPlan.overflowCount > 0) {
                text = "+" + std::to_string(m_barPlan.overflowCount);
            }
            m_barLabels[i]->setText(text);
            m_barLabels[i]->setVisible(!text.empty());
        }
        m_barLabelWidths.assign(m_barPlan.items.size() + 1, 0.0);
        for (size_t i = 0; i < m_barLabels.size() && i < m_barLabelWidths.size(); ++i) {
            if (!m_barLabels[i]->text().empty())
                m_barLabelWidths[i] = m_barLabels[i]->preferredSize().width;
        }
        m_overflow->setLabel(m_barPlan.overflowCount > 0
                                      ? "+" + std::to_string(m_barPlan.overflowCount)
                                      : std::string());
    };
    refreshLabels();
    auto estimated = [this, gap] {
        double w = 2 * (IslandMetrics::kCollapsedPaddingH + IslandMetrics::kShoulderInset);
        int modules = 0;
        bool hasMedia = false;
        for (const IslandBarItem &item : m_barPlan.items) {
            w += barChipWidth(item);
            hasMedia = hasMedia || item.role == IslandBarRole::Media;
            ++modules;
        }
        // The divider after the wide media chip, and the Hub Grid pill at the
        // bar's right end: both take a slot in the row.
        if (hasMedia && !m_barPlan.compactMedia) {
            w += 1.0;
            ++modules;
        }
        if (m_barPlan.overflowCount > 0) {
            const double labelW = m_barLabelWidths.size() > m_barPlan.items.size()
                    ? std::max(18.0, m_barLabelWidths[m_barPlan.items.size()])
                    : 18.0;
            // The +N pill is text only: no progress ring.
            w += 2 * kBarChipPadH + labelW;
            ++modules;
        }
        if (!m_clockText.empty()) {
            w += 2 * kClockChipPadH + m_clockSize.width;
            ++modules;
        }
        if (m_slots.privacy) {
            w += privacyWidth(*m_slots.privacy);
            ++modules;
        }
        w += kHubGridSize;
        ++modules;
        if (modules > 1)
            w += gap * (modules - 1);
        return w;
    };
    while (m_barPlan.items.size() > 1 && estimated() > budget) {
        const IslandActivity *dropped = m_barPlan.items.back().activity;
        m_barPlan.items.pop_back();
        ++m_barPlan.overflowCount;
        const double droppedProgress = dropped ? std::clamp(dropped->progress, 0.0, 100.0) : 0.0;
        m_barPlan.overflowProgress = (m_barPlan.overflowProgress * (m_barPlan.overflowCount - 1)
                                       + droppedProgress) / m_barPlan.overflowCount;
    }
    refreshLabels();
    {
        // The expanded media card's rows match its laid-out task list, not the
        // collapsed bar's dense chip limit.
        const std::vector<IslandBarItem> rows = islandExpandedTaskItems(
                m_slots, size_t(IslandMetrics::kMaxExpandedTaskRows));
        size_t row = 0;
        for (const IslandBarItem &item : rows) {
            if (!item.activity || row >= m_taskTitles.size())
                break;
            const std::string title = item.activity->title.empty() ? item.activity->id
                                                                    : item.activity->title;
            m_taskTitles[row]->setText(title);
            m_taskPercents[row]->setText(percentText(item.activity->progress));
            ++row;
        }
        for (; row < m_taskTitles.size(); ++row) {
            m_taskTitles[row]->setText({});
            m_taskPercents[row]->setText({});
        }
    }
    // The collapsed bar shows the media item's title wherever it sits in the
    // priority order; the expanded card shows the focused activity's, with the
    // recording / privacy cards using their spec titles.
    const bool recordingCard = m_activity.id == "recording"
                               && m_expansion != IslandExpansion::Drawer
                               && m_expansion != IslandExpansion::IdleHub;
    const bool privacyCard = m_activity.id.rfind("privacy", 0) == 0
                             && m_expansion != IslandExpansion::Drawer
                             && m_expansion != IslandExpansion::IdleHub;
    std::string desiredTitle = recordingCard ? std::string("Merekam Layar")
                            : (privacyCard ? std::string("Sensor Privasi Aktif") : m_activity.title);
    if (!m_expanded) {
        for (const IslandBarItem &item : m_barPlan.items) {
            if (item.role == IslandBarRole::Media && item.activity)
                desiredTitle = item.activity->title.empty() ? item.activity->id : item.activity->title;
        }
    }
    if (m_title->text() != desiredTitle) {
        m_title->setText(desiredTitle);
        m_marqueeText = desiredTitle;
        m_marqueeViewport = -1;
        m_marqueeOffset = 0;
        m_marqueeHold = 0;
        m_title->setGeometry({0, 0, m_titleSize.width, m_titleSize.height});
    }
    // Keep the 13 px notch metrics current without disturbing the expanded
    // title's type while a morph is in progress.
    m_title->setFontSize(13);
    m_title->setWeight(600);
    m_barTitleSize = m_title->preferredSize();
    const double expandedSize = recordingCard ? kRecordingCardTitleSize
                               : (privacyCard ? 12.0 : IslandMetrics::kExpandedTitleSize);
    const int expandedWeight = (recordingCard || privacyCard) ? 650 : 600;
    m_title->setFontSize(m_titleCompact ? 13 : expandedSize);
    m_title->setWeight(m_titleCompact ? 600 : expandedWeight);
}

size_t IslandView::expandedTaskCount() const
{
    // The rows the media card actually stacks (independent of the collapsed
    // bar's dense chip limit), so its height always fits them.
    return islandExpandedTaskItems(m_slots, size_t(IslandMetrics::kMaxExpandedTaskRows)).size();
}

void IslandView::computeGeometry()
{
    const double titleWidth = m_titleSize.width;
    const double barTitleWidth = m_barTitleSize.width > 0 ? m_barTitleSize.width : titleWidth;
    // The shoulder inset keeps the end modules (the clock chip in particular)
    // clear of the notch's concave fillets at both ends.
    const double pad = IslandMetrics::kCollapsedPaddingH + IslandMetrics::kShoulderInset;
    const double gap = m_gap ? m_gap->position() : IslandMetrics::kModuleGap;
    const double breath = m_breathValue * 1.5;
    const double budget = m_availableWidth > 0
            ? std::clamp(m_availableWidth - 24.0, IslandMetrics::kMinCollapsedWidth,
                          IslandMetrics::kMaxCollapsedWidth)
            : IslandMetrics::kMaxCollapsedWidth;
    double barWidth = 2 * pad;
    double collapsedTitleW = 0;
    if (m_barPlan.items.empty()) {
        // Idle: the inline clock pill (date · time side by side).
        if (m_slots.primary && m_slots.primary->id == "clock") {
            const double clockW = m_idleDateSize.width
                                + (m_idleDotSize.width > 0 ? 2 * kIdleClockGap + m_idleDotSize.width : 0.0)
                                + m_idleTimeSize.width;
            collapsedTitleW = clockW;
            // The right indicator (DND moon or unread pill) only reserves room
            // when it is actually shown; an idle pill without notifications or
            // DND stays a pure clock.
            const bool indicator = m_dndActive || m_unreadCount > 0;
            barWidth = 2 * pad + clockW + (indicator ? 10.0 + 24.0 : 0.0);
        }
        if (m_slots.privacy)
            barWidth += gap + privacyWidth(*m_slots.privacy);
    } else {
        const size_t itemCount = m_barPlan.items.size();
        const bool hasOverflow = m_barPlan.overflowCount > 0;
        const bool hasClock = !m_clockText.empty() && m_clockSize.width > 0;
        const bool hasMedia = std::any_of(m_barPlan.items.begin(), m_barPlan.items.end(),
                                          [](const IslandBarItem &item) {
                                              return item.role == IslandBarRole::Media;
                                          });
        const bool wideMedia = hasMedia && !m_barPlan.compactMedia;
        // The hairline divider after the wide media chip, before the next module.
        const bool hasDivider = wideMedia && (itemCount > 1 || hasOverflow || hasClock);
        double fixed = 2 * pad;
        int modules = 0;
        for (size_t i = 0; i < itemCount; ++i) {
            const IslandBarItem &item = m_barPlan.items[i];
            if (item.role != IslandBarRole::Media) {
                const double labelW = i < m_barLabelWidths.size()
                        ? std::max(26.0, m_barLabelWidths[i]) : 26.0;
                if (item.role == IslandBarRole::Recording)
                    fixed += 2 * kBarChipPadH + kPrivacyDotSize + kBarIconGap + labelW;
                else
                    fixed += 2 * kBarChipPadH + IslandMetrics::kBarRingSize + kBarPercentGap + labelW;
            }
            ++modules;
        }
        if (hasDivider) {
            fixed += 1.0;
            ++modules;
        }
        if (m_slots.privacy) {
            fixed += privacyWidth(*m_slots.privacy);
            ++modules;
        }
        if (hasOverflow) {
            const double overflowLabelW = itemCount < m_barLabelWidths.size()
                    ? std::max(18.0, m_barLabelWidths[itemCount]) : 18.0;
            // The +N pill carries only its label (no ring).
            fixed += 2 * kBarChipPadH + overflowLabelW;
            ++modules;
        }
        if (hasClock) {
            fixed += 2 * kClockChipPadH + m_clockSize.width;
            ++modules;
        }
        // The Hub Grid pill sits at the right end of every task bar.
        fixed += kHubGridSize;
        ++modules;
        if (modules > 1)
            fixed += gap * (modules - 1);
        if (hasMedia) {
            if (!wideMedia) {
                // Dense mode: the compact play-ring chip is a fixed module.
                fixed += 2 * kBarChipPadH + IslandMetrics::kBarMediaRingSize;
                barWidth = fixed;
            } else {
            const bool compactChip = m_barPlan.compactMediaChip;
            const double chipPad = compactChip ? kBarChipPadH : kBarMediaChipPadH;
            const double art = compactChip ? kBarCompactArt : IslandMetrics::kCollapsedIconSize;
            const double wave = compactChip ? kBarCompactWaveWidth : IslandMetrics::kBarWaveformWidth;
            const double titleMax = compactChip ? kBarCompactTitleMax : IslandMetrics::kBarTitleMaxWidth;
            const double chipFixed = 2 * chipPad + art + kBarIconGap + kBarTitleWaveGap + wave;
            const double available = std::max(0.0, budget - fixed - chipFixed);
            const double natural = std::min(barTitleWidth, titleMax);
            if (available >= IslandMetrics::kBarTitleMinWidth)
                collapsedTitleW = std::min(natural, available);
            else
                collapsedTitleW = std::max(0.0, available);
            barWidth = fixed + chipFixed + collapsedTitleW;
            }
        } else {
            barWidth = fixed;
        }
    }
    m_collapsedTitleWidth = collapsedTitleW;
    const double collapsedHeight = IslandMetrics::kCollapsedHeight + breath;
    m_collapsedGeometry = IslandGeometry{std::max(barWidth + 2 * breath,
                                                  IslandMetrics::kMinCollapsedWidth),
                                          collapsedHeight, IslandMetrics::kCollapsedBottomRadius};
    // Expanded: the focused card, the idle hub, or the Quick Status Drawer.
    if (m_expansion == IslandExpansion::Drawer) {
        m_expandedGeometry = islandDrawerGeometry(m_slots, m_availableWidth);
    } else if (m_expansion == IslandExpansion::IdleHub) {
        // The idle hub: the spec's 740 × 310 card with its top utility bar,
        // clamped to the output so a narrow or short display never overflows.
        m_expandedGeometry = islandIdleHubGeometry(m_availableWidth, 0);
        if (m_maxExpandedHeight > 0) {
            const double scaleH = std::min(1.0, m_maxExpandedHeight / m_expandedGeometry.height);
            m_expandedGeometry.height *= scaleH;
            m_expandedGeometry.width *= scaleH;
        }
    } else if (m_expansion == IslandExpansion::Compact) {
        // The compact card: the narrow, stacked layout. The stacked height
        // formula applies even to media activities.
        IslandActivity compact = m_activity;
        compact.compact = true;
        if (compact.category == IslandActivity::Category::Media)
            compact.category = IslandActivity::Category::LiveProgress;
        m_expandedGeometry = islandGeometryFor(compact, true, titleWidth);
    } else {
        m_expandedGeometry = islandGeometryFor(m_activity, true, titleWidth, expandedTaskCount());
        // single.media width: min(440px, 94vw) for media and transfer cards.
        if ((m_activity.category == IslandActivity::Category::Media
             || islandIsTransferActivity(m_activity))
            && m_availableWidth > 0)
            m_expandedGeometry.width = std::min(m_expandedGeometry.width,
                                                m_availableWidth * 0.94);
    }
}

void IslandView::updateGeometry(bool animate)
{
    // Collapsed titles use the 13 px medium notch type; the expanded media and
    // transfer cards use 14.5 px semibold, other cards 15 px.
    const bool compactTitle = !m_expanded;
    const bool mediaExpanded = m_activity.category == IslandActivity::Category::Media
                               && m_expansion == IslandExpansion::Card;
    const bool transferExpanded = islandIsTransferActivity(m_activity)
                                  && m_expansion != IslandExpansion::Drawer
                                  && m_expansion != IslandExpansion::IdleHub;
    // Recording and privacy cards use their spec type sizes: 13.5 px/650 and
    // 12 px/650.
    const bool recordingExpanded = m_activity.id == "recording"
                                   && m_expansion != IslandExpansion::Drawer
                                   && m_expansion != IslandExpansion::IdleHub;
    const bool privacyExpanded = m_activity.id.rfind("privacy", 0) == 0
                                 && m_expansion != IslandExpansion::Drawer
                                 && m_expansion != IslandExpansion::IdleHub;
    const bool headerTitleStyle = mediaExpanded || transferExpanded
                                  || recordingExpanded || privacyExpanded;
    const double headerTitleSize = mediaExpanded ? IslandMetrics::kMediaCardTitleSize
                                : (transferExpanded ? 14.0
                                : (recordingExpanded ? kRecordingCardTitleSize
                                : (privacyExpanded ? 12.0
                                                   : IslandMetrics::kExpandedTitleSize)));
    if (compactTitle != m_titleCompact) {
        m_titleCompact = compactTitle;
        m_title->setFontSize(compactTitle ? 13 : headerTitleSize);
        m_title->setWeight(600);
    }
    m_title->setFontSize(compactTitle ? 13 : headerTitleSize);
    m_title->setWeight(compactTitle ? 600
                                    : ((mediaExpanded || recordingExpanded || privacyExpanded)
                                               ? 650 : 600));
    refreshBarPlan();
    computeGeometry();
    const double target = m_expanded ? 1.0 : 0.0;
    if (!animate || !window()) {
        m_morphProgress = target;
        m_drawn = lerpGeometry(m_collapsedGeometry, m_expandedGeometry, m_morphProgress);
        if (onGeometryChanged)
            onGeometryChanged(m_drawn);
        requestLayout();
        requestPaint();
        return;
    }
    if (!m_morph) {
        m_morph = std::make_unique<IslandMorph>(window());
        m_morph->onUpdate = [this](double progress) {
            m_morphProgress = progress;
            m_drawn = lerpGeometry(m_collapsedGeometry, m_expandedGeometry, progress);
            if (onGeometryChanged)
                onGeometryChanged(m_drawn);
            requestLayout();
            requestPaint();
        };
        m_morph->onSettled = [this] {
            requestLayout();
            requestPaint();
        };
    }
    // Report the geometry synchronously so callers that place() right after
    // updateGeometry (the island's show path) use the real size, not a stale
    // default; the morph then animates from here.
    m_morphProgress = m_morph->progress();
    m_drawn = lerpGeometry(m_collapsedGeometry, m_expandedGeometry, m_morphProgress);
    if (onGeometryChanged)
        onGeometryChanged(m_drawn);
    m_morph->morphTo(target);
}

void IslandView::layout()
{
    const ui::RectF rect = localRect();
    const double p = m_morphProgress;
    const double pad = IslandMetrics::kPadding;
    const double titleWidth = m_titleSize.width;
    const double titleHeight = m_titleSize.height;
    const double barTitleHeight = m_barTitleSize.height > 0 ? m_barTitleSize.height : titleHeight;
    // Collapsed uses the capped visible title viewport, expanded uses the
    // title slot's full width; both scroll via the same clipped marquee.
    const double collapsedTitleW = m_collapsedTitleWidth > 0 ? m_collapsedTitleWidth : titleWidth;
    const bool drawer = m_expansion == IslandExpansion::Drawer;
    const bool idleHub = m_expansion == IslandExpansion::IdleHub;
    const bool privacyCard = m_activity.id.rfind("privacy", 0) == 0 && !drawer && !idleHub;
    const bool recordingCard = m_activity.id == "recording" && !drawer && !idleHub;
    if (!privacyCard) {
        m_privacyRowRects.clear();
        m_privacyRowColors.clear();
    }

    // Collapsed multi-task notch: media chip | download ring | copy ring |
    // overflow pill | persistent clock chip, laid out left to right with the
    // notch's module gap. Every rect is in the view's own coordinates.
    const double cIcon = IslandMetrics::kCollapsedIconSize;
    // The live spring gap, so layout keeps pace with computeGeometry during
    // elastic kicks instead of freezing at the static module gap.
    const double gap = m_gap ? m_gap->position() : IslandMetrics::kModuleGap;
    const bool idleClock = m_slots.primary && m_slots.primary->id == "clock";
    const bool hasTasks = !m_barPlan.items.empty();
    const bool showClockChip = hasTasks && !m_clockText.empty() && m_clockSize.width > 0
                              && m_expansion != IslandExpansion::Drawer
                              && m_expansion != IslandExpansion::IdleHub;
    const double chipH = std::min(IslandMetrics::kBarChipHeight, std::max(16.0, rect.height - 6.0));
    const double chipY = (rect.height - chipH) / 2.0;
    const double ring = IslandMetrics::kBarRingSize;
    ui::RectF cIconRect, cTitleRect, cSecondaryRect, cPrivacyRect, cOverflowRect, cClockRect;
    m_barChips.clear();
    m_barIcons.clear();
    m_barRings.clear();
    m_barWaveRect = ui::RectF{};
    m_barOverflowRect = ui::RectF{};
    m_barDividerRect = ui::RectF{};
    m_hubGridRect = ui::RectF{};
    m_miniVisRect = ui::RectF{};
    double bx = IslandMetrics::kCollapsedPaddingH + IslandMetrics::kShoulderInset;
    const bool collapsedMedia = hasTasks
                               && m_barPlan.items.front().role == IslandBarRole::Media;
    if (idleClock && !hasTasks) {
        // Idle: the inline clock — the date (muted, small), the middot and the
        // time (semibold), separated by the same gap either side of the dot,
        // with the DND moon / unread pill past them.
        const double clockW = m_idleDateSize.width
                            + (m_idleDotSize.width > 0 ? 2 * kIdleClockGap + m_idleDotSize.width : 0.0)
                            + m_idleTimeSize.width;
        const double dateX = bx;
        const double dotX = dateX + m_idleDateSize.width + kIdleClockGap;
        const double timeX = dotX + m_idleDotSize.width + kIdleClockGap;
        m_idleDate->setGeometry({dateX, (rect.height - m_idleDateSize.height) / 2.0 - 1.0,
                                 m_idleDateSize.width, m_idleDateSize.height});
        m_idleDot->setGeometry({dotX, (rect.height - m_idleDateSize.height) / 2.0 - 1.0,
                                m_idleDotSize.width, m_idleDateSize.height});
        m_idleTime->setGeometry({timeX,
                                 (rect.height - m_idleTimeSize.height) / 2.0,
                                 m_idleTimeSize.width, m_idleTimeSize.height});
        m_idleDate->setVisible(m_morphProgress < 0.5);
        m_idleDot->setVisible(m_idleDotSize.width > 0 && m_morphProgress < 0.5);
        m_idleTime->setVisible(m_morphProgress < 0.5);
        m_idleDate->setOpacity(1.0 - m_morphProgress);
        m_idleDot->setOpacity(1.0 - m_morphProgress);
        m_idleTime->setOpacity(1.0 - m_morphProgress);
        cTitleRect = {bx, (rect.height - barTitleHeight) / 2.0, clockW, barTitleHeight};
        bx += clockW + gap;
        if (m_idleHub.badgeLabel()) {
            // The unread pill only beside the clock (DND shows the moon
            // instead); with neither the pill, the bar carries no indicator.
            if (!m_dndActive && m_unreadCount > 0) {
                const double badgeW =
                        std::max(10.0, m_idleHub.badgeLabel()->preferredSize().width);
                m_idleHub.badgeLabel()->setGeometry({cTitleRect.x + cTitleRect.width + 10.0 + 6.0,
                                                     (rect.height - 13.0) / 2.0, badgeW, 13.0});
                m_idleHub.badgeLabel()->setVisible(true);
                m_idleHub.badgeLabel()->setOpacity(1.0 - m_morphProgress);
            } else {
                m_idleHub.badgeLabel()->setVisible(false);
            }
        }
    } else {
        m_idleDate->setVisible(false);
        m_idleDot->setVisible(false);
        m_idleTime->setVisible(false);
        if (m_idleHub.badgeLabel())
            m_idleHub.badgeLabel()->setVisible(false);
        for (size_t i = 0; i < m_barPlan.items.size(); ++i) {
            const IslandBarItem &item = m_barPlan.items[i];
            if (!item.activity)
                continue;
            if (item.role == IslandBarRole::Media) {
                if (m_barPlan.compactMedia) {
                    // Dense adaptive mode: a fixed 26 px play-ring chip, no
                    // title or waveform, freeing the bar for the task chips.
                    const double chipW = 2 * kBarChipPadH + IslandMetrics::kBarMediaRingSize;
                    const ui::RectF chip{bx, chipY, chipW, chipH};
                    const double ringSide = IslandMetrics::kBarMediaRingSize;
                    cIconRect = {chip.x + (chipW - ringSide) / 2.0,
                                  chip.y + (chipH - ringSide) / 2.0, ringSide, ringSide};
                    cTitleRect = ui::RectF{};
                    m_barChips.push_back(chip);
                    m_barIcons.push_back(cIconRect);
                    m_barRings.push_back(ui::RectF{});
                    m_barWaveRect = ui::RectF{};
                    bx += chipW + gap;
                    continue;
                }
                const bool compactChip = m_barPlan.compactMediaChip;
                const double chipPad = compactChip ? kBarChipPadH : kBarMediaChipPadH;
                const double artSize = compactChip ? kBarCompactArt : cIcon;
                const double waveW = compactChip ? kBarCompactWaveWidth
                                                 : IslandMetrics::kBarWaveformWidth;
                const double chipW = 2 * chipPad + artSize + kBarIconGap + collapsedTitleW
                                    + (collapsedTitleW > 0 ? kBarTitleWaveGap : 0) + waveW;
                const ui::RectF chip{bx, chipY, chipW, chipH};
                cIconRect = {chip.x + chipPad, chip.y + (chipH - artSize) / 2.0, artSize, artSize};
                cTitleRect = {cIconRect.x + artSize + kBarIconGap,
                               chip.y + (chipH - barTitleHeight) / 2.0,
                               collapsedTitleW, barTitleHeight};
                m_barChips.push_back(chip);
                m_barIcons.push_back(cIconRect);
                m_barRings.push_back(ui::RectF{});
                m_barWaveRect = {cTitleRect.x + cTitleRect.width + kBarTitleWaveGap,
                                  chip.y + (chipH - IslandMetrics::kBarWaveformHeight) / 2.0,
                                  waveW,
                                  IslandMetrics::kBarWaveformHeight};
                bx += chipW + gap;
                // The 1x14 hairline divider before the next module.
                const bool moreAfter = i + 1 < m_barPlan.items.size()
                                    || m_barPlan.overflowCount > 0 || showClockChip;
                if (moreAfter) {
                    m_barDividerRect = {bx, (rect.height - kBarDividerHeight) / 2.0,
                                        1.0, kBarDividerHeight};
                    bx += 1.0 + gap;
                }
            } else if (item.role == IslandBarRole::Recording) {
                // The recording chip: a 7 px coral dot and the live MM:SS.
                const double labelW = i < m_barLabelWidths.size()
                        ? std::max(26.0, m_barLabelWidths[i]) : 26.0;
                const double chipW = 2 * kBarChipPadH + kPrivacyDotSize + kBarIconGap + labelW;
                const ui::RectF chip{bx, chipY, chipW, chipH};
                m_barChips.push_back(chip);
                m_barIcons.push_back({chip.x + kBarChipPadH,
                                      chip.y + (chipH - kPrivacyDotSize) / 2.0,
                                      kPrivacyDotSize, kPrivacyDotSize});
                m_barRings.push_back(ui::RectF{});
                if (i < m_barLabels.size())
                    m_barLabels[i]->setGeometry({chip.x + kBarChipPadH + kPrivacyDotSize + kBarIconGap,
                                                 chip.y, labelW, chipH});
                bx += chipW + gap;
            } else {
                const double labelW = i < m_barLabelWidths.size()
                        ? std::max(22.0, m_barLabelWidths[i]) : 22.0;
                const double chipW = 2 * kBarChipPadH + ring + kBarPercentGap + labelW;
                const ui::RectF chip{bx, chipY, chipW, chipH};
                const ui::RectF ringRect{chip.x + kBarChipPadH, chip.y + (chipH - ring) / 2.0, ring, ring};
                m_barChips.push_back(chip);
                m_barIcons.push_back(ui::RectF{});
                m_barRings.push_back(ringRect);
                if (i < m_barLabels.size())
                    m_barLabels[i]->setGeometry({ringRect.x + ring + kBarPercentGap, chip.y, labelW, chipH});
                bx += chipW + gap;
            }
        }
        if (m_barPlan.overflowCount > 0) {
            const size_t labelIndex = m_barPlan.items.size();
            const double labelW = labelIndex < m_barLabelWidths.size()
                    ? std::max(18.0, m_barLabelWidths[labelIndex]) : 18.0;
            // A compact pill with the "+N" text only: no ring, no inner icon.
            const double chipW = 2 * kBarChipPadH + labelW;
            const ui::RectF chip{bx, chipY, chipW, chipH};
            m_barOverflowRect = chip;
            cOverflowRect = chip;
            if (labelIndex < m_barLabels.size())
                m_barLabels[labelIndex]->setGeometry({chip.x + kBarChipPadH, chip.y, labelW, chipH});
            bx += chipW + gap;
        }
        if (m_slots.privacy) {
            // The privacy micro-bubble: a full-height sibling pill beside the
            // notch, one 7 px semantic dot per active sensor.
            const double privacyW = privacyWidth(*m_slots.privacy);
            cPrivacyRect = {bx, 0, privacyW, IslandMetrics::kCollapsedHeight};
            bx += privacyW + gap;
        }
        if (showClockChip) {
            const double clockH = m_clockSize.height > 0 ? m_clockSize.height : 14;
            const double chipW = 2 * kClockChipPadH + m_clockSize.width;
            cClockRect = {bx + kClockChipPadH, (rect.height - clockH) / 2.0, m_clockSize.width, clockH};
            bx += chipW + gap;
        }
        // The Hub Grid pill: the rightmost module of a task bar, opening the
        // idle hub without disturbing the running chips.
        m_hubGridRect = {bx, (rect.height - kHubGridSize) / 2.0, kHubGridSize, kHubGridSize};
    }

    const bool hasSubtitle = !privacyCard && !islandLevelHudIsOsd(m_activity)
                             && !m_activity.subtitle.empty();
    // The drawer and the idle hub own their own content: the card's scrubber,
    // timestamps and icon must not paint over them.
    const bool hasProgress = m_activity.kind == IslandActivity::Kind::Progress
                             && !drawer && !idleHub;
    const bool hasEyebrow = m_eyebrowSize.width > 0;
    const bool hud = m_activity.levelHud;
    const bool osdHud = !drawer && !idleHub && islandLevelHudIsOsd(m_activity);
    const bool mediaCard = m_activity.category == IslandActivity::Category::Media
                           && m_expansion == IslandExpansion::Card;
    const bool transferCard = islandIsTransferActivity(m_activity) && !drawer && !idleHub && !hud;
    const bool showEyebrow = hasEyebrow && !mediaCard && !privacyCard && !recordingCard
                             && !transferCard;

    // The expanded arrangement's rectangles, computed per layout below and
    // crossfaded in with the morph.
    ui::RectF eIconRect, eTitleRect, eEyebrowRect, eSubtitleRect, eCloseRect, eProgressRect, eElapsedRect,
        eRemainingRect, eClockRect;
    std::vector<ui::RectF> eActionRects;
    m_expandedTaskItems.clear();
    m_expandedTaskRings.clear();
    m_expandedTaskBars.clear();
    m_expandedTaskRows.clear();
    m_expandedTaskDivider = {};
    m_mediaEqRect = {};
    m_recordingEqRect = {};

    if (osdHud) {
        // osd.hud: one centered row inside the shoulder inset + 13 px
        // padding — 14 px mode icon, 11 px gap, 5 px track, 11 px gap and the
        // 34 px right-aligned tabular percentage. No title, subtitle or close.
        const double padH = IslandMetrics::kExpandedShoulderRadius + kOsdHudPadH;
        const double contentW = std::max(0.0, rect.width - 2 * padH);
        const double iconSide = kOsdHudIcon;
        eIconRect = {padH, (rect.height - iconSide) / 2.0, iconSide, iconSide};
        const double trackW = std::max(0.0, contentW - iconSide - kOsdHudGap * 2.0
                                            - kOsdHudPctWidth);
        eProgressRect = {eIconRect.x + iconSide + kOsdHudGap,
                         (rect.height - kOsdHudTrackHeight) / 2.0,
                         trackW, kOsdHudTrackHeight};
        eElapsedRect = {rect.width - padH - kOsdHudPctWidth,
                        (rect.height - kSubtitleHeight) / 2.0,
                        kOsdHudPctWidth, kSubtitleHeight};
        eTitleRect = {};
        eSubtitleRect = {};
        eEyebrowRect = {};
        eCloseRect = {};
        eClockRect = {};
    } else if (mediaCard) {
        // single.media: padding 15/18, header with a 52 px cover, 14.5 px
        // title / 12 px secondary artist, 20 px hairline close, 20x13 EQ;
        // 5 px full-width scrubber, then the 28 px control row with elapsed
        // and duration at the edges and 26/28/26 controls in the middle;
        // 34 px live-task rows (6 px gap) after an 11 px shell gap.
        const double padH = IslandMetrics::kMediaCardPadH;
        const double padV = IslandMetrics::kMediaCardPadV;
        const double contentW = rect.width - 2 * padH;
        const double topY = padV;
        const double eIcon = IslandMetrics::kMediaCardArt;

        const double artistH = hasSubtitle ? kSubtitleHeight : 0;
        const double titleArtistGap = hasSubtitle ? 2.0 : 0.0;
        const double textStack = titleHeight + titleArtistGap + artistH;
        const double topRowH = std::max(eIcon, textStack);
        eIconRect = {padH, topY + (topRowH - eIcon) / 2.0, eIcon, eIcon};

        const double closeSide = IslandMetrics::kMediaCardClose;
        eCloseRect = {rect.width - padH - closeSide, topY + (topRowH - closeSide) / 2.0,
                       closeSide, closeSide};
        double rightBoundary = eCloseRect.x;
        if (showClockChip) {
            const double clockH = m_clockSize.height > 0 ? m_clockSize.height : 14;
            eClockRect = {rightBoundary - kTitleCloseGap - m_clockSize.width,
                           topY + (topRowH - clockH) / 2.0, m_clockSize.width, clockH};
            rightBoundary = eClockRect.x;
        }
        // The 20x13 equalizer sits at the header's right, clear of the title.
        constexpr double kEqWidth = 20;
        constexpr double kEqHeight = 13;
        const double eqX = rightBoundary - kTitleCloseGap - kEqWidth;
        m_mediaEqRect = {eqX, topY + (topRowH - kEqHeight) / 2.0, kEqWidth, kEqHeight};
        rightBoundary = eqX;

        const double headerGap = 12;
        const double textX = padH + eIcon + headerGap;
        const double textW = std::max(0.0, rightBoundary - headerGap - textX);
        double ty = topY + (topRowH - textStack) / 2.0;
        eTitleRect = {textX, ty, textW, titleHeight};
        ty += titleHeight + titleArtistGap;
        eSubtitleRect = {textX, ty, textW, artistH};
        eEyebrowRect = ui::RectF{};

        // Full-width 5 px scrubber, 7 px above the control row.
        const double controlsTop = topY + topRowH + IslandMetrics::kMediaCardGap;
        eProgressRect = {padH, controlsTop, std::max(0.0, contentW),
                          IslandMetrics::kMediaCardProgressHeight};
        const double controlRowY = controlsTop + IslandMetrics::kMediaCardProgressHeight + 7;
        const double controlRowH = IslandMetrics::kMediaActionHeight;
        const double timeY = controlRowY + (controlRowH - kSubtitleHeight) / 2.0;
        eElapsedRect = {padH, timeY, kPercentWidth, kSubtitleHeight};
        eRemainingRect = {rect.width - padH - kPercentWidth, timeY, kPercentWidth, kSubtitleHeight};

        // Centred control group: 26 px skips, 28 px play/pause, 6 px gaps.
        double controlsW = 0;
        for (size_t i = 0; i < m_actions.size(); ++i)
            if (m_actionWidths[i] > 0)
                controlsW += m_actionWidths[i] + IslandMetrics::kMediaActionGap;
        if (controlsW > 0)
            controlsW -= IslandMetrics::kMediaActionGap;
        double cx = padH + (contentW - controlsW) / 2.0;
        for (size_t i = 0; i < m_actions.size(); ++i) {
            if (m_actionWidths[i] > 0) {
                const double h = m_actionHeights[i];
                eActionRects.push_back({cx, controlRowY + (controlRowH - h) / 2.0,
                                        m_actionWidths[i], h});
                cx += m_actionWidths[i] + IslandMetrics::kMediaActionGap;
            }
        }

        // Live-task rows: 34 px surface, 10 px side padding, 6 px gap, after
        // the 11 px shell gap below the controls.
        m_expandedTaskItems = islandExpandedTaskItems(
                m_slots, size_t(IslandMetrics::kMaxExpandedTaskRows));
        m_expandedTaskRows.clear();
        if (!m_expandedTaskItems.empty()) {
            const double controlsBottom = controlRowY + controlRowH;
            double rowY = controlsBottom + IslandMetrics::kMediaCardGap;
            constexpr double kRowPadX = 10;
            constexpr double kTaskRing = 18;
            constexpr double kTaskPercentW = 40;
            constexpr double kTaskIconGap = 10;
            for (size_t i = 0; i < m_expandedTaskItems.size(); ++i) {
                m_expandedTaskRows.push_back({padH, rowY, contentW,
                                              IslandMetrics::kMediaTaskRowHeight});
                const ui::RectF ringRect{padH + kRowPadX,
                                          rowY + (IslandMetrics::kMediaTaskRowHeight - kTaskRing) / 2.0,
                                          kTaskRing, kTaskRing};
                m_expandedTaskRings.push_back(ringRect);
                const double barW = std::max(0.0, contentW - 2 * kRowPadX - kTaskRing
                                                             - kTaskIconGap - kTaskPercentW - 4);
                m_expandedTaskBars.push_back({ringRect.x + kTaskRing + kTaskIconGap,
                                               rowY + IslandMetrics::kMediaTaskRowHeight - 6,
                                               barW, 2});
                rowY += IslandMetrics::kMediaTaskRowHeight + IslandMetrics::kMediaTaskRowGap;
            }
        }
    } else if (transferCard) {
        // Download / file-operation card, iOS Live Activity anatomy: a single
        // 40 px row (circular ring badge | two-line title/meta | circular icon
        // controls), followed by a 12 px gap and a 3 px full-width track on
        // active and completed cards only.
        const double padH = IslandMetrics::kExpandedShoulderRadius
                          + IslandMetrics::kTransferCardPadH;
        const double padV = IslandMetrics::kTransferCardPadV;
        const double contentW = rect.width - 2 * padH;
        const double rowH = IslandMetrics::kTransferCardRow;
        const double rowY = padV;
        const double badge = IslandMetrics::kTransferCardBadge;
        eIconRect = {padH, rowY, badge, badge};

        double actionsTotal = 0.0;
        int actionCount = 0;
        for (size_t i = 0; i < m_actions.size(); ++i) {
            if (m_actionWidths[i] > 0) {
                actionsTotal += m_actionWidths[i];
                ++actionCount;
            }
        }
        if (actionCount > 1)
            actionsTotal += kActionGap * double(actionCount - 1);
        const double actionsStart = rect.width - padH - actionsTotal;
        double x = actionsStart;
        for (size_t i = 0; i < m_actions.size(); ++i) {
            if (m_actionWidths[i] > 0) {
                const double h = m_actionHeights[i] > 0 ? m_actionHeights[i]
                                                        : IslandMetrics::kActionHeight;
                eActionRects.push_back({x, rowY + (rowH - h) / 2.0, m_actionWidths[i], h});
                x += m_actionWidths[i] + kActionGap;
            }
        }
        const double controlsLeft = actionCount > 0 ? actionsStart : rect.width - padH;
        constexpr double kBadgeTextGap = 12;
        constexpr double kControlsTextGap = 12;
        const double textX = padH + badge + kBadgeTextGap;
        const double textW = std::max(0.0, controlsLeft - kControlsTextGap - textX);
        const double subH = hasSubtitle ? kSubtitleHeight : 0.0;
        const double subGap = hasSubtitle ? 2.0 : 0.0;
        const double stackH = titleHeight + subGap + subH;
        const double stackTop = rowY + (rowH - stackH) / 2.0;
        eTitleRect = {textX, stackTop, textW, titleHeight};
        if (hasSubtitle)
            eSubtitleRect = {textX, stackTop + titleHeight + subGap, textW, subH};
        else
            eSubtitleRect = ui::RectF{};
        eEyebrowRect = ui::RectF{};
        const bool showTransferProgress = hasProgress && !islandTransferFailed(m_activity);
        if (showTransferProgress) {
            const double barTop = rowY + rowH + IslandMetrics::kTransferCardGap;
            eProgressRect = {padH, barTop, contentW,
                             IslandMetrics::kTransferCardProgressHeight};
        }
    } else if (recordingCard) {
        // single.recording: 15/16 inner-body padding inside the shoulder
        // inset, a 36 px header (36 px coral disc, a 10 px gap, the
        // title/subtitle stack and a 24x13 equalizer at the right), a 12 px
        // shell gap and the full-width 34 px stop button.
        const double padH = IslandMetrics::kExpandedShoulderRadius
                          + kRecordingCardPadH;
        const double padV = kRecordingCardPadV;
        const double contentW = std::max(0.0, rect.width - 2 * padH);
        const double topY = padV;
        const double headerH = kRecordingCardHeader;
        const double disc = kRecordingCardHeader;
        eIconRect = {padH, topY, disc, disc};
        constexpr double kEqW = 24;
        constexpr double kEqH = 13;
        m_recordingEqRect = {rect.width - padH - kEqW,
                             topY + (headerH - kEqH) / 2.0, kEqW, kEqH};
        constexpr double kDiscTextGap = 10;
        const double metaX = padH + disc + kDiscTextGap;
        const double metaW = std::max(0.0, m_recordingEqRect.x - kDiscTextGap - metaX);
        constexpr double kSubH = 15;
        const double stackH = titleHeight + 1.0 + kSubH;
        const double stackTop = topY + (headerH - stackH) / 2.0;
        eTitleRect = {metaX, stackTop, metaW, titleHeight};
        eSubtitleRect = {metaX, stackTop + titleHeight + 1.0, metaW, kSubH};
        eEyebrowRect = {};
        const double btnTop = topY + headerH + kRecordingCardGap;
        const size_t actionCount = m_activity.actions.size();
        const double btnW = actionCount == 0 ? 0.0
                : (actionCount == 1 ? contentW
                                    : std::max(0.0, (contentW - double(actionCount - 1) * kActionGap)
                                                              / double(actionCount)));
        double btnX = padH;
        for (size_t i = 0; i < actionCount && i < m_actions.size(); ++i) {
            eActionRects.push_back({btnX, btnTop, btnW, kRecordingCardButton});
            btnX += btnW + kActionGap;
        }
    } else if (privacyCard) {
        // single.privacy: 14/16 inner-body padding inside the shoulder inset,
        // a 20 px header with a 20 px tiny close, a 10 px shell gap and a
        // 46 px elevated row per active sensor.
        const double padH = IslandMetrics::kExpandedShoulderRadius + kPrivacyCardPadH;
        const double padV = kPrivacyCardPadV;
        const double headerH = kPrivacyCardHeader;
        const double closeSide = kPrivacyCardClose;
        eCloseRect = {rect.width - padH - closeSide, padV + (headerH - closeSide) / 2.0,
                      closeSide, closeSide};
        eTitleRect = {padH, padV + (headerH - titleHeight) / 2.0,
                      std::max(0.0, rect.width - 2 * padH - closeSide - kTitleCloseGap),
                      titleHeight};
        double y = padV + headerH + kPrivacyCardGap;
        const double rowW = std::max(0.0, rect.width - 2 * padH);
        m_privacyRowRects.clear();
        m_privacyRowColors.clear();
        for (int sensor = 0; sensor < 2; ++sensor) {
            const bool active = privacyHasSensor(m_activity, sensor == 0 ? "camera" : "microphone");
            m_privacyRowColors.push_back(islandPrivacySensorColor(sensor == 0));
            if (active) {
                m_privacyRowRects.push_back({padH, y, rowW, kPrivacyCardRowHeight});
                y += kPrivacyCardRowHeight + kPrivacyCardGap;
            } else {
                m_privacyRowRects.push_back(ui::RectF{});
            }
        }
    } else {
        // The row layout: title row, subtitle, progress, actions — each row
        // reserved only when the activity has it, so the card is exactly as
        // tall as its content (islandExpandedHeight).
        const double eIcon = IslandMetrics::kExpandedIconSize;
        const double eyebrowH = showEyebrow ? m_eyebrowSize.height : 0;
        const double textStack = eyebrowH + (showEyebrow ? 2 : 0) + titleHeight;
        const double rowHeight = std::max({eIcon, textStack, kCloseSize});
        double y = pad;
        eIconRect = {pad, y + (rowHeight - eIcon) / 2.0, eIcon, eIcon};
        const double textX = pad + eIcon + kIconGap;
        const bool closeable = m_expansion != IslandExpansion::Drawer
                             && m_expansion != IslandExpansion::IdleHub && !hud;
        const double clockReserve = showClockChip ? m_clockSize.width + kTitleCloseGap : 0;
        const double closeReserve = closeable ? kCloseSize + kTitleCloseGap : 0;
        const double textWidth = rect.width - 2 * pad - eIcon - kIconGap - closeReserve - clockReserve;
        const double stackTop = y + (rowHeight - textStack) / 2.0;
        eEyebrowRect = {textX, stackTop, textWidth, eyebrowH};
        eTitleRect = {textX, stackTop + eyebrowH + (showEyebrow ? 2 : 0), textWidth, titleHeight};
        eCloseRect = {rect.width - pad - kCloseSize, y + (rowHeight - kCloseSize) / 2.0, kCloseSize, kCloseSize};
        if (showClockChip) {
            const double clockH = m_clockSize.height > 0 ? m_clockSize.height : 14;
            eClockRect = {rect.width - pad - closeReserve - m_clockSize.width,
                           y + (rowHeight - clockH) / 2.0, m_clockSize.width, clockH};
        }
        y += rowHeight + IslandMetrics::kRowSpacing;

        eSubtitleRect = {pad, y, rect.width - 2 * pad, kSubtitleHeight};
        if (hasSubtitle)
            y += kSubtitleHeight + IslandMetrics::kRowSpacing;

        const double trackWidth = rect.width - 2 * pad - kPercentWidth - kActionGap;
        eProgressRect = {pad, y + (kSubtitleHeight - IslandMetrics::kProgressHeight) / 2.0,
                         trackWidth, IslandMetrics::kProgressHeight};
        eElapsedRect = {rect.width - pad - kPercentWidth, y, kPercentWidth, kSubtitleHeight};
        if (hasProgress)
            y += kSubtitleHeight + IslandMetrics::kRowSpacing;

        double x = pad;
        for (size_t i = 0; i < m_actions.size(); ++i) {
            if (m_actionWidths[i] > 0) {
                eActionRects.push_back({x, y, m_actionWidths[i], IslandMetrics::kActionHeight});
                x += m_actionWidths[i] + kActionGap;
            }
        }
    }

    // The icon and the title glide between the two arrangements; the album art
    // takes the icon's place, resizing with the morph. On the drawer they fade
    // out as the stacked rows fade in.
    // The card's own views fade out for the drawer and the idle hub, which
    // replace them with their own content.
    const double cardFade = (drawer || idleHub) ? 0 : p;
    const double barOpacity = 1 - p;
    const bool hasMediaChip = std::any_of(m_barPlan.items.begin(), m_barPlan.items.end(),
                                            [](const IslandBarItem &item) {
                                                return item.role == IslandBarRole::Media;
                                            });
    // The idle pill shows the two-tier clock labels instead of the marquee
    // title; the card and the media chip keep the title. An expanded card,
    // compact card or privacy header always carries its own title.
    const bool showTitle = !osdHud
            && (m_expanded ? (!drawer && !idleHub)
                           : (hasTasks && (idleClock || hasMediaChip)));
    const bool titleFadeOut = drawer || idleHub;
    m_iconRect = lerpRect(cIconRect, eIconRect, p);
    m_art->setGeometry(m_iconRect);
    m_art->setSourceSize({m_iconRect.width, m_iconRect.height});
    m_art->setOpacity(titleFadeOut ? 1 - p : 1);
    if (m_artFrame) {
        m_artFrame->setGeometry(m_iconRect);
        m_artFrame->setVisible(mediaCard && p > 0.05);
        m_artFrame->setOpacity(mediaCard ? p : 0);
    }
    const bool mediaExpanded = mediaCard && m_expanded;
    const bool transferExpanded = transferCard && m_expanded;
    const bool elideExpandedTitle = mediaExpanded || transferExpanded
                                    || ((recordingCard || privacyCard) && m_expanded);
    m_title->setElide(elideExpandedTitle ? ui::Label::Elide::Right
                                         : (m_barTitleElide ? ui::Label::Elide::Right
                                                            : ui::Label::Elide::None));
    m_titleClip->setVisible(showTitle);
    m_titleClip->setOpacity(showTitle ? (titleFadeOut ? 1 - p : 1) : 0);
    m_titleClip->setGeometry(lerpRect(cTitleRect, eTitleRect, p));
    // The title scrolls only when its visible slot is narrower than the text.
    // The drawer, the idle hub, the idle pill (two-tier clock labels) and the
    // expanded media / transfer cards (clean ellipsis) hide the marquee.
    if (drawer || idleHub || !showTitle || m_barTitleElide || elideExpandedTitle
        || (!m_expanded && hasTasks && !hasMediaChip)) {
        if (m_marqueeActive) {
            m_marqueeActive = false;
            m_marqueeTimer.stop();
            m_marqueeOffset = 0;
            m_marqueeViewport = -1;
        }
    } else {
        updateMarquee(m_expanded ? eTitleRect.width : collapsedTitleW);
    }
    const double activeTitleHeight = m_titleCompact ? barTitleHeight : titleHeight;
    // The elided dense chip and the expanded header cards give the label their
    // viewport width; otherwise it lays out at its full title width.
    const double laidTitleWidth = elideExpandedTitle ? eTitleRect.width
            : ((!m_expanded && m_barTitleElide) ? collapsedTitleW : titleWidth);
    m_title->setGeometry({-m_marqueeOffset, 0, laidTitleWidth, activeTitleHeight});
    // The edge fade lives inside the label now: armed only while the marquee
    // actually scrolls (a static title skips the layer entirely), over the
    // clip slot's bounds. Use pill surface color for the fade overlay.
    const bool fade = m_marqueeActive && showTitle && !drawer && !idleHub;
    m_title->maskArmed = fade && m_morphProgress < 0.5;
    m_title->maskRect = ui::RectF{m_marqueeOffset, 0,
                                  m_titleClip->geometry().width, activeTitleHeight};
    m_title->maskScrollOffset = m_marqueeOffset;
    m_title->fadeColor = islandShellFill();

    // Bar labels (percent / +N) fade with the collapsed bar.
    for (ui::Label *label : m_barLabels) {
        const bool has = !label->text().empty() && p < 0.5;
        label->setVisible(has);
        label->setOpacity(has ? barOpacity : 0);
    }
    // The collapsed media chip's play-ring and every non-media chip's ring
    // are painted by paint(); the old secondary bubble and action view stay
    // hidden, with m_barOverflowRect carrying the overflow hit area.
    m_secondary->setVisible(false);
    m_overflow->setVisible(false);
    m_overflow->setEnabled(false);
    m_overflow->setGeometry(cOverflowRect);

    // The expanded-only content crossfades in with the morph.
    m_eyebrow->setVisible(showEyebrow);
    m_eyebrow->setOpacity(showEyebrow ? cardFade : 0);
    m_eyebrow->setGeometry(eEyebrowRect);
    m_subtitle->setVisible(hasSubtitle);
    m_subtitle->setOpacity(hasSubtitle ? cardFade : 0);
    m_subtitle->setGeometry(eSubtitleRect);

    const bool progressLabelShown = hasProgress && !transferCard;
    m_progress->setVisible(progressLabelShown);
    m_progress->setOpacity(progressLabelShown ? cardFade : 0);
    m_progress->setGeometry(progressLabelShown ? eElapsedRect : ui::RectF{});
    // The media card's remaining-time timestamp sits right of elapsed.
    const bool showRemaining = hasProgress && mediaCard;
    m_progressRemaining->setVisible(showRemaining);
    m_progressRemaining->setOpacity(showRemaining ? cardFade : 0);
    m_progressRemaining->setGeometry(showRemaining ? eRemainingRect : ui::RectF{});
    m_progressRect = hasProgress ? eProgressRect : ui::RectF{};
    // The expanded media card is now an editorial horizontal stack: the old
    // 3-column sine visualizer and utility speaker icon are removed.
    m_visualizerRect = ui::RectF{};
    // Recording and privacy cards drop the persistent clock: it fades out
    // with the morph like the transfer cards.
    const bool expandedClockHidden = transferCard || recordingCard || privacyCard || osdHud;
    const bool clockShown = showClockChip && !(expandedClockHidden && p > 0.5);
    m_clock->setVisible(clockShown);
    m_clock->setOpacity(showClockChip ? (expandedClockHidden ? std::max(0.0, 1.0 - p * 2.0)
                                                             : 1.0)
                                      : 0.0);
    m_clock->setGeometry(clockShown ? lerpRect(cClockRect, eClockRect, p) : ui::RectF{});
    m_clockRect = clockShown ? m_clock->geometry() : ui::RectF{};
    // Compact active-task row labels inside the expanded media card.
    for (size_t i = 0; i < m_taskTitles.size(); ++i) {
        const bool shown = mediaCard && i < m_expandedTaskRings.size();
        m_taskTitles[i]->setVisible(shown);
        m_taskTitles[i]->setOpacity(shown ? cardFade : 0);
        m_taskPercents[i]->setVisible(shown);
        m_taskPercents[i]->setOpacity(shown ? cardFade : 0);
        if (shown) {
            const ui::RectF ring = m_expandedTaskRings[i];
            constexpr double kRowPadX = 10;
            constexpr double kTaskPercentW = 40;
            constexpr double kTaskIconGap = 10;
            const double contentW = rect.width - 2 * IslandMetrics::kMediaCardPadH;
            const double titleX = ring.x + ring.width + kTaskIconGap;
            const double titleW = std::max(0.0, contentW - 2 * kRowPadX - ring.width
                                                        - kTaskIconGap - kTaskPercentW - 4);
            // Lift the title 1 px and keep the bar at the row bottom so
            // descenders (y, g) have 4 px of breathing room above it.
            const double textY = ring.y + (ring.height - kSubtitleHeight) / 2.0 - 1.0;
            m_taskTitles[i]->setGeometry({titleX, textY, titleW, kSubtitleHeight});
            m_taskPercents[i]->setGeometry({rect.width - IslandMetrics::kMediaCardPadH - kRowPadX
                                                    - kTaskPercentW, textY, kTaskPercentW, kSubtitleHeight});
            if (i < m_expandedTaskItems.size()) {
                ui::Color semantic;
                const ui::Color *color = islandTaskSemantic(m_expandedTaskItems[i], semantic);
                m_taskPercents[i]->setColor(ui::ColorRecipe(color ? *color : islandAccent()));
            }
        }
    }

    // The close button belongs to the card only: hidden and inert in the
    // drawer, the idle hub and the level HUD, so no invisible hit target sits
    // at their corner.
    const bool closeable = !drawer && !idleHub && !hud && !transferCard && !recordingCard;
    m_close->setVisible(closeable);
    m_close->setOpacity(closeable ? cardFade : 0);
    m_close->setEnabled(closeable && p > 0.5);
    m_close->setGeometry(eCloseRect);

    for (size_t i = 0; i < m_actions.size(); ++i) {
        const bool has = i < eActionRects.size();
        m_actions[i]->setVisible(has);
        m_actions[i]->setOpacity(has ? cardFade : 0);
        m_actions[i]->setEnabled(has && !drawer && p > 0.5);
        if (has)
            m_actions[i]->setGeometry(eActionRects[i]);
    }

    // The privacy card's sensor rows: name, "Digunakan oleh ..." detail and
    // the semantic status pill label, indexed 0 = camera, 1 = microphone.
    for (int sensor = 0; sensor < 2 && sensor < int(m_privacyNames.size()); ++sensor) {
        const bool active = privacyCard && sensor < int(m_privacyRowRects.size())
                            && m_privacyRowRects[sensor].width > 0;
        auto place = [&](ui::Label *label, const ui::RectF &r) {
            label->setVisible(active);
            label->setOpacity(active ? cardFade : 0);
            if (active)
                label->setGeometry(r);
        };
        if (active) {
            const ui::RectF &row = m_privacyRowRects[sensor];
            const ui::SizeF statusSize = m_privacyStatuses[sensor]->preferredSize();
            const double pillW = std::max(24.0, statusSize.width + 14.0);
            const double pillH = std::max(16.0, statusSize.height + 4.0);
            const ui::RectF status{row.x + row.width - 10.0 - pillW,
                                   row.y + (row.height - pillH) / 2.0, pillW, pillH};
            const double textX = row.x + 10.0 + kPrivacyCardIcon + 8.0;
            const double textW = std::max(0.0, status.x - 8.0 - textX);
            place(m_privacyNames[sensor], {textX, row.y + 8.0, textW, 15.0});
            place(m_privacyDetails[sensor], {textX, row.y + 23.0, textW, 15.0});
            place(m_privacyStatuses[sensor], status);
        } else {
            place(m_privacyNames[sensor], {});
            place(m_privacyDetails[sensor], {});
            place(m_privacyStatuses[sensor], {});
        }
    }

    // The Overflow Drawer: 13/15 inner-body padding inside the 12 px
    // shoulder, a 20 px header (section title + 20 px close), an 8 px gap,
    // then 40 px rows (10 px radius, 0/10 padding) 8 px apart. Each row holds
    // an 8 px semantic dot, 9 px gap, 12/10.5 two-line meta and a 20 px close.
    const bool drawerActive = drawer && p > 0.0;
    m_drawerRowRects.clear();
    m_drawerActionRects.clear();
    m_drawerRowColors.clear();
    const double drawerPadH = IslandMetrics::kExpandedShoulderRadius + kDrawerPadH;
    const double drawerPadV = kDrawerPadV;
    const double drawerContentW = std::max(0.0, rect.width - 2 * drawerPadH);
    const ui::RectF drawerTitleRect{drawerPadH, drawerPadV,
                                    std::max(0.0, drawerContentW - kDrawerClose - kDrawerRowGap),
                                    kDrawerHeaderHeight};
    const ui::RectF drawerCloseRect{rect.width - drawerPadH - kDrawerClose, drawerPadV,
                                    kDrawerClose, kDrawerClose};
    m_drawerTitle->setVisible(drawerActive);
    m_drawerTitle->setOpacity(drawerActive ? p : 0);
    m_drawerTitle->setGeometry(drawerTitleRect);
    m_drawerClose->setVisible(drawerActive);
    m_drawerClose->setEnabled(drawerActive && p > 0.5);
    m_drawerClose->setOpacity(drawerActive ? p : 0);
    m_drawerClose->setGeometry(drawerCloseRect);
    const bool drawerHasRows = !m_drawerActivities.empty();
    const ui::RectF drawerEmptyRect{drawerPadH,
                                    drawerPadV + kDrawerHeaderHeight + kDrawerRowGap + 12,
                                    drawerContentW, 15};
    m_drawerEmpty->setVisible(drawerActive && !drawerHasRows);
    m_drawerEmpty->setOpacity(drawerActive && !drawerHasRows ? p : 0);
    m_drawerEmpty->setGeometry(drawerEmptyRect);
    double ry = drawerPadV + kDrawerHeaderHeight + kDrawerRowGap;
    for (size_t i = 0; i < m_drawerRows.size(); ++i) {
        const bool active = drawerActive && i < m_drawerActivities.size();
        const bool rowVisible = drawerActive && i < m_drawerActivities.size();
        m_drawerRows[i]->setVisible(active);
        m_drawerRows[i]->setOpacity(active ? p : 0);
        m_drawerSubtitles[i]->setVisible(active);
        m_drawerSubtitles[i]->setOpacity(active ? p : 0);
        m_drawerCloseButtons[i]->setVisible(rowVisible);
        m_drawerCloseButtons[i]->setEnabled(active && p > 0.5);
        m_drawerCloseButtons[i]->setOpacity(active ? p : 0);
        if (!active)
            continue;
        const ui::RectF row{drawerPadH, ry, drawerContentW, kDrawerRowHeight};
        m_drawerRowRects.push_back(row);
        m_drawerRowColors.push_back(islandActivitySemantic(*m_drawerActivities[i]));
        const ui::RectF action{row.x + row.width - kDrawerRowPadH - kDrawerClose,
                               row.y + (row.height - kDrawerClose) / 2.0,
                               kDrawerClose, kDrawerClose};
        m_drawerActionRects.push_back(action);
        m_drawerCloseButtons[i]->setGeometry(action);
        const double titleX = row.x + kDrawerRowPadH + kDrawerDotSize + kDrawerRowLeftGap;
        const double titleW = std::max(0.0, action.x - 8 - titleX);
        m_drawerRows[i]->setGeometry({titleX, row.y + 5, titleW, 15});
        m_drawerSubtitles[i]->setGeometry({titleX, row.y + 21, titleW, 14});
        ry += kDrawerRowHeight + kDrawerRowGap;
    }

    // The idle hub: lay out its three columns when it is the expansion mode;
    // otherwise hide its views so they never linger over the card or drawer.
    if (idleHub) {
        m_idleHub.layout(localRect(), p);
    } else {
        m_idleHub.hideAll();
    }

    // The privacy dot is drawn in paint() at this rect.
    m_privacyRect = m_slots.privacy ? cPrivacyRect : ui::RectF{};
}

} // namespace bayu::shell
