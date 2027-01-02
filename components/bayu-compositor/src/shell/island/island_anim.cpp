// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/island/island_anim.h"

#include "shell/island/island_style.h"

namespace bayu::shell {

// --- IslandMorph ---

IslandMorph::IslandMorph(ui::Window *window)
    : ui::FrameClient(window)
{
}

void IslandMorph::morphTo(double progress)
{
    m_progress.setTarget(progress);
    if (!isTicking()) {
        // Re-anchored on the next tick, keeping the spring's place.
        m_lastNs = 0;
        startTicking();
    }
}

void IslandMorph::snap(double progress)
{
    m_progress.snap(progress);
    stopTicking();
    if (onUpdate)
        onUpdate(progress);
}

void IslandMorph::tick(uint64_t frameTimeNs)
{
    if (!m_lastNs) {
        m_lastNs = frameTimeNs;
        return;
    }
    const double dt = double(frameTimeNs - m_lastNs) / 1e9;
    m_lastNs = frameTimeNs;
    m_progress.step(dt);
    if (onUpdate)
        onUpdate(m_progress.position());
    if (m_progress.atRest()) {
        stopTicking();
        if (onSettled)
            onSettled();
    }
}

void IslandGap::kick(double from)
{
    // Start the spring at `from` with the rest as its target; it glides
    // there with the island's tuning (a soft overshoot at ~3 Hz).
    m_gap.snap(from);
    m_gap.setTarget(IslandMetrics::kElasticGap);
    if (!isTicking()) {
        // Re-anchored on the next tick, keeping the spring's place.
        m_lastNs = 0;
        startTicking();
    }
}

void IslandGap::tick(uint64_t frameTimeNs)
{
    if (!m_lastNs) {
        m_lastNs = frameTimeNs;
        return;
    }
    const double dt = double(frameTimeNs - m_lastNs) / 1e9;
    m_lastNs = frameTimeNs;
    m_gap.step(dt);
    if (onGap)
        onGap();
    if (m_gap.atRest())
        stopTicking();
}

IslandBreath::IslandBreath(ui::Window *window)
    : ui::FrameClient(window)
{
}

void IslandBreath::setHovered(bool hovered)
{
    const double target = hovered ? 1.0 : 0.0;
    if (m_breath.target() == target)
        return;
    m_breath.setTarget(target);
    if (!isTicking()) {
        m_lastNs = 0;
        startTicking();
    }
}

void IslandBreath::tick(uint64_t frameTimeNs)
{
    if (!m_lastNs) {
        m_lastNs = frameTimeNs;
        return;
    }
    const double dt = double(frameTimeNs - m_lastNs) / 1e9;
    m_lastNs = frameTimeNs;
    m_breath.step(dt);
    if (onBreath)
        onBreath();
    if (m_breath.atRest())
        stopTicking();
}


} // namespace bayu::shell
