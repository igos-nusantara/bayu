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
                           && m_expansion == IslandExpansion::Card;
    const bool transferCard = islandIsTransferActivity(m_activity)
                              && m_expansion != IslandExpansion::Drawer
                              && m_expansion != IslandExpansion::IdleHub;
    const bool osdHud = m_activity.levelHud && islandLevelHudIsOsd(m_activity)
                        && m_expansion == IslandExpansion::Card;
    const ui::Path shell = buildDockedIslandPath(bounds.width, bounds.height, IslandMetrics::kDockPanelHeight,
                                                 m_drawn.radius, IslandMetrics::kExpandedShoulderRadius);
    // No drop shadow: the docked card is flush with the top panel, and a
    // rounded-rect shadow bloomed outside the top corners and below the
    // silhouette as a muddy halo. The translucent glass tint, backdrop blur
    // and luminous border define the card on their own.
    painter.fillPath(shell, osdHud ? ui::Color::rgb(0x111319u).withAlpha(0.95)
                                   : islandShellFill());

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
            if (item.role == IslandBarRole::Recording) {
                // The live recording dot: 7 px coral, no progress ring.
                painter.fillEllipse(m_barIcons[i],
                                    withAlpha(ui::Color::rgb(kRecordingColor), barFade));
            } else if (item.role == IslandBarRole::Media) {
                if (m_barPlan.compactMedia) {
                    // Dense mode: the 26 px progress play-ring with the 12 px
                    // play/pause glyph at its centre, media blue.
                    const ui::Color mediaInk = ui::Color::rgb(0x3584E4u);
                    paintProgressRing(painter, m_barIcons[i], item.activity->progress, theme,
                                      barFade, &mediaInk);
                    const ui::RectF ringRect = m_barIcons[i];
                    const double cx = ringRect.x + ringRect.width / 2.0;
                    const double cy = ringRect.y + ringRect.height / 2.0;
                    const ui::Color glyph = withAlpha(theme.textPrimary, barFade);
                    if (item.activity->wantsFrames) {
                        // Pause: two 2.4 px bars.
                        painter.fillRoundedRect({cx - 3.4, cy - 5.0, 2.6, 10.0}, 1.2, glyph);
                        painter.fillRoundedRect({cx + 0.8, cy - 5.0, 2.6, 10.0}, 1.2, glyph);
                    } else {
                        ui::Path play;
                        play.moveTo(cx - 2.6, cy - 5.0);
                        play.lineTo(cx + 4.6, cy);
                        play.lineTo(cx - 2.6, cy + 5.0);
                        play.close();
                        painter.fillPath(play, glyph);
                    }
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
                paintTaskIcon(painter, item, m_barRings[i], ink);
            }
        }
        if (m_barWaveRect.width > 0)
            paintWaveform(painter, m_barWaveRect, theme, m_visualizerPhase, mediaEnergy, barFade);
        if (m_barDividerRect.width > 0)
            painter.fillRect(m_barDividerRect, islandSurfaceInk(0.12 * barFade));
        // The +N pill: the same subtle chip surface as the task chips, with
        // only its bold count text (no progress ring).
        if (m_barOverflowRect.width > 0) {
            painter.drawRoundedRect(m_barOverflowRect,
                                    ui::RoundedShape{theme.chipRadius, 0, ui::Corners::Circular},
                                    withAlpha(chipFill, barFade), 1,
                                    withAlpha(theme.hairline, barFade));
        }
        // The Hub Grid pill: a 24 px glass button carrying the 2x2 grid.
        if (m_hubGridRect.width > 0) {
            painter.drawRoundedRect(m_hubGridRect, ui::RoundedShape{kHubGridSize / 2.0, 0, ui::Corners::Circular},
                                    ui::Color::rgb(0xFFFFFFu).withAlpha((hoveredNow ? 0.14 : 0.08) * barFade),
                                    1, islandSurfaceInk(0.10 * barFade));
            paintGridIcon(painter, m_hubGridRect,
                          withAlpha(theme.textSecondary, 0.9 * barFade));
        }
    }

    // The idle hub's furniture (State 02 v3): top-bar hairline, segmented-tab
    // capsule, battery pill, bento card surfaces, scrubbed media track, live
    // task progress, calendar cards, dynamic today disc and the notification
    // bell fallback. All fade in with the morph.
    if (m_expansion == IslandExpansion::IdleHub && m_morphProgress > 0.5) {
        const double hubFade = (m_morphProgress - 0.5) * 2.0;
        const double pad = 16;
        const double topH = m_idleHub.topBarHeight();

        // Top-bar bottom hairline.
        painter.fillRect(ui::RectF{pad, topH - 1, std::max(0.0, bounds.width - 2 * pad), 1},
                         islandSurfaceInk(0.08 * hubFade));

        // Segmented-tab capsule behind the three tab pills.
        if (!m_idleHub.tabRects().empty()) {
            double x0 = m_idleHub.tabRects().front().x;
            double y0 = m_idleHub.tabRects().front().y;
            double x1 = x0 + m_idleHub.tabRects().front().width;
            double y1 = y0 + m_idleHub.tabRects().front().height;
            for (const ui::RectF &r : m_idleHub.tabRects()) {
                x0 = std::min(x0, r.x);
                y0 = std::min(y0, r.y);
                x1 = std::max(x1, r.x + r.width);
                y1 = std::max(y1, r.y + r.height);
            }
            const ui::RectF capsule{x0 - 3, y0 - 3, x1 - x0 + 6, y1 - y0 + 6};
            painter.drawRoundedRect(capsule, ui::RoundedShape{capsule.height / 2.0, 0, ui::Corners::Circular},
                                    islandSurfaceInk(0.055 * hubFade), 1, islandSurfaceInk(0.07 * hubFade));
        }

        // Battery pill: rounded container + 16x9 glyph with nub and fill.
        if (m_idleHub.quickRects().size() >= 5) {
            const ui::RectF pill = m_idleHub.quickRects()[4];
            painter.drawRoundedRect(pill, ui::RoundedShape{pill.height / 2.0, 0, ui::Corners::Circular},
                                    islandSurfaceInk(0.05 * hubFade), 1, islandSurfaceInk(0.08 * hubFade));
            const ui::RectF bat{pill.x + 8, pill.y + (pill.height - 10) / 2.0, 16, 10};
            const ui::Color batInk = islandMutedText().withAlpha(hubFade);
            ui::Path outline;
            outline.addRoundedRect(bat, 2.5, 2.5);
            painter.fillPath(outline.stroked(1.2, ui::LineCap::Round, ui::LineJoin::Round), batInk);
            painter.fillRect(ui::RectF{bat.x + bat.width + 0.5, bat.y + 3, 1.5, 4}, batInk);
            const double fillW = (bat.width - 3) * std::clamp(m_idleHub.data().batteryPercent / 100.0, 0.0, 1.0);
            const ui::Color fillInk = ui::Color::rgb(m_idleHub.data().batteryPercent <= 20 ? 0xF59E0Bu : 0x4ADE80u)
                                          .withAlpha(hubFade);
            painter.fillRoundedRect(ui::RectF{bat.x + 1.5, bat.y + 1.5, fillW, bat.height - 3}, 1, fillInk);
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

        // The notifications header's unread count, in an accent-tinted pill.
        const ui::RectF unread = m_idleHub.notifBadgeRect();
        if (unread.width > 0)
            painter.fillRoundedRect(unread, unread.height / 2.0,
                                    islandAccent().withAlpha(0.18 * hubFade));

        // Now Playing bento card.
        const ui::RectF np = m_idleHub.nowPlayingRect();
        if (np.width > 0) {
            painter.drawRoundedRect(np, ui::RoundedShape{13, 0, ui::Corners::Circular},
                                    islandSurfaceInk(0.048 * hubFade), 1, islandSurfaceInk(0.07 * hubFade));
            const ui::RectF art = m_idleHub.mediaArtRect();
            if (art.width > 0 && m_idleHub.mediaArt() && !m_idleHub.mediaArt()->source().empty()) {
                painter.drawRoundedRect(art, ui::RoundedShape{10, 0, ui::Corners::Circular},
                                        islandSurfaceInk(0.08 * hubFade), 1, islandSurfaceInk(0.12 * hubFade));
            } else if (art.width > 0) {
                // Fallback cover: tuned gradient tile with a music-note glyph.
                painter.drawRoundedRect(art, ui::RoundedShape{10, 0, ui::Corners::Circular},
                                        islandSurfaceInk(0.10 * hubFade), 1, islandSurfaceInk(0.12 * hubFade));
                const double cx = art.x + art.width / 2.0;
                const double cy = art.y + art.height / 2.0;
                const ui::Color ink = islandText().withAlpha(0.75 * hubFade);
                painter.fillEllipse(ui::RectF{cx - 9, cy + 3, 6, 4.5}, ink);
                painter.fillEllipse(ui::RectF{cx + 2, cy, 6, 4.5}, ink);
                painter.fillRect(ui::RectF{cx - 4, cy - 9, 1.8, 13}, ink);
                painter.fillRect(ui::RectF{cx + 7, cy - 12, 1.8, 13}, ink);
                painter.fillRect(ui::RectF{cx - 4, cy - 9, 12.8, 2.4}, ink);
            }
            // The 20x13 equalizer: four 3 px bars over the card's top right,
            // the spec's blue gradient from the top of each bar down.
            const ui::RectF eq = m_idleHub.mediaEqRect();
            if (eq.width > 0) {
                static constexpr double kEqBars[4] = {5, 12, 7, 10};
                ui::LinearGradient eqGradient;
                eqGradient.start = {0, eq.y};
                eqGradient.end = {0, eq.y + eq.height};
                eqGradient.stops = {{0.0, ui::Color::rgb(0x60A5FAu).withAlpha(hubFade)},
                                    {1.0, ui::Color::rgb(0x3584E4u).withAlpha(hubFade)}};
                for (int bar = 0; bar < 4; ++bar) {
                    const double h = kEqBars[bar];
                    painter.fillRoundedRect(ui::RectF{eq.x + bar * 5, eq.y + eq.height - h, 3, h}, 1.5,
                                            eqGradient);
                }
            }
            // The scrubber rail and its accent fill.
            const ui::RectF track = m_idleHub.scrubberRect();
            if (track.width > 0) {
                const double frac = m_idleHub.data().mediaLength > 0
                        ? std::clamp(m_idleHub.data().mediaPosition / m_idleHub.data().mediaLength, 0.0, 1.0)
                        : 0.0;
                painter.fillRoundedRect(track, track.height / 2.0, islandSurfaceInk(0.15 * hubFade));
                painter.fillRoundedRect(ui::RectF{track.x, track.y, track.width * frac, track.height},
                                        track.height / 2.0, islandAccent().withAlpha(hubFade));
                painter.fillEllipse(ui::RectF{track.x + track.width * frac - 3.5,
                                              track.y + track.height / 2.0 - 3.5, 7, 7},
                                    islandText().withAlpha(0.95 * hubFade));
            }
            // Empty-state glyph: a muted rounded square with a music note.
            const ui::RectF emptyIcon = m_idleHub.mediaEmptyIconRect();
            if (emptyIcon.width > 0) {
                painter.drawRoundedRect(emptyIcon, ui::RoundedShape{10, 0, ui::Corners::Circular},
                                        islandSurfaceInk(0.08 * hubFade), 1, islandSurfaceInk(0.10 * hubFade));
                const double cx = emptyIcon.x + emptyIcon.width / 2.0;
                const double cy = emptyIcon.y + emptyIcon.height / 2.0;
                const ui::Color ink = islandMutedText().withAlpha(hubFade);
                painter.fillEllipse(ui::RectF{cx - 7, cy + 3, 5, 3.8}, ink);
                painter.fillEllipse(ui::RectF{cx + 2, cy + 0.5, 5, 3.8}, ink);
                painter.fillRect(ui::RectF{cx - 3, cy - 7, 1.5, 11}, ink);
                painter.fillRect(ui::RectF{cx + 6, cy - 9.5, 1.5, 11}, ink);
                painter.fillRect(ui::RectF{cx - 3, cy - 7, 10.5, 2}, ink);
            }
        }

        // Live-task rows: a 34 px surface with the type's semantic glyph at the
        // left — a coral dot for a recording, the progress ring with its
        // operation glyph otherwise — and the content centred in the row.
        const auto &taskRects = m_idleHub.liveTaskRects();
        for (size_t i = 0; i < taskRects.size() && i < m_idleHub.data().liveTasks.size(); ++i) {
            const ui::RectF r = taskRects[i];
            const IslandHubLiveTask &task = m_idleHub.data().liveTasks[i];
            painter.drawRoundedRect(r, ui::RoundedShape{10, 0, ui::Corners::Circular},
                                    islandSurfaceInk(0.048 * hubFade), 1, islandSurfaceInk(0.07 * hubFade));
            const ui::Color accent = ui::Color::rgb(islandLiveTaskAccent(task));
            const double glyphSide = 16;
            const ui::RectF glyph{r.x + 10, r.y + (r.height - glyphSide) / 2.0, glyphSide, glyphSide};
            if (task.recording) {
                const double dot = 7;
                painter.fillEllipse(ui::RectF{glyph.x + (glyphSide - dot) / 2.0,
                                              glyph.y + (glyphSide - dot) / 2.0, dot, dot},
                                    accent.withAlpha(hubFade));
            } else {
                paintProgressRing(painter, glyph, task.progress, islandTheme(), hubFade, &accent);
                // The operation's glyph inside the ring, as the collapsed bar
                // draws it: a down arrow for a download, copy frames otherwise.
                const ui::Color ink = accent.withAlpha(hubFade);
                if (task.id.find("download") != std::string::npos)
                    paintDownloadIcon(painter, glyph, ink);
                else
                    paintCopyIcon(painter, glyph, ink);
            }
        }

        // Calendar bento card (mini or roomy), the Kalender tab's agenda and
        // focus-timer cards, and the mini calendar's footer button.
        const ui::RectF cal = m_idleHub.calendarCardRect();
        if (cal.width > 0) {
            painter.drawRoundedRect(cal, ui::RoundedShape{13, 0, ui::Corners::Circular},
                                    islandSurfaceInk(0.048 * hubFade), 1, islandSurfaceInk(0.07 * hubFade));
        }
        const ui::RectF agenda = m_idleHub.agendaCardRect();
        if (agenda.width > 0) {
            painter.drawRoundedRect(agenda, ui::RoundedShape{13, 0, ui::Corners::Circular},
                                    islandSurfaceInk(0.048 * hubFade), 1, islandSurfaceInk(0.07 * hubFade));
        }
        const ui::RectF focusTimer = m_idleHub.focusTimerCardRect();
        if (focusTimer.width > 0) {
            painter.drawRoundedRect(focusTimer, ui::RoundedShape{13, 0, ui::Corners::Circular},
                                    islandSurfaceInk(0.048 * hubFade), 1, islandSurfaceInk(0.07 * hubFade));
        }
        const ui::RectF focusBtn = m_idleHub.focusButtonRect();
        if (focusBtn.width > 0) {
            painter.drawRoundedRect(focusBtn, ui::RoundedShape{8, 0, ui::Corners::Circular},
                                    ui::Color::rgb(0xFFFFFFu).withAlpha(0.05 * hubFade), 1,
                                    ui::Color::rgb(0xFFFFFFu).withAlpha(0.06 * hubFade));
        }
        const auto &agendaRows = m_idleHub.agendaRowRects();
        for (size_t i = 0; i < agendaRows.size() && i < m_idleHub.data().agendaItems.size(); ++i) {
            const ui::RectF &row = agendaRows[i];
            if (row.width <= 0)
                continue;
            const bool primary = i == 0;
            painter.drawRoundedRect(row, ui::RoundedShape{8, 0, ui::Corners::Circular},
                                    primary ? ui::Color::rgb(0x3B82F6u).withAlpha(0.12 * hubFade)
                                            : ui::Color::rgb(0xFFFFFFu).withAlpha(0.04 * hubFade));
            painter.fillRoundedRect(ui::RectF{row.x, row.y, 2, row.height}, 1,
                                    ui::Color::rgb(primary ? 0x3B82F6u : 0x4ADE80u).withAlpha(hubFade));
        }

        // Today: accent disc sized to the calendar cell.
        if (m_idleHub.todayCell() >= 0 && m_idleHub.todayCell() < 42) {
            const ui::RectF cell = m_idleHub.dateCell(m_idleHub.todayCell())->geometry();
            const double d = std::clamp(std::min(cell.width - 2, cell.height - 2), 16.0, 22.0);
            const ui::RectF disc{cell.x + (cell.width - d) / 2.0, cell.y + (cell.height - d) / 2.0, d, d};
            painter.fillRoundedRect(disc, d / 2.0, islandAccent().withAlpha(hubFade));
        }
        // Selected day (full Kalender tab): accent wash with a soft blue ring.
        const int selectedCell = m_idleHub.selectedCell();
        if (selectedCell >= 0 && selectedCell < 42 && selectedCell != m_idleHub.todayCell()) {
            const ui::RectF cell = m_idleHub.dateCell(selectedCell)->geometry();
            const double d = std::clamp(std::min(cell.width - 2, cell.height - 2), 16.0, 22.0);
            const ui::RectF disc{cell.x + (cell.width - d) / 2.0, cell.y + (cell.height - d) / 2.0, d, d};
            painter.drawRoundedRect(disc, ui::RoundedShape{d / 2.0, 0, ui::Corners::Circular},
                                    ui::Color::rgb(0x3B82F6u).withAlpha(0.20 * hubFade), 1,
                                    ui::Color::rgb(0x60A5FAu).withAlpha(0.75 * hubFade));
        }

        // Notification bell fallback for head rows whose icon did not resolve.
        for (size_t i = 0; i < m_idleHub.notifRowCount(); ++i) {
            if (!m_idleHub.notifRow(i)->isVisible() || !m_idleHub.notifRowShowsIcon(i)
                || !m_idleHub.notifIcon(i)->source().empty())
                continue;
            const ui::RectF r = m_idleHub.notifRow(i)->geometry();
            const double side = 24;
            const ui::RectF box{r.x + 8, r.y + (r.height - side) / 2.0, side, side};
            painter.drawRoundedRect(box, ui::RoundedShape{7, 0, ui::Corners::Circular},
                                    islandSurfaceInk(0.08 * hubFade), 1,
                                    islandSurfaceInk(0.10 * hubFade));
            const double bcx = box.x + side / 2.0;
            const double bcy = box.y + side / 2.0;
            ui::Path bell;
            bell.moveTo(bcx - 4.5, bcy + 2.5);
            bell.cubicTo(bcx - 4.5, bcy - 1, bcx - 4.5, bcy - 5, bcx, bcy - 5);
            bell.cubicTo(bcx + 4.5, bcy - 5, bcx + 4.5, bcy - 1, bcx + 4.5, bcy + 2.5);
            bell.lineTo(bcx - 4.5, bcy + 2.5);
            bell.close();
            painter.fillPath(bell, islandMutedText().withAlpha(hubFade));
            painter.fillEllipse(ui::RectF{bcx - 1.5, bcy + 3, 3, 3},
                                islandMutedText().withAlpha(hubFade));
        }
    }

    // The Overflow Drawer's rows surface/dots (the 20 px close buttons paint
    // themselves as child views).
    if (m_expansion == IslandExpansion::Drawer && m_morphProgress > 0.05) {
        painter.save();
        painter.multiplyOpacity(m_morphProgress);
        for (size_t i = 0; i < m_drawerRowRects.size(); ++i) {
            const ui::RectF &row = m_drawerRowRects[i];
            painter.drawRoundedRect(row, ui::RoundedShape{kDrawerRowRadius, 0, ui::Corners::Circular},
                                    islandSurfaceInk(0.048), 1, islandSurfaceInk(0.07));
            if (i < m_drawerRowColors.size()) {
                const ui::RectF dot{row.x + kDrawerRowPadH,
                                    row.y + (row.height - kDrawerDotSize) / 2.0,
                                    kDrawerDotSize, kDrawerDotSize};
                painter.fillEllipse(dot, m_drawerRowColors[i]);
            }
        }
        painter.restore();
    }

    // The purpose-built privacy card: one elevated rounded row per active
    // sensor with its semantic vector icon and status pill behind the labels.
    const bool privacyCard = m_activity.id.rfind("privacy", 0) == 0
                             && m_expansion != IslandExpansion::Drawer
                             && m_expansion != IslandExpansion::IdleHub;
    if (privacyCard && m_morphProgress > 0.05) {
        painter.save();
        painter.multiplyOpacity(m_morphProgress);
        for (int sensor = 0; sensor < 2 && sensor < int(m_privacyRowRects.size()); ++sensor) {
            const ui::RectF &row = m_privacyRowRects[sensor];
            if (row.width <= 0)
                continue;
            const ui::Color color = islandPrivacySensorColor(sensor == 0);
            painter.drawRoundedRect(row, ui::RoundedShape{10, 0, ui::Corners::Circular},
                                    islandSurfaceInk(0.048), 1, islandSurfaceInk(0.07));
            const ui::RectF iconRect{row.x + 10,
                                     row.y + (row.height - kPrivacyCardIcon) / 2.0,
                                     kPrivacyCardIcon, kPrivacyCardIcon};
            const std::string svg = panel::artwork(sensor == 0 ? "camera" : "microphone", islandDark());
            if (!svg.empty()) {
                painter.drawSvg(svg, iconRect, color);
            } else if (sensor == 0) {
                // Camera fallback: body outline with a lens disc.
                ui::Path body;
                body.addRoundedRect({iconRect.x + 0.5, iconRect.y + 3, iconRect.width - 1,
                                     iconRect.height - 6}, 2, 2);
                painter.fillPath(body.stroked(1.5, ui::LineCap::Round, ui::LineJoin::Round), color);
                const double cx = iconRect.x + iconRect.width / 2.0;
                const double cy = iconRect.y + iconRect.height / 2.0;
                painter.fillEllipse({cx - 2, cy - 2, 4, 4}, color);
            } else {
                // Microphone fallback: capsule, arc and stand stem.
                const double cx = iconRect.x + iconRect.width / 2.0;
                painter.fillRoundedRect({cx - 2.5, iconRect.y + 1, 5, 8}, 2.5, color);
                ui::Path stand;
                stand.moveTo(cx - 4.5, iconRect.y + 6.5);
                stand.cubicTo(cx - 4.5, iconRect.y + 11, cx + 4.5, iconRect.y + 11,
                              cx + 4.5, iconRect.y + 6.5);
                stand.moveTo(cx, iconRect.y + 10);
                stand.lineTo(cx, iconRect.y + 13);
                painter.fillPath(stand.stroked(1.5, ui::LineCap::Round, ui::LineJoin::Round), color);
            }
            const ui::RectF status = sensor < int(m_privacyStatuses.size())
                    ? m_privacyStatuses[sensor]->geometry() : ui::RectF{};
            if (status.width > 0)
                painter.fillRoundedRect(status, status.height / 2.0, color.withAlpha(0.15));
        }
        painter.restore();
    }

    // The recording card's 24x13 equalizer: four 3 px tokRecording bars, 2 px
    // apart, bottom-aligned (heights 5/12/7/10).
    if (m_activity.id == "recording" && m_expansion != IslandExpansion::Drawer
        && m_expansion != IslandExpansion::IdleHub
        && m_morphProgress > 0.05 && m_recordingEqRect.width > 0) {
        painter.save();
        painter.multiplyOpacity(m_morphProgress);
        static constexpr double kBars[4] = {5, 12, 7, 10};
        const ui::Color record = ui::Color::rgb(kRecordingColor);
        for (int bar = 0; bar < 4; ++bar) {
            const double h = kBars[bar];
            painter.fillRoundedRect(ui::RectF{m_recordingEqRect.x + bar * 5.0,
                                              m_recordingEqRect.y + m_recordingEqRect.height - h,
                                              3, h},
                                    2.0, record);
        }
        painter.restore();
    }

    // The collapsed bar's privacy micro-bubble, drawn behind its views; it
    // fades out as the expanded card fades in.
    if (barFade > 0.05) {
        if (m_slots.privacy && m_privacyRect.width > 0)
            paintPrivacyBubble(painter, *m_slots.privacy, m_privacyRect, barFade);
        // The idle pill's right indicator (State 01): the DND crescent moon,
        // or the amber unread pill. With neither the clock stays bare — no
        // muted bell is drawn at zero unread.
        if (m_slots.primary && m_slots.primary->id == "clock") {
            const ui::RectF title = m_titleClip->geometry();
            const double side = 13;
            const double bx = title.x + title.width + 10;
            const double by = (bounds.height - side) / 2.0;
            if (m_dndActive) {
                // The crescent moon: a 13 px disc minus a same-sized disc
                // cut out to its right on the same baseline, upright, in the
                // DND indigo (tokDnd).
                ui::Path disc;
                disc.addEllipse(ui::RectF{bx, by, side, side});
                ui::Path bite;
                bite.addEllipse(ui::RectF{bx + side * 0.42, by, side, side});
                painter.fillPath(disc.subtracted(bite),
                                 ui::Color::rgb(kDndColor).withAlpha(0.95 * barFade));
            } else if (m_unreadCount > 0 && m_idleHub.badgeLabel()) {
                // The unread pill: a 15 px amber-tinted capsule behind the
                // amber count label laid out in layout().
                const ui::RectF label = m_idleHub.badgeLabel()->geometry();
                const ui::RectF pill{label.x - 6, (bounds.height - 15) / 2.0,
                                     label.width + 12, 15};
                painter.fillRoundedRect(pill, 7.5,
                                        ui::Color::rgb(0xF59E0Bu).withAlpha(0.18 * barFade));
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
        for (size_t i = 0; i < m_expandedTaskItems.size() && i < m_expandedTaskRings.size(); ++i) {
            const IslandBarItem &item = m_expandedTaskItems[i];
            if (!item.activity)
                continue;
            if (i < m_expandedTaskRows.size()) {
                painter.drawRoundedRect(m_expandedTaskRows[i],
                                        ui::RoundedShape{10, 0, ui::Corners::Circular},
                                        islandSurfaceInk(0.048), 1, islandSurfaceInk(0.07));
            }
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

    // The expanded media header's 20x13 equalizer: four 3 px bars in the
    // token's blue gradient, right-aligned before the close/clock controls.
    if (mediaCard && m_morphProgress > 0.05 && m_mediaEqRect.width > 0) {
        painter.save();
        painter.multiplyOpacity(m_morphProgress);
        static constexpr double kEqBars[4] = {5, 12, 7, 10};
        ui::LinearGradient eqGradient;
        eqGradient.start = {0, m_mediaEqRect.y};
        eqGradient.end = {0, m_mediaEqRect.y + m_mediaEqRect.height};
        eqGradient.stops = {{0.0, ui::Color::rgb(0x60A5FAu)},
                            {1.0, ui::Color::rgb(kMediaColor)}};
        for (int bar = 0; bar < 4; ++bar) {
            const double h = kEqBars[bar];
            painter.fillRoundedRect(ui::RectF{m_mediaEqRect.x + bar * 5,
                                              m_mediaEqRect.y + m_mediaEqRect.height - h,
                                              3, h},
                                    1.5, eqGradient);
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
    const bool cardContentShown = m_expansion == IslandExpansion::Card
                                  || m_expansion == IslandExpansion::Compact;
    const ui::Color icon = m_activity.accent ? ui::Color::rgb(*m_activity.accent) : ui::accent::blue;
    if (m_iconRect.width > 0 && !idleClock && cardContentShown && m_morphProgress > 0.05) {
        if (m_activity.levelHud) {
            if (islandLevelHudIsOsd(m_activity)) {
                // The OSD HUD's 14 px mode icon in its semantic accent token:
                // speaker/mute (tokMedia) for volume, sun (tokNight) for
                // brightness.
                const bool brightness = islandLevelHudIsBrightness(m_activity);
                const ui::Color accent = ui::Color::rgb(brightness ? kOsdNightColor : kMediaColor);
                paintLevelHudIcon(painter, m_iconRect, brightness,
                                  islandLevelHudMuted(m_activity), accent);
            } else if (!m_activity.icon.empty()) {
                // Other level HUDs keep the shell's own SVG, white over the
                // dark glass, centred in the icon box.
                const double side = std::min(m_iconRect.width, m_iconRect.height) * 0.6;
                const ui::RectF iconRect{m_iconRect.x + (m_iconRect.width - side) / 2.0,
                                          m_iconRect.y + (m_iconRect.height - side) / 2.0,
                                          side, side};
                painter.drawSvg(m_activity.icon, iconRect, islandText());
            }
        } else if (m_activity.id == "recording") {
            // The recording card: a coral-tinted disc carrying the live dot.
            painter.save();
            painter.multiplyOpacity(m_morphProgress);
            const ui::Color record = ui::Color::rgb(kRecordingColor);
            painter.fillEllipse(m_iconRect, record.withAlpha(0.16));
            const double d = std::min(11.0, m_iconRect.width * 0.35);
            painter.fillEllipse({m_iconRect.x + (m_iconRect.width - d) / 2.0,
                                 m_iconRect.y + (m_iconRect.height - d) / 2.0, d, d}, record);
            painter.restore();
        } else if (m_activity.id.rfind("privacy", 0) == 0) {
            // The privacy card: the active sensors' icons over a subtle disc.
            painter.fillEllipse(m_iconRect, islandSurfaceInk(0.08));
            const bool both = privacyHasSensor(m_activity, "camera")
                            && privacyHasSensor(m_activity, "microphone");
            const double side = std::min(m_iconRect.width, m_iconRect.height) * (both ? 0.42 : 0.56);
            paintPrivacyIcons(painter, m_activity, m_iconRect, side, 1.0);
        } else if (transferCard) {
            // Live Activity badge: a 40 px soft semantic wash disc, wrapped by
            // a circular progress ring on active/complete states (no ring on
            // error) with a crisp vector glyph at its centre.
            painter.save();
            painter.multiplyOpacity(m_morphProgress);
            const ui::Color semantic = islandTransferAccent(m_activity);
            const bool failed = islandTransferFailed(m_activity);
            const bool complete = islandTransferComplete(m_activity);
            painter.fillEllipse(m_iconRect, semantic.withAlpha(0.14));
            if (!failed) {
                paintProgressRing(painter, m_iconRect, complete ? 100.0 : m_activity.progress,
                                  islandTheme(), 1.0, &semantic, 2.0);
            }
            const IslandBarRole role = islandBarRoleFor(m_activity);
            const double cx = m_iconRect.x + m_iconRect.width / 2.0;
            const double cy = m_iconRect.y + m_iconRect.height / 2.0;
            if (complete && role == IslandBarRole::Download) {
                ui::Path check;
                check.moveTo(cx - 4.4, cy + 0.2);
                check.lineTo(cx - 1.2, cy + 3.4);
                check.lineTo(cx + 4.6, cy - 3.2);
                painter.strokePath(check, semantic, 2.0, ui::LineCap::Round,
                                   ui::LineJoin::Round);
            } else if (failed
                       && !(role == IslandBarRole::FileTransfer
                            && islandFileOpDeletes(m_activity))) {
                // Warning triangle for a failed non-delete operation.
                ui::Path tri;
                tri.moveTo(cx, cy - 5.0);
                tri.lineTo(cx + 5.2, cy + 4.0);
                tri.lineTo(cx - 5.2, cy + 4.0);
                tri.close();
                painter.strokePath(tri, semantic, 1.8, ui::LineCap::Round,
                                   ui::LineJoin::Round);
                ui::Path mark;
                mark.moveTo(cx, cy - 1.4);
                mark.lineTo(cx, cy + 1.4);
                painter.strokePath(mark, semantic, 1.8, ui::LineCap::Round,
                                   ui::LineJoin::Round);
                painter.fillEllipse(ui::RectF{cx - 1.0, cy + 2.2, 2.0, 2.0}, semantic);
            } else {
                const double glyphScale = role == IslandBarRole::Download ? 1.7 : 1.5;
                paintTaskIcon(painter, IslandBarItem{role, &m_activity}, m_iconRect,
                              semantic, glyphScale);
            }
            painter.restore();
        } else if (mediaCard) {
            // The media art fallback while the cover is absent or still
            // loading: a rounded glass tile carrying a music-note icon. It
            // deliberately carries no play/pause glyph, since the card's
            // primary button already shows that state.
            const ui::RectF tile = m_iconRect;
            painter.save();
            painter.multiplyOpacity(m_morphProgress);
            // The art shadow (0 6px 16px rgba(0,0,0,0.42)) belongs to the
            // spec's artwork box, so the fallback tile casts the same shadow.
            painter.drawShadow(tile, 10, 5, ui::Color::rgb(0x000000u).withAlpha(0.42), {0, 6});
            const ui::Color tileFill = ui::Color::rgb(0x161A28u).withAlpha(0.92);
            painter.fillRoundedRect(tile, 10, tileFill);
            painter.strokeRoundedRect(tile, 10, islandSurfaceInk(0.12), 1);
            const std::string note = panel::artwork("media-cover", islandDark());
            if (!note.empty()) {
                const double side = std::min(tile.width, tile.height) * 0.58;
                const ui::RectF noteRect{tile.x + (tile.width - side) / 2.0,
                                          tile.y + (tile.height - side) / 2.0, side, side};
                painter.drawSvg(note, noteRect, islandAccent());
            } else {
                // Vector fallback when the symbolic asset is missing: a pair
                // of beamed music notes centred in the tile.
                const double cx = tile.x + tile.width / 2.0;
                const double cy = tile.y + tile.height / 2.0;
                const ui::Color ink = islandAccent();
                const double s = std::clamp(tile.width / 52.0, 0.7, 1.3);
                painter.fillEllipse(ui::RectF{cx - 13 * s, cy + 6 * s, 7 * s, 5.2 * s}, ink);
                painter.fillEllipse(ui::RectF{cx + 3 * s, cy + 2 * s, 7 * s, 5.2 * s}, ink);
                painter.fillRect(ui::RectF{cx - 7 * s, cy - 12 * s, 2 * s, 20 * s}, ink);
                painter.fillRect(ui::RectF{cx + 9 * s, cy - 16 * s, 2 * s, 20 * s}, ink);
                painter.fillRect(ui::RectF{cx - 7 * s, cy - 12 * s, 18 * s, 3 * s}, ink);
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
        const double r = m_progressRect.height / 2.0;
        // The track follows the theme's surface ink so it stays visible in
        // both light and dark themes: media uses 0.15, transfer cards a subtle
        // whiteA08, others 0.18.
        const ui::Color track = islandSurfaceInk(mediaCard ? 0.15 : (transferCard ? 0.08 : (m_activity.levelHud ? 0.15 : 0.18)));
        painter.drawRoundedRect(m_progressRect, ui::RoundedShape{r, 0, ui::Corners::Circular}, track);
        const double fill = std::clamp(m_activity.progress / 100.0, 0.0, 1.0);
        const ui::RectF fillRect{m_progressRect.x, m_progressRect.y, m_progressRect.width * fill,
                                 m_progressRect.height};
        if (mediaCard) {
            // single.media scrubber fill: solid tokMedia, 5 px pill track.
            painter.fillRoundedRect(fillRect, r, ui::Color::rgb(kMediaColor));
        } else if (m_activity.levelHud) {
            // osd.hud fill: solid tokMedia for volume, tokNight for brightness.
            const ui::Color accent = islandLevelHudIsOsd(m_activity)
                    ? ui::Color::rgb(islandLevelHudIsBrightness(m_activity) ? kOsdNightColor
                                                                            : kMediaColor)
                    : islandAccent();
            painter.fillRoundedRect(fillRect, r, accent);
        } else {
            painter.drawRoundedRect(fillRect, ui::RoundedShape{r, 0, ui::Corners::Circular},
                                    transferCard ? islandTransferAccent(m_activity)
                                                 : islandActivitySemantic(m_activity));
        }
        painter.restore();
    }
}

} // namespace bayu::shell
