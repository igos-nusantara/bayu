// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_ISLAND_ISLAND_ANIM_H_
#define BAYU_SHELL_ISLAND_ISLAND_ANIM_H_

#include <functional>

#include "shell/island/island_spring.h"
#include "shell/island/island_style.h"
#include "ui/frame_client.h"
#include "ui/view.h"

namespace bayu::ui {
class Window;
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


} // namespace bayu::shell

#endif // BAYU_SHELL_ISLAND_ISLAND_ANIM_H_
