// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_ISLAND_ISLAND_VIEW_H_
#define BAYU_SHELL_ISLAND_ISLAND_VIEW_H_

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "shell/island/island_activity.h"
#include "shell/island/island_spring.h"
#include "shell/island/island_style.h"
#include "ui/frame_client.h"
#include "ui/view.h"

namespace bayu::ui {
class Label;
}

namespace bayu::shell {

// Steps the island's three springs — width, height, radius — on the
// window's frames, the way ui::Animation steps an eased one: it ticks only
// while a spring moves and stops ticking at rest, so an idle island costs
// nothing. The springs are the scroller's model (semi-implicit Euler,
// frame-rate independent); the tuning is the island's (island_spring.h).
class IslandMorph : public ui::FrameClient
{
public:
    explicit IslandMorph(ui::Window *window);

    // Springs to the geometry, from wherever the springs are.
    void morphTo(const IslandGeometry &target);
    // Jumps to the geometry with no animation.
    void snap(const IslandGeometry &geometry);
    IslandGeometry current() const;

    // The geometry each tick, and once when the last spring rests.
    std::function<void(const IslandGeometry &)> onUpdate;
    std::function<void()> onSettled;

protected:
    void tick(uint64_t frameTimeNs) override;

private:
    IslandSpring m_width;
    IslandSpring m_height;
    IslandSpring m_radius;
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

    // Taken on release; the island decides what it means.
    std::function<void()> onTaken;

    bool acceptsPointer() const override { return true; }
    ui::SizeF sizeHint() const override;

protected:
    void paint(ui::Painter &painter) override;
    void layout() override;
    void pointerPress(const ui::PointerEvent &event) override;
    void pointerRelease(const ui::PointerEvent &event) override;

private:
    ui::Label *m_label = nullptr;
    uint32_t m_fill = 0x1A1A1A;
    bool m_pressed = false;
};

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

    // Collapsed (the pill) or expanded (the card).
    void setExpanded(bool expanded, bool animate);
    bool expanded() const { return m_expanded; }
    // The geometry drawn now, during a morph.
    const IslandGeometry &drawnGeometry() const { return m_drawn; }

    // The island's decisions, out of the view.
    std::function<void(const IslandGeometry &)> onGeometryChanged;
    std::function<void(bool)> onHoverChanged;
    std::function<void()> onPressed;
    std::function<void(const std::string &)> onActionTaken;

protected:
    void paint(ui::Painter &painter) override;
    void layout() override;
    bool acceptsPointer() const override { return true; }
    void pointerPress(const ui::PointerEvent &event) override;
    void hoverChanged() override;

private:
    void rebuildContent();
    void updateContentVisibility();
    IslandGeometry targetGeometry() const;
    void updateGeometry(bool animate);

    IslandActivity m_activity;
    bool m_expanded = false;
    IslandGeometry m_drawn;
    std::unique_ptr<IslandMorph> m_morph;

    // The content's views and what paint() needs from layout().
    ui::Label *m_title = nullptr;
    ui::Label *m_subtitle = nullptr;
    ui::Label *m_progress = nullptr;
    IslandActionView *m_close = nullptr;
    std::vector<IslandActionView *> m_actions;
    ui::RectF m_iconRect;
    ui::RectF m_progressRect;
};

} // namespace bayu::shell

#endif // BAYU_SHELL_ISLAND_ISLAND_VIEW_H_