// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/island/island_view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"

namespace bayu::shell {

namespace {

// The action pills' horizontal padding and the gap between them.
constexpr double kActionPadding = 12;
constexpr double kActionGap = 8;
// The title row's gap between the icon and the title.
constexpr double kIconGap = 10;
// The collapsed pill's gap between the icon and the title.
constexpr double kCollapsedGap = 8;
// The close button's side and the title's right gap to it.
constexpr double kCloseSize = 26;
constexpr double kTitleCloseGap = 8;
// The subtitle line's height and the percent label's width.
constexpr double kSubtitleHeight = 16;
constexpr double kPercentWidth = 44;

} // namespace

// --- IslandMorph ---

IslandMorph::IslandMorph(ui::Window *window)
    : ui::FrameClient(window)
{
}

void IslandMorph::morphTo(const IslandGeometry &target)
{
    m_width.setTarget(target.width);
    m_height.setTarget(target.height);
    m_radius.setTarget(target.radius);
    if (!isTicking()) {
        // Re-anchored on the next tick, keeping the springs' places.
        m_lastNs = 0;
        startTicking();
    }
}

void IslandMorph::snap(const IslandGeometry &geometry)
{
    m_width.snap(geometry.width);
    m_height.snap(geometry.height);
    m_radius.snap(geometry.radius);
    stopTicking();
    if (onUpdate)
        onUpdate(current());
}

IslandGeometry IslandMorph::current() const
{
    return IslandGeometry{m_width.position(), m_height.position(), m_radius.position()};
}

void IslandMorph::tick(uint64_t frameTimeNs)
{
    if (!m_lastNs) {
        m_lastNs = frameTimeNs;
        return;
    }
    const double dt = double(frameTimeNs - m_lastNs) / 1e9;
    m_lastNs = frameTimeNs;
    m_width.step(dt);
    m_height.step(dt);
    m_radius.step(dt);
    if (onUpdate)
        onUpdate(current());
    if (m_width.atRest() && m_height.atRest() && m_radius.atRest()) {
        stopTicking();
        if (onSettled)
            onSettled();
    }
}

// --- IslandActionView ---

IslandActionView::IslandActionView(std::string label)
{
    m_label = addChild<ui::Label>();
    m_label->setText(std::move(label));
    m_label->setFontSize(12);
    m_label->setTextAlignment(ui::Label::TextAlignment::Center);
    m_label->setVerticallyCentered(true);
    m_label->setElide(ui::Label::Elide::Right);
}

void IslandActionView::setLabel(std::string label)
{
    m_label->setText(std::move(label));
    requestLayout();
}

void IslandActionView::setFill(uint32_t rgb)
{
    m_fill = rgb;
    m_label->setColor(ui::ColorRecipe(ui::Color::rgb(islandContrastInk(rgb))));
    requestPaint();
}

ui::SizeF IslandActionView::sizeHint() const
{
    const ui::SizeF label = m_label->preferredSize();
    return {label.width + 2 * kActionPadding, IslandMetrics::kActionHeight};
}

void IslandActionView::layout()
{
    m_label->setGeometry(localRect());
}

void IslandActionView::paint(ui::Painter &painter)
{
    const ui::RectF rect = localRect();
    const ui::Color fill = ui::Color::rgb(m_fill).withAlpha(m_pressed ? 0.7 : 1.0);
    painter.drawRoundedRect(rect, ui::RoundedShape{rect.height / 2, 0, ui::Corners::Circular}, fill);
}

void IslandActionView::pointerPress(const ui::PointerEvent &)
{
    m_pressed = true;
    requestPaint();
}

void IslandActionView::pointerRelease(const ui::PointerEvent &)
{
    if (m_pressed && onTaken)
        onTaken();
    m_pressed = false;
    requestPaint();
}

// --- IslandView ---

IslandView::IslandView()
{
    setTracksHover(true);
    m_title = addChild<ui::Label>();
    m_title->setWeight(600);
    m_title->setElide(ui::Label::Elide::Right);
    m_subtitle = addChild<ui::Label>();
    m_subtitle->setFontSize(12);
    m_subtitle->setElide(ui::Label::Elide::Right);
    m_progress = addChild<ui::Label>();
    m_progress->setFontSize(12);
    m_progress->setTextAlignment(ui::Label::TextAlignment::Right);
    m_close = addChild<IslandActionView>("✕");
    m_close->onTaken = [this] {
        if (onActionTaken)
            onActionTaken("close");
    };
    for (size_t i = 0; i < IslandActivity::kMaxActions; ++i)
        m_actions.push_back(addChild<IslandActionView>());
    // An empty activity snaps to the pill's minimum, so the first frame is
    // never zero-sized.
    updateGeometry(false);
}

IslandView::~IslandView() = default;

void IslandView::setActivity(const IslandActivity &activity, bool animate)
{
    m_activity = activity;
    rebuildContent();
    updateContentVisibility();
    updateGeometry(animate);
}

void IslandView::setExpanded(bool expanded, bool animate)
{
    if (expanded == m_expanded)
        return;
    m_expanded = expanded;
    updateContentVisibility();
    updateGeometry(animate);
}

void IslandView::rebuildContent()
{
    m_title->setText(m_activity.title);
    m_subtitle->setText(m_activity.subtitle);
    if (m_activity.kind == IslandActivity::Kind::Progress) {
        char percent[8];
        std::snprintf(percent, sizeof percent, "%d%%", int(std::lround(m_activity.progress)));
        m_progress->setText(percent);
    } else {
        m_progress->setText({});
    }
    // The pills: light on dark mode, dark on light, the ink over them by
    // the island's contrast rule.
    const bool dark = ui::Theme::current().darkMode;
    const uint32_t fill = dark ? 0xF2F2F2u : 0x1A1A1Au;
    m_close->setFill(fill);
    for (size_t i = 0; i < m_actions.size(); ++i) {
        if (i < m_activity.actions.size()) {
            const IslandActivity::Action &action = m_activity.actions[i];
            m_actions[i]->setLabel(action.label);
            m_actions[i]->setFill(fill);
            m_actions[i]->onTaken = [this, id = action.id] {
                if (onActionTaken)
                    onActionTaken(id);
            };
        } else {
            m_actions[i]->onTaken = nullptr;
        }
    }
    requestPaint();
}

void IslandView::updateContentVisibility()
{
    const bool expanded = m_expanded;
    m_subtitle->setVisible(expanded && !m_activity.subtitle.empty());
    m_progress->setVisible(expanded && m_activity.kind == IslandActivity::Kind::Progress);
    m_close->setVisible(expanded);
    for (size_t i = 0; i < m_actions.size(); ++i)
        m_actions[i]->setVisible(expanded && i < m_activity.actions.size());
}

IslandGeometry IslandView::targetGeometry() const
{
    const double titleWidth = m_title->preferredSize().width;
    return islandGeometryFor(m_activity, m_expanded, titleWidth);
}

void IslandView::updateGeometry(bool animate)
{
    const IslandGeometry geometry = targetGeometry();
    if (!animate || !window()) {
        m_drawn = geometry;
        if (onGeometryChanged)
            onGeometryChanged(geometry);
        requestPaint();
        return;
    }
    if (!m_morph) {
        m_morph = std::make_unique<IslandMorph>(window());
        m_morph->onUpdate = [this](const IslandGeometry &geometry) {
            m_drawn = geometry;
            if (onGeometryChanged)
                onGeometryChanged(geometry);
            requestPaint();
        };
        m_morph->onSettled = [this] {
            requestLayout();
            requestPaint();
        };
    }
    m_morph->morphTo(geometry);
}

void IslandView::layout()
{
    const ui::RectF rect = localRect();
    const double pad = IslandMetrics::kPadding;
    const ui::SizeF titleSize = m_title->preferredSize();
    const double titleWidth = titleSize.width;
    const double titleHeight = titleSize.height;

    if (!m_expanded) {
        // The pill: the icon and the title, centred as one.
        const double iconSize = IslandMetrics::kCollapsedIconSize;
        const double contentWidth = iconSize + kCollapsedGap + titleWidth;
        const double startX = std::max(pad, (rect.width - contentWidth) / 2.0);
        m_iconRect = ui::RectF{startX, (rect.height - iconSize) / 2.0, iconSize, iconSize};
        m_title->setGeometry({startX + iconSize + kCollapsedGap,
                              (rect.height - titleHeight) / 2.0,
                              titleWidth,
                              titleHeight});
        m_progressRect = {};
        return;
    }

    // The card: the title row, the subtitle, the progress and the actions.
    const double iconSize = IslandMetrics::kExpandedIconSize;
    const double rowHeight = std::max({iconSize, titleHeight, kCloseSize});
    double y = pad;
    m_iconRect = ui::RectF{pad, y + (rowHeight - iconSize) / 2.0, iconSize, iconSize};
    m_close->setGeometry({rect.width - pad - kCloseSize,
                          y + (rowHeight - kCloseSize) / 2.0,
                          kCloseSize,
                          kCloseSize});
    m_title->setGeometry({pad + iconSize + kIconGap,
                          y + (rowHeight - titleHeight) / 2.0,
                          rect.width - 2 * pad - iconSize - kIconGap - kCloseSize - kTitleCloseGap,
                          titleHeight});
    y += rowHeight + IslandMetrics::kRowSpacing;

    if (m_subtitle->isVisible()) {
        m_subtitle->setGeometry({pad, y, rect.width - 2 * pad, kSubtitleHeight});
        y += kSubtitleHeight + IslandMetrics::kRowSpacing;
    }
    if (m_progress->isVisible()) {
        const double trackWidth = rect.width - 2 * pad - kPercentWidth - kActionGap;
        m_progressRect = ui::RectF{pad,
                                   y + (kSubtitleHeight - IslandMetrics::kProgressHeight) / 2.0,
                                   trackWidth,
                                   IslandMetrics::kProgressHeight};
        m_progress->setGeometry({rect.width - pad - kPercentWidth, y, kPercentWidth, kSubtitleHeight});
        y += kSubtitleHeight + IslandMetrics::kRowSpacing;
    }
    if (!m_actions.empty() && m_actions.front()->isVisible()) {
        double x = pad;
        for (IslandActionView *action : m_actions) {
            if (!action->isVisible())
                continue;
            const double actionWidth = action->preferredSize().width;
            action->setGeometry({x, y, actionWidth, IslandMetrics::kActionHeight});
            x += actionWidth + kActionGap;
        }
    }
}

void IslandView::paint(ui::Painter &painter)
{
    const bool dark = ui::Theme::current().darkMode;
    // The icon: the activity's accent, or the theme's blue.
    const ui::Color icon = m_activity.accent ? ui::Color::rgb(*m_activity.accent) : ui::accent::blue;
    if (m_iconRect.width > 0)
        painter.fillEllipse(m_iconRect, icon);

    // The progress track and its fill, when the card is open on a progress.
    if (m_expanded && m_activity.kind == IslandActivity::Kind::Progress && m_progressRect.width > 0) {
        const ui::RoundedShape pill{IslandMetrics::kProgressHeight / 2, 0, ui::Corners::Circular};
        const ui::Color track = dark ? ui::Color::rgb(0xFFFFFF).withAlpha(0.25)
                                     : ui::Color::rgb(0x000000).withAlpha(0.12);
        painter.drawRoundedRect(m_progressRect, pill, track);
        const double fill = std::clamp(m_activity.progress / 100.0, 0.0, 1.0);
        const ui::RectF fillRect{m_progressRect.x,
                                 m_progressRect.y,
                                 m_progressRect.width * fill,
                                 m_progressRect.height};
        painter.drawRoundedRect(fillRect, pill, icon);
    }
}

void IslandView::pointerPress(const ui::PointerEvent &)
{
    if (onPressed)
        onPressed();
}

void IslandView::hoverChanged()
{
    if (onHoverChanged)
        onHoverChanged(isHovered());
}

} // namespace bayu::shell