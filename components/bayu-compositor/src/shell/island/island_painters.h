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

bool privacyHasSensor(const IslandActivity &activity, const char *sensor);
double privacyWidth(const IslandActivity &activity);
void paintPrivacyIcons(ui::Painter &painter, const IslandActivity &activity, const ui::RectF &area,
                       double side, double alpha);

std::string percentText(double progress);

ui::RectF lerpRect(const ui::RectF &a, const ui::RectF &b, double t);
IslandGeometry lerpGeometry(const IslandGeometry &a, const IslandGeometry &b, double t);

void paintProgressRing(ui::Painter &painter, const ui::RectF &rect, double progress,
                       const IslandTheme &theme, double alpha);
void paintDownloadIcon(ui::Painter &painter, const ui::RectF &rect, const ui::Color &ink);
void paintCopyIcon(ui::Painter &painter, const ui::RectF &rect, const ui::Color &ink);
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

protected:
    void paint(ui::Painter &painter) override
    {
        if (!maskArmed || maskRect.width <= 0 || maskRect.height <= 0) {
            Label::paint(painter);
            return;
        }
        // The text first, into the layer.
        painter.beginLayer(maskRect);
        Label::paint(painter);
        // Then the layer comes back with a kDstIn alpha gradient: opaque from
        // the leading fade's end on, fading to transparent at the leading
        // edge when the text has scrolled past the slot's start.
        const double fadeW = std::min(18.0, maskRect.width * 0.25);
        const bool fadeLeft = maskScrollOffset > 0.5;
        painter.endHorizontalAlphaFade(fadeLeft ? fadeW / maskRect.width : 1.0);
    }
};

} // namespace bayu::shell

#endif // BAYU_SHELL_ISLAND_ISLAND_PAINTERS_H_
