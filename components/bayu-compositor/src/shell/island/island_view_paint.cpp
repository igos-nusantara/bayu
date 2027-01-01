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
#include "shell/controlcenter/panel_style.h"
#include "ui/theme.h"

namespace bayu::shell {

// --- IslandView: painting ---

void IslandView::paint(ui::Painter &painter)
{
    const ui::RectF bounds = localRect();

    // The docked glassmorphism shell: a deep translucent dark tint over the
    // window's backdrop blur, in the docked container shape — a flush pill
    // inside the top panel, or a card springing down out of it — with a
    // luminous gradient border.
    const bool mediaCard = m_activity.category == IslandActivity::Category::Media
                           && m_expansion != IslandExpansion::Compact;
    const ui::Path shell = buildDockedIslandPath(bounds.width, bounds.height, IslandMetrics::kDockPanelHeight,
                                                 m_drawn.radius, IslandMetrics::kExpandedShoulderRadius);
    // No drop shadow: the docked card is flush with the top panel, and a
    // rounded-rect shadow bloomed outside the top corners and below the
    // silhouette as a muddy halo. The translucent glass tint, backdrop blur
    // and luminous border define the card on their own.
    painter.fillPath(shell, islandShellFill());

    // A crisp 1 px subtle inner hairline border so the obsidian notch stays
    // legible over bright and dark wallpapers without a neon outline.
    constexpr double kBorderWidth = 1.0;
    ui::Path ring;
    ring.setFillRule(ui::Path::FillRule::EvenOdd);
    ring.addPath(shell);
    ui::Path inner = buildDockedIslandPath(bounds.width - 2 * kBorderWidth, bounds.height - 2 * kBorderWidth,
                                           IslandMetrics::kDockPanelHeight,
                                           std::max(m_drawn.radius - kBorderWidth, 0.0),
                                           std::max(IslandMetrics::kExpandedShoulderRadius - kBorderWidth, 0.0));
    inner.translate(kBorderWidth, kBorderWidth);
    ring.addPath(inner);
    painter.fillPath(ring, islandSurfaceInk(0.10));

    const double barFade = 1 - m_morphProgress;
    // The collapsed multi-task notch: each module sits on a subtle chip, with
    // the media chip's animated play-ring fallback and live waveform, and the
    // download / file-copy chips' compact progress rings. Fades out with the
    // morph into the expanded card.
    const bool barIdleClock = m_slots.primary && m_slots.primary->id == "clock";
    const bool hasBarTasks = !m_barPlan.items.empty();
    if (barFade > 0.02 && hasBarTasks) {
        const IslandTheme theme = islandTheme();
        const bool hoveredNow = isHovered() && m_morphProgress < 0.5;
        const ui::Color chipFill = hoveredNow ? theme.chipHover : theme.chip;
        for (const ui::RectF &chip : m_barChips) {
            painter.drawRoundedRect(chip, ui::RoundedShape{theme.chipRadius, 0, ui::Corners::Circular},
                                     withAlpha(chipFill, barFade), 1,
                                     withAlpha(theme.hairline, barFade));
        }
        if (m_clockRect.width > 0) {
            const ui::RectF clockChip{m_clockRect.x - kClockChipPadH,
                                       (bounds.height - theme.chipHeight) / 2.0,
                                       m_clockRect.width + 2 * kClockChipPadH,
                                       theme.chipHeight};
            painter.drawRoundedRect(clockChip, ui::RoundedShape{theme.chipRadius, 0, ui::Corners::Circular},
                                     withAlpha(chipFill, barFade), 1,
                                     withAlpha(theme.hairline, barFade));
        }
        const double ringPhaseDegrees = m_ringPhase * 180.0 / 3.14159265358979323846;
        const bool artReady = !m_art->source().empty()
                            && m_art->status() == ui::ImageView::Status::Ready;
        const double mediaEnergy = m_ringSpring
                ? std::clamp(m_ringSpring->position(), 0.0, 1.0)
                : (m_activity.wantsFrames ? 1.0 : 0.0);
        for (size_t i = 0; i < m_barPlan.items.size() && i < m_barIcons.size(); ++i) {
            const IslandBarItem &item = m_barPlan.items[i];
            if (!item.activity)
                continue;
            if (item.role == IslandBarRole::Media) {
                if (m_barPlan.compactMedia) {
                    // Dense mode: the 26 px progress play-ring, tinted with
                    // the mockup's media blue and always drawn.
                    const ui::Color mediaInk = ui::Color::rgb(0x3584E4u);
                    paintProgressRing(painter, m_barIcons[i], item.activity->progress, theme,
                                      barFade, &mediaInk);
                } else if (!artReady) {
                    paintPlayRing(painter, m_barIcons[i], theme, ringPhaseDegrees, mediaEnergy, barFade);
                }
            } else if (i < m_barRings.size() && m_barRings[i].width > 0) {
                ui::Color semantic;
                const ui::Color *semanticPtr = islandTaskSemantic(item, semantic);
                paintProgressRing(painter, m_barRings[i], item.activity->progress, theme, barFade,
                                  semanticPtr);
                const ui::Color ink = semanticPtr ? withAlpha(*semanticPtr, barFade)
                                                  : withAlpha(theme.textPrimary, barFade);
                if (item.role == IslandBarRole::Download)
                    paintDownloadIcon(painter, m_barRings[i], ink);
                else
                    paintCopyIcon(painter, m_barRings[i], ink);
            }
        }
        if (m_barWaveRect.width > 0)
            paintWaveform(painter, m_barWaveRect, theme, m_visualizerPhase, mediaEnergy, barFade);
        if (m_barPlan.overflowCount > 0 && m_barOverflowRect.width > 0) {
            const ui::RectF ringRect{
                    m_barOverflowRect.x + kBarChipPadH,
                    m_barOverflowRect.y
                            + (m_barOverflowRect.height - IslandMetrics::kBarRingSize) / 2.0,
                    IslandMetrics::kBarRingSize, IslandMetrics::kBarRingSize};
            paintProgressRing(painter, ringRect, m_barPlan.overflowProgress, theme, barFade * 0.9);        }
    }

    // The idle hub's furniture: a hairline down each column seam, the today
    // cell's 26 px gradient disc, a vector-bell fallback for notification cards
    // without an icon, and the battery glyph beside the status row. All fade in
    // with the morph, so none sits on the collapsed bar.
    if (m_expansion == IslandExpansion::IdleHub && m_morphProgress > 0.5) {
        const double hubFade = (m_morphProgress - 0.5) * 2.0;
        // The same content-driven column widths the layout uses, so the seams
        // fall exactly between the columns.
        double col1W, col2W, col3W;
        m_idleHub.columnWidths(col1W, col2W, col3W);
        const double seamY = IslandMetrics::kContentPaddingV;
        const double seamH = bounds.height - 2 * IslandMetrics::kContentPaddingV;
        const double seam1 = IslandMetrics::kContentPaddingH + col1W + IslandMetrics::kIdleHubColGap / 2.0;
        const double seam2 = seam1 + IslandMetrics::kIdleHubColGap + col2W;
        for (double seamX : {seam1, seam2}) {
            painter.fillRoundedRect(ui::RectF{seamX - 0.5, seamY, 1, seamH}, 0.5,
                                    islandSurfaceInk(0.08 * hubFade));
        }

        // Today: a 26 px accent disc behind the bold date.
        if (m_idleHub.todayCell() >= 0 && m_idleHub.todayCell() < 42) {
            const ui::RectF cell = m_idleHub.dateCell(m_idleHub.todayCell())->geometry();
            const double d = 26;
            const ui::RectF disc{cell.x + (cell.width - d) / 2.0, cell.y + (cell.height - d) / 2.0, d, d};
            painter.fillRoundedRect(disc, d / 2.0, islandAccent().withAlpha(hubFade));
        }

        // The notification fallback: where a card's app icon did not resolve, a
        // 28 px rounded square with a crisp vector bell stands in, so the left
        // edge is never a blank gap.
        for (size_t i = 0; i < m_idleHub.notifRowCount(); ++i) {
            if (!m_idleHub.notifRow(i)->isVisible() || !m_idleHub.notifIcon(i)->source().empty())
                continue;
            const ui::RectF r = m_idleHub.notifRow(i)->geometry();
            const double side = 28;
            const ui::RectF box{r.x + 10, r.y + (r.height - side) / 2.0, side, side};
            painter.drawRoundedRect(box, ui::RoundedShape{8, 0, ui::Corners::Circular},
                                    islandSurfaceInk(0.08 * hubFade), 1,
                                    islandSurfaceInk(0.10 * hubFade));
            // A small bell centred in the box.
            const double bcx = box.x + side / 2.0;
            const double bcy = box.y + side / 2.0;
            ui::Path bell;
            bell.moveTo(bcx - 5, bcy + 3);
            bell.cubicTo(bcx - 5, bcy - 1, bcx - 5, bcy - 6, bcx, bcy - 6);
            bell.cubicTo(bcx + 5, bcy - 6, bcx + 5, bcy - 1, bcx + 5, bcy + 3);
            bell.lineTo(bcx - 5, bcy + 3);
            bell.close();
            painter.fillPath(bell, islandMutedText().withAlpha(hubFade));
            painter.fillEllipse(ui::RectF{bcx - 1.5, bcy + 3.5, 3, 3},
                                islandMutedText().withAlpha(hubFade));
        }

        // The battery: an 18x10 rounded outline with a terminal nub, a dynamic
        // fill bar and a tiny lightning bolt while charging — 8 px left of the
        // status label.
        if (m_idleHub.batteryLabel()->isVisible()) {
            const ui::RectF label = m_idleHub.batteryLabel()->geometry();
            const ui::RectF bat{label.x - 8 - 18, label.y + (label.height - 10) / 2.0, 18, 10};
            const ui::Color batInk = islandMutedText().withAlpha(hubFade);
            ui::Path outline;
            outline.addRoundedRect(bat, 2.5, 2.5);
            painter.fillPath(outline.stroked(1.2, ui::LineCap::Round, ui::LineJoin::Round), batInk);
            // The terminal nub.
            painter.fillRect(ui::RectF{bat.x + bat.width, bat.y + 3, 1.5, 4}, batInk);
            // The dynamic fill bar: green when healthy, amber when low.
            const double fillW = (bat.width - 3) * std::clamp(m_idleHub.data().batteryPercent / 100.0, 0.0, 1.0);
            const ui::Color fillInk = ui::Color::rgb(m_idleHub.data().batteryPercent <= 20 ? 0xF59E0Bu : 0x4ADE80u)
                                          .withAlpha(hubFade);
            painter.fillRoundedRect(ui::RectF{bat.x + 1.5, bat.y + 1.5, fillW, bat.height - 3}, 1, fillInk);
            // A tiny lightning bolt while charging.
            if (m_idleHub.data().charging) {
                const double cx = bat.x + bat.width / 2.0;
                const double cy = bat.y + bat.height / 2.0;
                ui::Path bolt;
                bolt.moveTo(cx + 1, cy - 3.5);
                bolt.lineTo(cx - 1.5, cy + 0.5);
                bolt.lineTo(cx, cy + 0.5);
                bolt.lineTo(cx - 1, cy + 3.5);
                bolt.lineTo(cx + 1.5, cy - 0.5);
                bolt.lineTo(cx, cy - 0.5);
                bolt.close();
                painter.fillPath(bolt, islandShellFill().withAlpha(hubFade));
            }
        }
    }

    // The collapsed bar's privacy micro-dot, drawn behind its views; it fades
    // out as the expanded card fades in.
    if (barFade > 0.05) {
        if (m_slots.privacy && m_privacyRect.width > 0)
            paintPrivacyIcons(painter, *m_slots.privacy, m_privacyRect, kPrivacyIconSize, barFade);
        // The idle pill's notification furniture (State 01): the bell with its
        // compact glowing unread badge, or the crescent moon while Do Not
        // Disturb is on. It sits just past the clock's title.
        if (m_slots.primary && m_slots.primary->id == "clock") {
            const ui::RectF title = m_titleClip->geometry();
            const double side = 13;
            const double bx = title.x + title.width + 7;
            const double by = (bounds.height - side) / 2.0;
            if (m_dndActive) {
                // The crescent moon: a disc with an offset disc cut out.
                ui::Path moon;
                moon.setFillRule(ui::Path::FillRule::EvenOdd);
                moon.addEllipse(ui::RectF{bx, by, side, side});
                moon.addEllipse(ui::RectF{bx + side * 0.35, by - side * 0.25, side, side});
                painter.fillPath(moon, islandText().withAlpha(0.92 * barFade));
            } else {
                // Muted ink when idle; the accent badge is reserved for unread.
                const ui::Color bellInk = m_unreadCount > 0
                        ? islandText().withAlpha(0.9 * barFade)
                        : islandMutedText().withAlpha(0.9 * barFade);
                paintBellIcon(painter, {bx, by, side, side}, bellInk);
                if (m_unreadCount > 0) {
                    // One clean badge: a 14 px warm-amber disc with a 1.5 px
                    // dark cutout ring at the bell's top-right. The crisp count
                    // label (positioned in layout) sits over it; the badge is
                    // hidden entirely when the count is zero.
                    const ui::RectF badge{bx + side - 3, by - 5, 14, 14};
                    painter.drawRoundedRect(badge, ui::RoundedShape{7, 0, ui::Corners::Circular},
                                            ui::Color::rgb(0xF59E0Bu).withAlpha(barFade), 1.5,
                                            islandShellFill().withAlpha(barFade));
                }
            }
        }
    }

    // The media card's compact active-task rows (download / file-copy): a
    // subtle hairline divider, then each row's ring + crisp vector icon and
    // thin progress bar.
    if (mediaCard && m_morphProgress > 0.05 && !m_expandedTaskItems.empty()) {
        const IslandTheme theme = islandTheme();
        painter.save();
        painter.multiplyOpacity(m_morphProgress);
        painter.fillRect(m_expandedTaskDivider, islandSurfaceInk(0.10));
        for (size_t i = 0; i < m_expandedTaskItems.size() && i < m_expandedTaskRings.size(); ++i) {
            const IslandBarItem &item = m_expandedTaskItems[i];
            if (!item.activity)
                continue;
            const ui::RectF ringRect = m_expandedTaskRings[i];
            paintProgressRing(painter, ringRect, item.activity->progress, theme, 1.0);
            ui::Color semantic;
            const bool hasSemantic = islandTaskSemantic(item, semantic) != nullptr;
            const ui::Color ink = hasSemantic ? semantic : theme.textPrimary;
            if (item.role == IslandBarRole::Download)
                paintDownloadIcon(painter, ringRect, ink);
            else
                paintCopyIcon(painter, ringRect, ink);
            if (i < m_expandedTaskBars.size() && m_expandedTaskBars[i].width > 0) {
                const ui::RectF bar = m_expandedTaskBars[i];
                painter.fillRoundedRect(bar, bar.height / 2.0, islandSurfaceInk(0.16));
                const double fill = std::clamp(item.activity->progress / 100.0, 0.0, 1.0);
                if (fill > 0) {
                    painter.fillRoundedRect({bar.x, bar.y, bar.width * fill, bar.height},
                                             bar.height / 2.0, hasSemantic ? semantic : islandAccent());
                }
            }
        }
        painter.restore();
    }

    // The icon fallback: for media, a prominent cyan -> violet gradient
    // placeholder is always painted — the ImageView paints the cover art over
    // it when there is one, and it shows through when the art is absent or has
    // not loaded. The other activities get a tinted circle. The idle clock has
    // no art and no task indicator, so its orphaned icon layer is skipped
    // entirely — no stray disc on the pill or behind the hub.
    const bool idleClock = m_activity.id == "clock";
    const ui::Color icon = m_activity.accent ? ui::Color::rgb(*m_activity.accent) : ui::accent::blue;
    if (m_iconRect.width > 0 && !idleClock && m_morphProgress > 0.05) {
        if (m_activity.levelHud) {
            // The level HUD's icon: the shell's own SVG, white over the dark
            // glass, centred in the icon box.
            if (!m_activity.icon.empty()) {
                const double side = std::min(m_iconRect.width, m_iconRect.height) * 0.6;
                const ui::RectF iconRect{m_iconRect.x + (m_iconRect.width - side) / 2.0,
                                          m_iconRect.y + (m_iconRect.height - side) / 2.0,
                                          side, side};
                painter.drawSvg(m_activity.icon, iconRect, islandText());
            }
        } else if (m_activity.id.rfind("privacy", 0) == 0) {
            // The privacy card: the active sensors' icons over a subtle disc.
            painter.fillEllipse(m_iconRect, islandSurfaceInk(0.08));
            const bool both = privacyHasSensor(m_activity, "camera")
                            && privacyHasSensor(m_activity, "microphone");
            const double side = std::min(m_iconRect.width, m_iconRect.height) * (both ? 0.42 : 0.56);
            paintPrivacyIcons(painter, m_activity, m_iconRect, side, 1.0);
        } else if (mediaCard) {
            // The media art fallback while the cover is absent or still
            // loading: a rounded glass tile carrying a music-note icon. It
            // deliberately carries no play/pause glyph, since the card's
            // primary button already shows that state.
            const ui::RectF tile = m_iconRect;
            painter.save();
            painter.multiplyOpacity(m_morphProgress);
            const ui::Color tileFill = ui::Color::rgb(0x161A28u).withAlpha(0.92);
            painter.fillRoundedRect(tile, 10, tileFill);
            painter.strokeRoundedRect(tile, 10, islandSurfaceInk(0.10), 1);
            const std::string note = panel::artwork("media-cover", islandDark());
            if (!note.empty()) {
                const double side = std::min(tile.width, tile.height) * 0.58;
                const ui::RectF noteRect{tile.x + (tile.width - side) / 2.0,
                                          tile.y + (tile.height - side) / 2.0, side, side};
                painter.drawSvg(note, noteRect, islandAccent());
            }
            painter.restore();
        } else if (m_art->source().empty()) {
            painter.fillEllipse(m_iconRect, icon);
        }
    }

    // The scrubber: the track and its fill, fading in with the morph. The
    // media card's fill is a cyan -> violet gradient; the others a solid accent.
    if (m_activity.kind == IslandActivity::Kind::Progress && m_progressRect.width > 0 && m_morphProgress > 0.05) {
        painter.save();
        painter.multiplyOpacity(m_morphProgress);
        const double r = IslandMetrics::kProgressHeight / 2.0;
        // The track follows the theme's surface ink so it stays visible in
        // both light and dark themes.
        const ui::Color track = islandSurfaceInk(0.18);
        painter.drawRoundedRect(m_progressRect, ui::RoundedShape{r, 0, ui::Corners::Circular}, track);
        const double fill = std::clamp(m_activity.progress / 100.0, 0.0, 1.0);
        const ui::RectF fillRect{m_progressRect.x, m_progressRect.y, m_progressRect.width * fill,
                                 m_progressRect.height};
        if (mediaCard || m_activity.levelHud) {
            const ui::Color accent = islandAccent();
            ui::LinearGradient grad;
            grad.start = {m_progressRect.x, 0};
            grad.end = {m_progressRect.x + m_progressRect.width, 0};
            grad.stops = {{0.0, accent}, {1.0, accent.withAlpha(0.65)}};
            painter.fillRoundedRect(fillRect, r, grad);
        } else {
            painter.drawRoundedRect(fillRect, ui::RoundedShape{r, 0, ui::Corners::Circular}, icon);
        }
        painter.restore();
    }
}

} // namespace bayu::shell
