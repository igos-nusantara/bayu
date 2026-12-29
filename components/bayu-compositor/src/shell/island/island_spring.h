// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_ISLAND_ISLAND_SPRING_H_
#define BAYU_SHELL_ISLAND_ISLAND_SPRING_H_

#include <algorithm>
#include <cmath>

namespace bayu::shell {

// A damped spring, the model ui::Scroller coasts with: semi-implicit Euler
// stepped by the real frame delta, so it is stable and frame-rate
// independent. Pure math, no scene; the island's unit tests step it at 30,
// 60 and 144 Hz and compare.
class IslandSpring
{
public:
    // The island's tuning: a gentle spring, ~0.3 s to settle with a soft
    // overshoot (ζ ≈ 0.75 at ~3 Hz), the calm Apple-island feel rather than
    // a snappy pop.
    static constexpr double kFrequencyHz = 3.0;
    static constexpr double kDamping = 0.75;
    // At rest within these of the target: snapped there, no more ticking.
    static constexpr double kSettleDistance = 0.5;
    static constexpr double kSettleVelocity = 2.0;
    // A dropped frame never steps more than this, so the spring cannot
    // explode when the loop stalls.
    static constexpr double kMaxDeltaSeconds = 1.0 / 30.0;
    // The frame delta is split into substeps no larger than this, so the
    // semi-implicit Euler stays inside its stability region at 30, 60 and
    // 144 Hz alike: at most a handful of extra additions per frame.
    static constexpr double kMaxSubstepSeconds = 1.0 / 120.0;

    explicit IslandSpring(double target = 0.0)
        : m_position(target)
        , m_velocity(0.0)
        , m_target(target)
    {
    }

    // Retargets mid-flight; the spring keeps its velocity and glides there.
    void setTarget(double target) { m_target = target; }
    // Jumps to a value at rest, with no animation.
    void snap(double value)
    {
        m_position = value;
        m_velocity = 0.0;
        m_target = value;
    }

    double position() const { return m_position; }
    double velocity() const { return m_velocity; }
    double target() const { return m_target; }
    bool atRest() const { return m_position == m_target && m_velocity == 0.0; }

    // Advances the spring by dt seconds, clamped and split into substeps;
    // snaps when within the rest criterion of the target.
    void step(double dtSeconds)
    {
        double remaining = std::clamp(dtSeconds, 0.0, kMaxDeltaSeconds);
        const double omega = 2.0 * M_PI * kFrequencyHz;
        while (remaining > 0) {
            const double dt = std::min(remaining, kMaxSubstepSeconds);
            remaining -= dt;
            const double acceleration =
                    -omega * omega * (m_position - m_target) - 2.0 * kDamping * omega * m_velocity;
            m_velocity += acceleration * dt; // semi-implicit Euler
            m_position += m_velocity * dt;
            if (std::abs(m_position - m_target) < kSettleDistance && std::abs(m_velocity) < kSettleVelocity) {
                m_position = m_target;
                m_velocity = 0.0;
                return;
            }
        }
    }

private:
    double m_position;
    double m_velocity;
    double m_target;
};

} // namespace bayu::shell

#endif // BAYU_SHELL_ISLAND_ISLAND_SPRING_H_