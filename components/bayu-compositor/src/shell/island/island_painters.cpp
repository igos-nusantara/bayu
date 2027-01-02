// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/island/island_painters.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "shell/controlcenter/panel_style.h"
#include "ui/theme.h"

namespace bayu::shell {

constexpr double kPlayRingStroke = 1.7;

bool islandDark()
{
    return ui::Theme::current().darkMode;
}

ui::Color islandShellFill()
{
    return islandTheme().surface;
}

ui::Color islandText()
{
    return islandTheme().textPrimary;
}

ui::Color islandMutedText()
{
    return islandTheme().textMuted;
}

ui::Color islandSurfaceInk(double alpha)
{
    return ui::Color::rgb(0xFFFFFFu).withAlpha(alpha);
}

ui::Color islandAccent()
{
    return islandTheme().accent;
}

ui::Color withAlpha(const ui::Color &color, double alpha)
{
    // `alpha` scales the colour's own alpha (0–255) as a fraction; clamping
    // the raw byte product to [0, 1] snapped every translucent fill opaque.
    return color.withAlpha(std::clamp(color.a / 255.0 * alpha, 0.0, 1.0));
}

ui::Color *islandTaskSemantic(const IslandBarItem &item, ui::Color &scratch)
{
    if (!item.activity)
        return nullptr;
    // A failed operation is red; a running download cyan; a file copy or move
    // the violet transfer token (deletes and errors take the red).
    if (item.activity->accent && *item.activity->accent == kErrorColor) {
        scratch = ui::Color::rgb(kErrorColor);
        return &scratch;
    }
    if (item.role == IslandBarRole::Download) {
        scratch = ui::Color::rgb(kDownloadColor);
        return &scratch;
    }
    if (item.role == IslandBarRole::FileTransfer) {
        scratch = ui::Color::rgb(islandFileOpDeletes(*item.activity) ? kErrorColor : kFileCopyColor);
        return &scratch;
    }
    if (item.role == IslandBarRole::Recording) {
        scratch = ui::Color::rgb(kRecordingColor);
        return &scratch;
    }
    return nullptr;
}

bool privacyHasSensor(const IslandActivity &activity, const char *sensor)
{
    return activity.icon.find(sensor) != std::string::npos;
}

ui::Color islandPrivacySensorColor(bool camera)
{
    return ui::Color::rgb(camera ? kPrivacyCameraColor : kPrivacyMicrophoneColor);
}

ui::Color islandActivitySemantic(const IslandActivity &activity)
{
    if (activity.accent && *activity.accent == kErrorColor)
        return ui::Color::rgb(kErrorColor);
    if (activity.id == "recording" || activity.category == IslandActivity::Category::ActiveCallRecording)
        return ui::Color::rgb(kRecordingColor);
    if (activity.id == "media" || activity.category == IslandActivity::Category::Media)
        return ui::Color::rgb(kMediaColor);
    if (activity.id.rfind("privacy", 0) == 0) {
        const bool camera = privacyHasSensor(activity, "camera");
        const bool microphone = privacyHasSensor(activity, "microphone");
        return islandPrivacySensorColor(camera || !microphone);
    }
    if (activity.id.rfind("download", 0) == 0)
        return ui::Color::rgb(kDownloadColor);
    if (activity.id.rfind("file-op", 0) == 0 || activity.id.rfind("copy", 0) == 0
        || activity.icon.rfind("edit-", 0) == 0 || activity.icon.rfind("user-trash", 0) == 0
        || activity.icon.rfind("package-x-generic", 0) == 0)
        return ui::Color::rgb(islandFileOpDeletes(activity) ? kErrorColor : kFileCopyColor);
    return islandAccent();
}

ui::Color islandTransferAccent(const IslandActivity &activity)
{
    if (islandTransferFailed(activity))
        return ui::Color::rgb(kErrorColor);
    if (islandTransferComplete(activity))
        return ui::Color::rgb(0x4ADE80u);
    return islandActivitySemantic(activity);
}

double privacyWidth(const IslandActivity &activity)
{
    const int count = std::max(1, (privacyHasSensor(activity, "camera") ? 1 : 0)
                                     + (privacyHasSensor(activity, "microphone") ? 1 : 0));
    return 2 * kPrivacyBubblePad + count * kPrivacyDotSize + (count - 1) * kPrivacyDotGap;
}

// Draws the active capture sensors' icons centred in `area`; `side` is each
// icon's side. Falls back to the old green dot if neither sensor is named.
void paintPrivacyIcons(ui::Painter &painter, const IslandActivity &activity, const ui::RectF &area,
                        double side, double alpha)
{
    const bool camera = privacyHasSensor(activity, "camera");
    const bool microphone = privacyHasSensor(activity, "microphone");
    if (!camera && !microphone) {
        const double d = std::min(6.0, area.width);
        const ui::RectF dot{area.x + (area.width - d) / 2.0, area.y + (area.height - d) / 2.0, d, d};
        const ui::Color fallback = ui::Color::rgb(kPrivacyCameraColor);
        painter.drawShadow(dot, d / 2.0, 4, withAlpha(fallback, 0.45 * alpha));
        painter.fillEllipse(dot, withAlpha(fallback, 0.95 * alpha));
        return;
    }
    const double gap = camera && microphone ? kPrivacyIconGap : 0;
    const double total = (camera ? side : 0) + (microphone ? side : 0) + gap;
    double x = area.x + (area.width - total) / 2.0;
    const double y = area.y + (area.height - side) / 2.0;
    auto draw = [&](const char *name, const ui::Color &color) {
        const std::string file = panel::artwork(name, islandDark());
        if (!file.empty())
            painter.drawSvg(file, ui::RectF{x, y, side, side}, color.withAlpha(alpha));
        x += side + gap;
    };
    if (camera)
        draw("camera", ui::Color::rgb(kPrivacyCameraColor));
    if (microphone)
        draw("microphone", ui::Color::rgb(kPrivacyMicrophoneColor));
}

std::string percentText(double progress)
{
    char buffer[8];
    std::snprintf(buffer, sizeof buffer, "%d%%", int(std::lround(std::clamp(progress, 0.0, 100.0))));
    return buffer;
}

ui::RectF lerpRect(const ui::RectF &a, const ui::RectF &b, double t)
{
    return ui::RectF{a.x + (b.x - a.x) * t,
                     a.y + (b.y - a.y) * t,
                     a.width + (b.width - a.width) * t,
                     a.height + (b.height - a.height) * t};
}

IslandGeometry lerpGeometry(const IslandGeometry &a, const IslandGeometry &b, double t)
{
    return IslandGeometry{a.width + (b.width - a.width) * t,
                          a.height + (b.height - a.height) * t,
                          a.radius + (b.radius - a.radius) * t};
}

// A compact circular progress ring: muted track + the activity's semantic
// accent arc (the theme accent when no semantic colour is given).
void paintProgressRing(ui::Painter &painter, const ui::RectF &rect, double progress,
                        const IslandTheme &theme, double alpha,
                        const ui::Color *semantic, double stroke)
{
    const ui::Color &arc = semantic ? *semantic : theme.accent;
    const ui::RectF ring{rect.x + stroke / 2.0, rect.y + stroke / 2.0,
                          rect.width - stroke, rect.height - stroke};
    ui::Path track;
    track.addEllipse(ring);
    painter.strokePath(track, withAlpha(theme.track, alpha), stroke, ui::LineCap::Round,
                        ui::LineJoin::Round);
    const double fraction = std::clamp(progress / 100.0, 0.0, 1.0);
    if (fraction > 0.001) {
        ui::Path arcPath;
        arcPath.arcTo(ring, -90.0, 360.0 * fraction);
        painter.strokePath(arcPath, withAlpha(arc, alpha), stroke, ui::LineCap::Round,
                            ui::LineJoin::Round);
    }
}

void paintDownloadIcon(ui::Painter &painter, const ui::RectF &rect, const ui::Color &ink,
                       double scale)
{
    const double cx = rect.x + rect.width / 2.0;
    const double cy = rect.y + rect.height / 2.0;
    const double s = scale;
    ui::Path arrow;
    arrow.moveTo(cx, cy - 3.6 * s);
    arrow.lineTo(cx, cy + 3.6 * s);
    arrow.moveTo(cx - 3.0 * s, cy + 0.6 * s);
    arrow.lineTo(cx, cy + 3.6 * s);
    arrow.lineTo(cx + 3.0 * s, cy + 0.6 * s);
    painter.strokePath(arrow, ink, 1.6, ui::LineCap::Round, ui::LineJoin::Round);
}

void paintCopyIcon(ui::Painter &painter, const ui::RectF &rect, const ui::Color &ink,
                   double scale)
{
    const double cx = rect.x + rect.width / 2.0;
    const double cy = rect.y + rect.height / 2.0;
    const double s = scale;
    ui::Path back;
    back.addRoundedRect(ui::RectF{cx - 2.4 * s, cy - 4.4 * s, 6.4 * s, 7.4 * s}, 1.6 * s,
                        1.6 * s);
    ui::Path front;
    front.addRoundedRect(ui::RectF{cx - 4.0 * s, cy - 2.0 * s, 6.4 * s, 7.4 * s}, 1.6 * s,
                         1.6 * s);
    const double stroke = 1.4 + 0.2 * std::max(0.0, s - 1.0);
    painter.strokePath(back, ink, stroke, ui::LineCap::Round, ui::LineJoin::Round);
    painter.strokePath(front, ink, stroke, ui::LineCap::Round, ui::LineJoin::Round);
}

void paintMoveIcon(ui::Painter &painter, const ui::RectF &rect, const ui::Color &ink,
                   double scale)
{
    // A short right arrow: the "move to" operation.
    const double cx = rect.x + rect.width / 2.0;
    const double cy = rect.y + rect.height / 2.0;
    const double s = scale;
    ui::Path arrow;
    arrow.moveTo(cx - 3.8 * s, cy);
    arrow.lineTo(cx + 3.8 * s, cy);
    arrow.moveTo(cx + 0.8 * s, cy - 3.0 * s);
    arrow.lineTo(cx + 3.8 * s, cy);
    arrow.lineTo(cx + 0.8 * s, cy + 3.0 * s);
    painter.strokePath(arrow, ink, 1.6, ui::LineCap::Round, ui::LineJoin::Round);
}

void paintDeleteIcon(ui::Painter &painter, const ui::RectF &rect, const ui::Color &ink,
                     double scale)
{
    // A trash can: lid, body and a single rib.
    const double cx = rect.x + rect.width / 2.0;
    const double cy = rect.y + rect.height / 2.0;
    const double s = scale;
    ui::Path lid;
    lid.moveTo(cx - 4.4 * s, cy - 3.4 * s);
    lid.lineTo(cx + 4.4 * s, cy - 3.4 * s);
    lid.moveTo(cx - 1.6 * s, cy - 5.0 * s);
    lid.lineTo(cx + 1.6 * s, cy - 5.0 * s);
    painter.strokePath(lid, ink, 1.4, ui::LineCap::Round, ui::LineJoin::Round);
    ui::Path body;
    body.moveTo(cx - 3.2 * s, cy - 3.4 * s);
    body.lineTo(cx - 2.6 * s, cy + 4.6 * s);
    body.lineTo(cx + 2.6 * s, cy + 4.6 * s);
    body.lineTo(cx + 3.2 * s, cy - 3.4 * s);
    painter.strokePath(body, ink, 1.4, ui::LineCap::Round, ui::LineJoin::Round);
}

void paintTaskIcon(ui::Painter &painter, const IslandBarItem &item, const ui::RectF &rect,
                   const ui::Color &ink, double scale)
{
    if (!item.activity)
        return;
    if (item.role == IslandBarRole::Download) {
        paintDownloadIcon(painter, rect, ink, scale);
    } else if (item.role == IslandBarRole::FileTransfer && islandFileOpDeletes(*item.activity)) {
        paintDeleteIcon(painter, rect, ink, scale);
    } else if (item.role == IslandBarRole::FileTransfer && islandFileOpMoves(*item.activity)) {
        paintMoveIcon(painter, rect, ink, scale);
    } else {
        paintCopyIcon(painter, rect, ink, scale);
    }
}

void paintLevelHudIcon(ui::Painter &painter, const ui::RectF &rect, bool brightness,
                       bool muted, const ui::Color &ink)
{
    const double side = std::min(rect.width, rect.height);
    const double scale = side / 14.0;
    const double cx = rect.x + rect.width / 2.0;
    const double cy = rect.y + rect.height / 2.0;
    const double stroke = 1.5 * scale;
    if (brightness) {
        ui::Path disc;
        disc.addEllipse(ui::RectF{cx - 2.2 * scale, cy - 2.2 * scale,
                                  4.4 * scale, 4.4 * scale});
        painter.strokePath(disc, ink, stroke, ui::LineCap::Round, ui::LineJoin::Round);
        ui::Path rays;
        for (int i = 0; i < 8; ++i) {
            const double angle = double(i) * M_PI / 4.0;
            const double c = std::cos(angle);
            const double s = std::sin(angle);
            rays.moveTo(cx + c * 4.0 * scale, cy + s * 4.0 * scale);
            rays.lineTo(cx + c * 5.9 * scale, cy + s * 5.9 * scale);
        }
        painter.strokePath(rays, ink, stroke, ui::LineCap::Round, ui::LineJoin::Round);
        return;
    }
    ui::Path body;
    body.moveTo(cx - 5.4 * scale, cy - 1.7 * scale);
    body.lineTo(cx - 2.8 * scale, cy - 1.7 * scale);
    body.lineTo(cx - 0.2 * scale, cy - 4.2 * scale);
    body.lineTo(cx - 0.2 * scale, cy + 4.2 * scale);
    body.lineTo(cx - 2.8 * scale, cy + 1.7 * scale);
    body.lineTo(cx - 5.4 * scale, cy + 1.7 * scale);
    body.close();
    painter.fillPath(body, ink);
    if (muted) {
        ui::Path cross;
        cross.moveTo(cx + 2.4 * scale, cy - 1.7 * scale);
        cross.lineTo(cx + 5.6 * scale, cy + 1.7 * scale);
        cross.moveTo(cx + 5.6 * scale, cy - 1.7 * scale);
        cross.lineTo(cx + 2.4 * scale, cy + 1.7 * scale);
        painter.strokePath(cross, ink, stroke, ui::LineCap::Round, ui::LineJoin::Round);
    } else {
        ui::Path waves;
        waves.moveTo(cx + 2.2 * scale, cy - 1.9 * scale);
        waves.cubicTo(cx + 3.6 * scale, cy - 0.8 * scale, cx + 3.6 * scale,
                      cy + 0.8 * scale, cx + 2.2 * scale, cy + 1.9 * scale);
        waves.moveTo(cx + 4.1 * scale, cy - 3.5 * scale);
        waves.cubicTo(cx + 6.6 * scale, cy - 1.5 * scale, cx + 6.6 * scale,
                      cy + 1.5 * scale, cx + 4.1 * scale, cy + 3.5 * scale);
        painter.strokePath(waves, ink, stroke, ui::LineCap::Round, ui::LineJoin::Round);
    }
}

void paintPrivacyBubble(ui::Painter &painter, const IslandActivity &activity, const ui::RectF &area,
                        double alpha)
{
    const IslandTheme theme = islandTheme();
    painter.drawRoundedRect(area, ui::RoundedShape{14, 0, ui::Corners::Circular},
                            withAlpha(theme.surface, alpha), 1, withAlpha(theme.hairline, alpha));
    const bool camera = privacyHasSensor(activity, "camera");
    const bool microphone = privacyHasSensor(activity, "microphone");
    const int count = std::max(1, (camera ? 1 : 0) + (microphone ? 1 : 0));
    const double total = count * kPrivacyDotSize + (count - 1) * kPrivacyDotGap;
    double x = area.x + (area.width - total) / 2.0;
    const double y = area.y + (area.height - kPrivacyDotSize) / 2.0;
    const double gap = camera && microphone ? kPrivacyDotGap : 0.0;
    auto dot = [&](uint32_t color) {
        const ui::RectF d{x, y, kPrivacyDotSize, kPrivacyDotSize};
        painter.drawShadow(d, kPrivacyDotSize / 2.0, 3, withAlpha(ui::Color::rgb(color), 0.45 * alpha));
        painter.fillEllipse(d, withAlpha(ui::Color::rgb(color), alpha));
        x += kPrivacyDotSize + gap;
    };
    if (camera)
        dot(kPrivacyCameraColor);
    if (microphone)
        dot(kPrivacyMicrophoneColor);
    if (!camera && !microphone)
        dot(kPrivacyCameraColor);
}

void paintGridIcon(ui::Painter &painter, const ui::RectF &area, const ui::Color &ink)
{
    // The 2x2 grid: four 3 px squares, a 2 px gutter, centred in the pill.
    constexpr double kCell = 3.0;
    constexpr double kGutter = 2.0;
    const double total = 2 * kCell + kGutter;
    const double x = area.x + (area.width - total) / 2.0;
    const double y = area.y + (area.height - total) / 2.0;
    for (int row = 0; row < 2; ++row) {
        for (int col = 0; col < 2; ++col) {
            painter.fillRoundedRect(ui::RectF{x + col * (kCell + kGutter),
                                              y + row * (kCell + kGutter), kCell, kCell},
                                    1.0, ink);
        }
    }
}

// The idle pill's notification bell: a crisp 1.5 px outline (dome, lip and
// clapper), optically centred in its ~13 px slot, following paintDownloadIcon.
void paintBellIcon(ui::Painter &painter, const ui::RectF &rect, const ui::Color &ink)
{
    const double cx = rect.x + rect.width / 2.0;
    const double cy = rect.y + rect.height / 2.0;
    ui::Path bell;
    // The dome: flared shoulders down to the lip.
    bell.moveTo(cx - 5.2, cy + 3.6);
    bell.cubicTo(cx - 5.2, cy + 1.2, cx - 5.0, cy + 0.8, cx - 5.0, cy - 0.6);
    bell.cubicTo(cx - 5.0, cy - 4.4, cx - 2.8, cy - 6.4, cx, cy - 6.4);
    bell.cubicTo(cx + 2.8, cy - 6.4, cx + 5.0, cy - 4.4, cx + 5.0, cy - 0.6);
    bell.cubicTo(cx + 5.0, cy + 0.8, cx + 5.2, cy + 1.2, cx + 5.2, cy + 3.6);
    bell.close();
    painter.fillPath(bell.stroked(1.5, ui::LineCap::Round, ui::LineJoin::Round), ink);
    // The clapper: a small arc under the lip.
    ui::Path clapper;
    clapper.moveTo(cx - 1.8, cy + 6.0);
    clapper.cubicTo(cx - 1.0, cy + 6.8, cx + 1.0, cy + 6.8, cx + 1.8, cy + 6.0);
    painter.fillPath(clapper.stroked(1.5, ui::LineCap::Round, ui::LineJoin::Round), ink);
}

// The fallback icon when album art is missing, loading or failed: a rotating
// sweep-gradient accent play-ring, spring-damped to rest when paused.
void paintPlayRing(ui::Painter &painter, const ui::RectF &rect, const IslandTheme &theme,
                    double phase, double spin, double alpha)
{
    const ui::RectF ring{rect.x + kPlayRingStroke / 2.0, rect.y + kPlayRingStroke / 2.0,
                          rect.width - kPlayRingStroke, rect.height - kPlayRingStroke};
    ui::Path track;
    track.addEllipse(ring);
    painter.strokePath(track, withAlpha(theme.accent, 0.28 * alpha), 1.2, ui::LineCap::Round,
                        ui::LineJoin::Round);
    const double sweep = M_PI * 1.45;
    constexpr int kSegments = 3;
    for (int i = 0; i < kSegments; ++i) {
        ui::Path arc;
        arc.arcTo(ring, phase + sweep * double(i) / kSegments, sweep / kSegments + 0.06);
        painter.strokePath(arc, withAlpha(theme.accent, alpha * (0.95 - i * 0.28)),
                            kPlayRingStroke, ui::LineCap::Round, ui::LineJoin::Round);
    }
    const double cx = rect.x + rect.width / 2.0 + 0.6;
    const double cy = rect.y + rect.height / 2.0;
    const double half = std::min(rect.width, rect.height) * 0.22;
    ui::Path play;
    play.moveTo(cx - half * 0.75, cy - half);
    play.lineTo(cx + half * 0.95, cy);
    play.lineTo(cx - half * 0.75, cy + half);
    play.close();
    painter.fillPath(play, withAlpha(theme.accent, alpha * (0.6 + 0.4 * spin)));
}

// Four minimal vertical equalizer bars: animated in primary ink + accent
// while playing, flat and damped when paused.
void paintWaveform(ui::Painter &painter, const ui::RectF &rect, const IslandTheme &theme,
                     double phase, double energy, double alpha)
{
    const int bars = IslandMetrics::kBarWaveformBars;
    // 3 px bars at the 20 px wide EQ; a proportional gutter on the narrower one.
    const double gap = std::max(1.5, (rect.width - 4.0 * 3.0) / 3.0);
    const double barW = std::max(1.5, (rect.width - gap * (bars - 1)) / bars);
    for (int i = 0; i < bars; ++i) {
        const double wobble = 0.5 + 0.5 * std::sin(phase * (5.0 + i * 0.7) + i * 1.1);
        const double level = 0.22 + 0.78 * wobble * std::clamp(energy, 0.0, 1.0);
        const double h = std::max(4.0, rect.height * level);
        const double x = rect.x + i * (barW + gap);
        const double y = rect.y + (rect.height - h) / 2.0;
        const ui::Color ink = i == bars / 2 ? withAlpha(theme.accent, alpha)
                                             : withAlpha(theme.textPrimary, alpha * 0.9);
        // A capped radius reads as a crisp vertical bar, never a tiny dot.
        painter.fillRoundedRect(ui::RectF{x, y, barW, h}, std::min(barW / 2.0, 1.5), ink);
    }
}

} // namespace bayu::shell
