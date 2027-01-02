// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_ISLAND_ISLAND_PAINTERS_H_
#define BAYU_SHELL_ISLAND_ISLAND_PAINTERS_H_

#include <string>

#include "shell/island/island_activity.h"
#include "shell/island/island_style.h"
#include "shell/island/island_theme.h"
#include "ui/label.h"
#include "ui/painter.h"

namespace bayu::shell {

// Theme-aware island palette: the shell follows Pitaloka's live theme tokens
// through the module-local island_theme.h extension. The surface stays an
// obsidian notch in both light and dark themes so it keeps AA contrast over
// transparent panels and bright wallpapers.
bool islandDark();
ui::Color islandShellFill();
ui::Color islandText();
ui::Color islandMutedText();
ui::Color islandSurfaceInk(double alpha);
ui::Color islandAccent();
ui::Color withAlpha(const ui::Color &color, double alpha);

// A collapsed-bar task's semantic ring/dot colour from the mockup palette:
// recording coral, download cyan, transfer violet stays the theme accent,
// error red for a failed transfer. Null when the task has no semantic colour
// and should fall back to the live theme accent.
ui::Color *islandTaskSemantic(const IslandBarItem &item, ui::Color &scratch);

bool privacyHasSensor(const IslandActivity &activity, const char *sensor);
ui::Color islandPrivacySensorColor(bool camera);
// The semantic accent a drawer row or progress card uses for this activity:
// recording coral, privacy green/amber, download cyan, error red, else accent.
ui::Color islandActivitySemantic(const IslandActivity &activity);
// The transfer card accent: error red for a failed transfer, emerald for a
// completed one, else the activity's semantic cyan/violet.
ui::Color islandTransferAccent(const IslandActivity &activity);
double privacyWidth(const IslandActivity &activity);
void paintPrivacyIcons(ui::Painter &painter, const IslandActivity &activity, const ui::RectF &area,
                       double side, double alpha);

std::string percentText(double progress);

ui::RectF lerpRect(const ui::RectF &a, const ui::RectF &b, double t);
IslandGeometry lerpGeometry(const IslandGeometry &a, const IslandGeometry &b, double t);

void paintProgressRing(ui::Painter &painter, const ui::RectF &rect, double progress,
                       const IslandTheme &theme, double alpha,
                       const ui::Color *semantic = nullptr,
                       double stroke = IslandMetrics::kBarRingStroke);
void paintDownloadIcon(ui::Painter &painter, const ui::RectF &rect, const ui::Color &ink,
                       double scale = 1.0);

void paintCopyIcon(ui::Painter &painter, const ui::RectF &rect, const ui::Color &ink,
                   double scale = 1.0);
void paintMoveIcon(ui::Painter &painter, const ui::RectF &rect, const ui::Color &ink,
                   double scale = 1.0);
void paintDeleteIcon(ui::Painter &painter, const ui::RectF &rect, const ui::Color &ink,
                     double scale = 1.0);
// The collapsed task ring's glyph by operation: download arrow, move arrow,
// trash for delete, copy frames otherwise.
void paintTaskIcon(ui::Painter &painter, const IslandBarItem &item, const ui::RectF &rect,
                   const ui::Color &ink, double scale = 1.0);
// The OSD level HUD's 14 px mode glyph: a speaker (with mute cross when
// muted) for volume, or a sun for brightness, in the mode's accent token.
void paintLevelHudIcon(ui::Painter &painter, const ui::RectF &rect, bool brightness,
                       bool muted, const ui::Color &ink);
// The collapsed bar's privacy micro-bubble: a translucent surface with one
// 7 px semantic dot per active sensor.
void paintPrivacyBubble(ui::Painter &painter, const IslandActivity &activity, const ui::RectF &area,
                        double alpha);
// The Hub Grid pill's 2x2 grid of 3 px squares.
void paintGridIcon(ui::Painter &painter, const ui::RectF &area, const ui::Color &ink);
void paintBellIcon(ui::Painter &painter, const ui::RectF &rect, const ui::Color &ink);
void paintPlayRing(ui::Painter &painter, const ui::RectF &rect, const IslandTheme &theme,
                   double phase, double spin, double alpha);
void paintWaveform(ui::Painter &painter, const ui::RectF &rect, const IslandTheme &theme,
                   double phase, double energy, double alpha);

// A Label that edge-fades its own glyphs while the marquee scrolls: when the
// mask is armed, the text renders into an offscreen layer which is then drawn
// back through a kDstIn horizontal alpha gradient — opaque in the centre,
// fading at the slot's edges — so the fade acts on the real text pixels, not
// a surface-coloured patch over them. When disarmed (the title fits its
// slot), the label paints directly with no layer.
class MarqueeLabel : public ui::Label
{
public:
    // The mask's slot bounds, in the label's own coordinates, and the
    // marquee's scroll offset (a left fade only once the text has scrolled
    // past the slot's leading edge).
    bool maskArmed = false;
    ui::RectF maskRect;
    double maskScrollOffset = 0;
    // Surface color of the pill/capsule for edge-fade overlay.
    ui::Color fadeColor;

protected:
    void paint(ui::Painter &painter) override
    {
        if (!maskArmed || maskRect.width <= 0 || maskRect.height <= 0) {
            Label::paint(painter);
            return;
        }
        painter.save();
        painter.clip(maskRect);
        
        // Draw the text first.
        Label::paint(painter);
        
        // Overlay horizontal edge-fade strips: surface color to transparent.
        const double fadeW = std::min(18.0, maskRect.width * 0.25);
        const bool fadeLeft = maskScrollOffset > 0.5;
        
        if (fadeLeft) {
            // Left edge fade: surface color at left edge, transparent at fadeW.
            ui::LinearGradient leftGradient{
                {maskRect.x, maskRect.y},
                {maskRect.x + fadeW, maskRect.y},
                {{0.0, fadeColor}, {1.0, fadeColor.withAlpha(0)}}};
            painter.fillRoundedRect(
                {maskRect.x, maskRect.y, fadeW, maskRect.height}, 0, leftGradient);
        } else {
            // Right edge fade: surface color at right edge, transparent at width - fadeW.
            ui::LinearGradient rightGradient{
                {maskRect.x + maskRect.width - fadeW, maskRect.y},
                {maskRect.x + maskRect.width, maskRect.y},
                {{0.0, fadeColor}, {1.0, fadeColor.withAlpha(0)}}};
            painter.fillRoundedRect(
                {maskRect.x + maskRect.width - fadeW, maskRect.y, fadeW, maskRect.height}, 0, rightGradient);
        }
        
        painter.restore();
    }
};

} // namespace bayu::shell

#endif // BAYU_SHELL_ISLAND_ISLAND_PAINTERS_H_
