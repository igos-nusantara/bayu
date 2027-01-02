// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/island/island_action_view.h"

#include <utility>

#include "shell/island/island_painters.h"
#include "shell/island/island_style.h"
#include "ui/image_view.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/painter.h"

namespace bayu::shell {

IslandActionView::IslandActionView(std::string label)
{
    // The skip controls show a subtle disc on hover, so track the pointer.
    setTracksHover(true);
    m_label = addChild<ui::Label>();
    m_label->setText(std::move(label));
    m_label->setFontSize(12);
    m_label->setTextAlignment(ui::Label::TextAlignment::Center);
    m_label->setVerticallyCentered(true);
    m_label->setElide(ui::Label::Elide::Right);
    // The pill crossfades with the morph's opacity; a disabled fade would
    // fight it.
    m_label->setFadesWhenDisabled(false);
    m_label->setColor(ui::ColorRecipe(islandText()));
}

void IslandActionView::setLabel(std::string label)
{
    m_label->setText(std::move(label));
    requestLayout();
}

std::string IslandActionView::labelText() const
{
    return m_label->text();
}

void IslandActionView::setFill(uint32_t rgb)
{
    m_fill = rgb;
    m_pillAlpha = 1.0;
    // The pill always sits on the obsidian notch, in both themes: its ink is
    // the island's light-on-obsidian token (the fill itself is now also
    // dark-on-dark, so the contrast rule agrees with it), unless the caller
    // set the spec's own ink.
    m_label->setColor(ui::ColorRecipe(m_pillInk ? ui::Color::rgb(m_pillInk) : islandText()));
    requestPaint();
}

void IslandActionView::setPillSurface(uint32_t rgb, double alpha)
{
    m_fill = rgb;
    m_pillAlpha = std::clamp(alpha, 0.0, 1.0);
    m_label->setWeight(600);
    m_label->setColor(ui::ColorRecipe(m_pillInk ? ui::Color::rgb(m_pillInk) : islandText()));
    requestPaint();
}

void IslandActionView::setPillInk(uint32_t rgb)
{
    m_pillInk = rgb;
    if (m_style == Style::Pill)
        m_label->setColor(ui::ColorRecipe(rgb ? ui::Color::rgb(rgb) : islandText()));
    requestPaint();
}

void IslandActionView::setPillBorder(uint32_t rgb, double alpha)
{
    m_border = rgb;
    m_borderAlpha = std::clamp(alpha, 0.0, 1.0);
    requestPaint();
}

void IslandActionView::setCircular(bool circular, double diameter)
{
    m_circular = circular;
    m_diameter = diameter;
    if (m_style == Style::Toggle && m_toggleIcon != ToggleIcon::None)
        m_label->setVisible(!m_circular);
    requestLayout();
    requestPaint();
}

void IslandActionView::setPillHeight(double height)
{
    m_pillHeight = height;
    requestLayout();
    requestPaint();
}

void IslandActionView::setPillShape(double radius, bool stopIcon)
{
    m_pillRadius = radius;
    m_stopIcon = stopIcon;
    requestLayout();
    requestPaint();
}

void IslandActionView::setLabelFont(double size, int weight)
{
    m_label->setFontSize(size);
    m_label->setWeight(weight);
    requestLayout();
}

void IslandActionView::setCircleSurface(uint32_t rgb, double alpha, double hoverAlpha,
                                        uint32_t hoverRgb)
{
    m_circleFill = rgb;
    m_circleAlpha = std::clamp(alpha, 0.0, 1.0);
    m_circleHoverAlpha = std::clamp(hoverAlpha, 0.0, 1.0);
    m_circleHoverFill = hoverRgb;
    requestPaint();
}

void IslandActionView::setCircleOutline(bool outline)
{
    m_circleOutline = outline;
    requestPaint();
}

void IslandActionView::setPrimary(bool primary)
{
    m_primary = primary;
    requestPaint();
}

void IslandActionView::setMediaControl(bool media, bool primary)
{
    m_mediaControl = media;
    if (media) {
        m_primary = primary;
        m_label->setColor(ui::ColorRecipe(primary ? ui::Color::rgb(0xFFFFFFu)
                                                   : islandTheme().textPrimary));
    }
    requestPaint();
}

void IslandActionView::setIconFile(std::string file)
{
    m_iconFile = std::move(file);
    // The icon stands in for the label's glyph; without one, the label shows.
    m_label->setVisible(m_iconFile.empty());
    requestPaint();
}

void IslandActionView::setStyle(Style style)
{
    m_style = style;
    // Restyle the label to suit the surface: the hub's Card and Toggle use a
    // left-aligned label (the vector icon is drawn beside it by the island),
    // the Ghost is a quiet centred text button, the Pill keeps the default.
    switch (style) {
    case Style::Card:
        m_label->setTextAlignment(ui::Label::TextAlignment::Left);
        m_label->setFontSize(13);
        m_label->setColor(ui::ColorRecipe(islandText()));
        break;
    case Style::Toggle:
        m_label->setTextAlignment(ui::Label::TextAlignment::Left);
        m_label->setFontSize(12);
        // Word-friendly wrapping as a fallback; the dynamic tile width keeps
        // typical labels on one line so words never break mid-string.
        m_label->setWrap(true);
        m_label->setColor(ui::ColorRecipe(islandText()));
        break;
    case Style::Ghost:
        m_label->setTextAlignment(ui::Label::TextAlignment::Center);
        m_label->setFontSize(12);
        m_label->setColor(ui::ColorRecipe(islandMutedText()));
        break;
    case Style::Segmented:
        // The top bar's tab: a centred 11.5 px label, muted until active.
        m_label->setTextAlignment(ui::Label::TextAlignment::Center);
        m_label->setFontSize(11.5);
        m_label->setWeight(m_active ? 650 : 500);
        m_label->setWrap(false);
        m_label->setVerticallyCentered(true);
        m_label->setColor(ui::ColorRecipe(m_active ? islandText() : islandMutedText()));
        break;
    case Style::TinyIcon:
        // The close button paints its own 11 px vector x, so the label hides.
        m_label->setVisible(false);
        break;
    case Style::Pill:
    default:
        break;
    }
    if (style != Style::TinyIcon && m_iconFile.empty()
        && !(m_circular && style == Style::Toggle && m_toggleIcon != ToggleIcon::None))
        m_label->setVisible(true);
    requestLayout();
    requestPaint();
}

void IslandActionView::setActive(bool active)
{
    m_active = active;
    // The segmented tab swaps its weight and ink with the active state.
    if (m_style == Style::Segmented) {
        m_label->setWeight(active ? 650 : 500);
        m_label->setColor(ui::ColorRecipe(active ? islandText() : islandMutedText()));
    }
    requestPaint();
}

void IslandActionView::setAccent(uint32_t rgb)
{
    m_accent = rgb;
    requestPaint();
}

void IslandActionView::setToggleIcon(ToggleIcon icon)
{
    m_toggleIcon = icon;
    if (m_style == Style::Toggle && icon != ToggleIcon::None)
        m_label->setVisible(!m_circular);
    requestPaint();
}

void IslandActionView::setChevron(int direction)
{
    m_chevron = direction < 0 ? -1 : (direction > 0 ? 1 : 0);
    requestPaint();
}

ui::SizeF IslandActionView::labelSize() const
{
    return m_label->preferredSize();
}

void IslandActionView::paintToggleIcon(ui::Painter &painter, double cx, double cy,
                                       const ui::Color &ink) const
{
    constexpr double kPi = 3.14159265358979323846;
    constexpr double kStroke = 1.5;
    switch (m_toggleIcon) {
    case ToggleIcon::Moon: {
        // Crescent: a disc with a same-sized disc cut out to its right on the
        // same baseline — upright, matching the collapsed bar's DND glyph.
        ui::Path moon;
        moon.setFillRule(ui::Path::FillRule::EvenOdd);
        moon.addEllipse(ui::RectF{cx - 7, cy - 7, 14, 14});
        moon.addEllipse(ui::RectF{cx - 7 + 5.9, cy - 7, 14, 14});
        painter.fillPath(moon, ink);
        break;
    }
    case ToggleIcon::Sun: {
        // Sun / warm light: a filled centre disc with eight short rays.
        painter.fillEllipse(ui::RectF{cx - 3.5, cy - 3.5, 7, 7}, ink);
        ui::Path rays;
        for (int a = 0; a < 8; ++a) {
            const double ang = a * kPi / 4.0;
            rays.moveTo(cx + 5.5 * std::cos(ang), cy + 5.5 * std::sin(ang));
            rays.lineTo(cx + 7.5 * std::cos(ang), cy + 7.5 * std::sin(ang));
        }
        painter.fillPath(rays.stroked(kStroke, ui::LineCap::Round, ui::LineJoin::Round), ink);
        break;
    }
    case ToggleIcon::Stopwatch: {
        // Stopwatch: a body ring, a stem button on top and a hand.
        ui::Path body;
        body.addEllipse(ui::RectF{cx - 6, cy - 4.5, 12, 12});
        painter.fillPath(body.stroked(kStroke, ui::LineCap::Round, ui::LineJoin::Round), ink);
        painter.fillRect(ui::RectF{cx - 1.5, cy - 8, 3, 3}, ink);
        ui::Path hand;
        hand.moveTo(cx, cy + 1.5);
        hand.lineTo(cx, cy - 1.5);
        painter.fillPath(hand.stroked(kStroke, ui::LineCap::Round, ui::LineJoin::Round), ink);
        break;
    }
    case ToggleIcon::Speaker: {
        // Speaker: a filled cone plus two sound-wave arcs.
        ui::Path spk;
        spk.moveTo(cx - 7, cy - 2.5);
        spk.lineTo(cx - 4, cy - 2.5);
        spk.lineTo(cx - 0.5, cy - 5.5);
        spk.lineTo(cx - 0.5, cy + 5.5);
        spk.lineTo(cx - 4, cy + 2.5);
        spk.lineTo(cx - 7, cy + 2.5);
        spk.close();
        painter.fillPath(spk, ink);
        ui::Path w1;
        w1.moveTo(cx + 2, cy - 3);
        w1.cubicTo(cx + 4.5, cy - 1.5, cx + 4.5, cy + 1.5, cx + 2, cy + 3);
        painter.fillPath(w1.stroked(kStroke, ui::LineCap::Round, ui::LineJoin::Round), ink);
        ui::Path w2;
        w2.moveTo(cx + 4, cy - 5);
        w2.cubicTo(cx + 7.5, cy - 2.5, cx + 7.5, cy + 2.5, cx + 4, cy + 5);
        painter.fillPath(w2.stroked(kStroke, ui::LineCap::Round, ui::LineJoin::Round), ink);
        break;
    }
    case ToggleIcon::Play: {
        ui::Path tri;
        tri.moveTo(cx - 3, cy - 5);
        tri.lineTo(cx + 4.5, cy);
        tri.lineTo(cx - 3, cy + 5);
        tri.close();
        painter.fillPath(tri, ink);
        break;
    }
    case ToggleIcon::Pause: {
        painter.fillRoundedRect(ui::RectF{cx - 4.5, cy - 4.5, 3, 9}, 1, ink);
        painter.fillRoundedRect(ui::RectF{cx + 1.5, cy - 4.5, 3, 9}, 1, ink);
        break;
    }
    case ToggleIcon::Prev: {
        painter.fillRoundedRect(ui::RectF{cx - 5, cy - 4.5, 1.6, 9}, 0.8, ink);
        ui::Path tri;
        tri.moveTo(cx + 4.5, cy - 5);
        tri.lineTo(cx - 2, cy);
        tri.lineTo(cx + 4.5, cy + 5);
        tri.close();
        painter.fillPath(tri, ink);
        break;
    }
    case ToggleIcon::Next: {
        painter.fillRoundedRect(ui::RectF{cx + 3.4, cy - 4.5, 1.6, 9}, 0.8, ink);
        ui::Path tri;
        tri.moveTo(cx - 4.5, cy - 5);
        tri.lineTo(cx + 2, cy);
        tri.lineTo(cx - 4.5, cy + 5);
        tri.close();
        painter.fillPath(tri, ink);
        break;
    }
    case ToggleIcon::Open: {
        ui::Path arrow;
        arrow.moveTo(cx - 1, cy - 4.5);
        arrow.lineTo(cx + 4.5, cy - 4.5);
        arrow.lineTo(cx + 4.5, cy + 1);
        painter.fillPath(arrow.stroked(kStroke, ui::LineCap::Round, ui::LineJoin::Round), ink);
        ui::Path diag;
        diag.moveTo(cx + 4, cy - 4);
        diag.lineTo(cx - 4, cy + 4);
        painter.fillPath(diag.stroked(kStroke, ui::LineCap::Round, ui::LineJoin::Round), ink);
        break;
    }
    case ToggleIcon::Clear: {
        ui::Path cross;
        cross.moveTo(cx - 3.5, cy - 3.5);
        cross.lineTo(cx + 3.5, cy + 3.5);
        cross.moveTo(cx + 3.5, cy - 3.5);
        cross.lineTo(cx - 3.5, cy + 3.5);
        painter.fillPath(cross.stroked(kStroke, ui::LineCap::Round, ui::LineJoin::Round), ink);
        break;
    }
    case ToggleIcon::Folder: {
        ui::Path folder;
        folder.moveTo(cx - 6.0, cy - 3.8);
        folder.lineTo(cx - 2.2, cy - 3.8);
        folder.lineTo(cx - 0.8, cy - 2.2);
        folder.lineTo(cx + 6.0, cy - 2.2);
        folder.lineTo(cx + 6.0, cy + 4.4);
        folder.lineTo(cx - 6.0, cy + 4.4);
        folder.close();
        painter.fillPath(folder, ink);
        painter.strokePath(folder, ink, 1.5, ui::LineCap::Round, ui::LineJoin::Round);
        break;
    }
    case ToggleIcon::None:
    default:
        break;
    }
}

void IslandActionView::hoverChanged()
{
    // The ghost button's label brightens over the subtle hover pill.
    if (m_style == Style::Ghost)
        m_label->setColor(ui::ColorRecipe(isHovered() ? islandText() : islandMutedText()));
    ui::View::hoverChanged();
}

ui::SizeF IslandActionView::sizeHint() const
{
    if (m_circular)
        return {m_diameter, m_diameter};
    const ui::SizeF label = m_label->preferredSize();
    return {label.width + 2 * kActionPadding, m_pillHeight};
}

void IslandActionView::layout()
{
    const ui::RectF rect = localRect();
    // The hub's surfaces inset their label so the text never touches the edge:
    // the Card keeps a 10 px margin; the Toggle leaves room for the 16 px
    // vector icon (12 px padding + 16 px icon + 8 px gap) on the left and a
    // 10 px margin on the right.
    double left = 0, right = 0, top = 0, bottom = 0;
    if (m_style == Style::Card) {
        left = right = 10;
        top = bottom = 8;
    } else if (m_style == Style::Toggle) {
        left = m_label->text().empty() ? 0 : (m_toggleIcon != ToggleIcon::None ? 36 : 12);
        right = m_label->text().empty() ? 0 : 10;
        top = bottom = 6;
    } else if (m_style == Style::Segmented) {
        // The pill's 11 px horizontal padding; the label centres itself.
        left = right = 11;
    }
    if (m_stopIcon) {
        // Centre the 10 px stop glyph + 7 px gap + label group.
        const ui::SizeF label = m_label->preferredSize();
        const double labelW = std::min(label.width, std::max(0.0, rect.width - 25.0));
        const double groupW = 17.0 + labelW;
        const double startX = rect.x + std::max(0.0, (rect.width - groupW) / 2.0);
        m_label->setGeometry(ui::RectF{startX + 17.0, rect.y, labelW, rect.height});
        return;
    }
    m_label->setGeometry(ui::RectF{rect.x + left, rect.y + top, rect.width - left - right,
                                   rect.height - top - bottom});
}

void IslandActionView::paint(ui::Painter &painter)
{
    const ui::RectF rect = localRect();
    if (!m_circular) {
        // The style picks the surface; the label's ink was set in setStyle.
        switch (m_style) {
        case Style::Card: {
            // A translucent card surface with a hairline border, brightening
            // on hover and press.
            const double a = m_pressed ? 0.12 : (isHovered() ? 0.09 : 0.05);
            painter.drawRoundedRect(rect, ui::RoundedShape{10, 0, ui::Corners::Circular},
                                    islandSurfaceInk(a), 1,
                                    islandSurfaceInk(0.10));
            break;
        }
        case Style::Toggle: {
            // The quick controls: a 12 px rounded rectangle (never a capsule).
            // Resting it is a low ink surface with a hairline border; active
            // it lights with the theme accent.
            const bool lit = isHovered() || m_pressed;
            const ui::Color accent = islandAccent();
            const ui::Color fill = m_active
                ? accent.withAlpha(lit ? 0.24 : 0.18)
                : islandSurfaceInk(m_pressed ? 0.16 : (isHovered() ? 0.12 : 0.06));
            const ui::Color border = m_active
                ? accent.withAlpha(0.65)
                : islandSurfaceInk(0.12);
            painter.drawRoundedRect(rect, ui::RoundedShape{12, 0, ui::Corners::Circular}, fill, 1, border);
            if (m_toggleIcon != ToggleIcon::None) {
                const double cx = m_label->text().empty() ? rect.x + rect.width / 2.0
                                                          : rect.x + 12 + 8;
                paintToggleIcon(painter, cx, rect.y + rect.height / 2.0,
                                m_active ? islandText() : islandMutedText());
            }
            break;
        }
        case Style::Ghost: {
            // A borderless text button: no surface until hovered or pressed,
            // when a subtle pill appears behind the label.
            if (isHovered() || m_pressed)
                painter.drawRoundedRect(rect, ui::RoundedShape{rect.height / 2, 0, ui::Corners::Circular},
                                        islandSurfaceInk(m_pressed ? 0.14 : 0.09));
            break;
        }
        case Style::Segmented: {
            // The segmented tab: the capsule behind it belongs to the island,
            // so only the active pill (whiteA14) and a hover wash are drawn.
            const double fill = m_active ? (m_pressed ? 0.18 : 0.14)
                                         : (isHovered() ? 0.08 : 0.0);
            if (fill > 0)
                painter.drawRoundedRect(rect, ui::RoundedShape{rect.height / 2.0, 0, ui::Corners::Circular},
                                        islandSurfaceInk(fill));
            break;
        }
        case Style::TinyIcon: {
            // The close button: 1 px islandHairlineSoft ring, textSecondary
            // 11 px x; whiteA16 fill and white ink on hover/press.
            const bool lit = isHovered() || m_pressed;
            const ui::RoundedShape circle{rect.height / 2.0, 0, ui::Corners::Circular};
            if (lit)
                painter.drawRoundedRect(rect, circle, islandSurfaceInk(0.16), 1,
                                        islandSurfaceInk(0.16));
            else
                painter.strokeRoundedRect(rect, rect.height / 2.0, islandSurfaceInk(0.07), 1);
            const double cx = rect.x + rect.width / 2.0;
            const double cy = rect.y + rect.height / 2.0;
            ui::Path cross;
            cross.moveTo(cx - 3.0, cy - 3.0);
            cross.lineTo(cx + 3.0, cy + 3.0);
            cross.moveTo(cx + 3.0, cy - 3.0);
            cross.lineTo(cx - 3.0, cy + 3.0);
            painter.fillPath(cross.stroked(1.5, ui::LineCap::Round, ui::LineJoin::Round),
                             lit ? ui::Color::rgb(0xFFFFFFu) : islandTheme().textSecondary);
            break;
        }
        case Style::Pill:
        default: {
            // The label-sized pill: a solid or translucent fill, the label's
            // ink over it, plus the mini pills' hairline.
            double alpha = m_pillAlpha;
            if (m_stopIcon) {
                alpha = 1.0;
            } else if (alpha >= 0.999) {
                if (m_pressed)
                    alpha = 0.7;
            } else {
                alpha = std::clamp(alpha + (m_pressed ? 0.12 : (isHovered() ? 0.08 : 0.0)),
                                   0.0, 1.0);
            }
            const ui::Color fill = ui::Color::rgb(m_fill).withAlpha(alpha);
            const double radius = m_pillRadius > 0 ? m_pillRadius : rect.height / 2.0;
            const ui::RoundedShape capsule{radius, 0, ui::Corners::Circular};
            if (m_border)
                painter.drawRoundedRect(rect, capsule, fill, 1,
                                        ui::Color::rgb(m_border).withAlpha(m_borderAlpha));
            else
                painter.drawRoundedRect(rect, capsule, fill);
            if (m_stopIcon) {
                if (isHovered() || m_pressed)
                    painter.drawRoundedRect(rect, capsule,
                                            ui::Color::rgb(0xFFFFFFu).withAlpha(m_pressed ? 0.14 : 0.08));
                const ui::RectF label = m_label->geometry();
                const ui::RectF icon{label.x - 7.0 - 10.0,
                                     rect.y + (rect.height - 10.0) / 2.0, 10.0, 10.0};
                painter.fillRoundedRect(icon, 2.5,
                                        m_pillInk ? ui::Color::rgb(m_pillInk) : islandText());
            }
            break;
        }
        }
        if (!m_iconFile.empty()) {
            const double side = std::min(rect.width, rect.height) * 0.56;
            painter.drawSvg(m_iconFile,
                            ui::RectF{rect.x + (rect.width - side) / 2.0,
                                      rect.y + (rect.height - side) / 2.0,
                                      side, side},
                            ui::Color::rgb(islandContrastInk(m_fill)));
        }
        if (hasVisibleFocus()) {
            const double radius = m_style == Style::Card ? 10.0
                                    : (m_style == Style::Toggle ? 12.0
                                       : (m_pillRadius > 0 ? m_pillRadius : rect.height / 2.0));
            painter.strokeRoundedRect(rect, radius, islandText(), 2);
        }
        return;
    }

    // The round media control, theme glass.
    if (m_mediaControl) {
        // The expanded media card's controls (single.media): the 28 px
        // play/pause disc in tokMedia (mediaHover on hover) with a white
        // glyph, and the 26 px skips as whiteA08 discs (whiteA16 on hover)
        // with textPrimary glyphs.
        const bool lit = isHovered() || m_pressed;
        if (m_primary) {
            painter.fillEllipse(rect, ui::Color::rgb(lit ? kMediaHoverColor : kMediaColor));
        } else {
            painter.fillEllipse(rect, islandSurfaceInk(lit ? 0.16 : 0.08));
        }
    } else if (m_style == Style::Toggle && m_toggleIcon != ToggleIcon::None) {
        // Circular quick-strip and inline action buttons: a compact disc that
        // lights with the accent when active, centred vector glyph.
        const bool lit = isHovered() || m_pressed;
        const ui::Color accent = m_accent ? ui::Color::rgb(m_accent) : islandAccent();
        const ui::Color fill = m_circleFill
                ? ui::Color::rgb((lit && m_circleHoverFill) ? m_circleHoverFill : m_circleFill)
                          .withAlpha(lit ? m_circleHoverAlpha : m_circleAlpha)
                : (m_active
                           ? accent.withAlpha(lit ? 0.28 : 0.20)
                           : islandSurfaceInk(m_pressed ? 0.16 : (lit ? 0.12 : 0.055)));
        const ui::Color border = m_active ? accent.withAlpha(m_accent ? 0.45 : 0.65)
                                          : islandSurfaceInk(0.07);
        if (m_circleOutline)
            painter.drawRoundedRect(rect,
                                    ui::RoundedShape{rect.height / 2.0, 0, ui::Corners::Circular},
                                    fill, 1, border);
        else
            painter.fillEllipse(rect, fill);
        paintToggleIcon(painter, rect.x + rect.width / 2.0, rect.y + rect.height / 2.0,
                        m_active ? (m_accent ? accent : islandText())
                                 : (lit ? islandText() : islandTheme().textSecondary));
    } else if (m_primary) {
        // Play/pause: a translucent disc with a 2 px accent ring, the card's
        // centrepiece.
        painter.fillEllipse(rect, islandSurfaceInk(m_pressed ? 0.7 : 0.85));
        constexpr double kRing = 2;
        ui::Path ring;
        ring.setFillRule(ui::Path::FillRule::EvenOdd);
        ring.addEllipse(rect);
        ui::Path inner;
        inner.addEllipse(ui::RectF{rect.x + kRing, rect.y + kRing, rect.width - 2 * kRing, rect.height - 2 * kRing});
        ring.addPath(inner);
        ui::LinearGradient gradient;
        gradient.start = {rect.x, rect.y};
        gradient.end = {rect.x + rect.width, rect.y + rect.height};
        const ui::Color accent = islandAccent();
        gradient.stops = {{0.0, accent},
                          {0.5, accent.withAlpha(0.75)},
                          {1.0, accent}};
        painter.fillPath(ring, gradient);
    } else if (m_pressed || isHovered()) {
        // Skip: transparent, with a subtle hover/press disc.
        painter.fillEllipse(rect, islandSurfaceInk(m_pressed ? 0.14 : 0.10));
    }
    if (!m_iconFile.empty()) {
        const double side = (m_circular && m_mediaControl)
                ? IslandMetrics::kMediaActionIcon
                : std::min(rect.width, rect.height) * 0.56;
        const ui::Color ink = (m_circular && m_mediaControl)
                ? (m_primary ? ui::Color::rgb(0xFFFFFFu) : islandTheme().textPrimary)
                : islandText();
        painter.drawSvg(m_iconFile,
                        ui::RectF{rect.x + (rect.width - side) / 2.0,
                                  rect.y + (rect.height - side) / 2.0,
                                  side, side},
                        ink);
    }
    // The hub's month navigation chevrons: crisp round-capped strokes, bright
    // on hover/press so the 24 px target reads as a button.
    if (m_chevron != 0) {
        const double cx = rect.x + rect.width / 2.0;
        const double cy = rect.y + rect.height / 2.0;
        const double dir = m_chevron < 0 ? -1.0 : 1.0;
        ui::Path chevron;
        chevron.moveTo(cx - dir * 2.2, cy - 4.2);
        chevron.lineTo(cx + dir * 2.2, cy);
        chevron.lineTo(cx - dir * 2.2, cy + 4.2);
        const ui::Color ink = isHovered() || m_pressed ? islandText() : islandMutedText();
        painter.fillPath(chevron.stroked(1.6, ui::LineCap::Round, ui::LineJoin::Round), ink);
    }
    if (hasVisibleFocus())
        painter.strokeRoundedRect(rect, rect.width / 2.0, islandText(), 2);
}

void IslandActionView::focusIn(ui::FocusReason)
{
    requestPaint();
}

void IslandActionView::focusOut()
{
    requestPaint();
}

bool IslandActionView::keyPress(const ui::KeyEvent &event)
{
    if (event.key == ui::key::Return || event.key == ui::key::Space
        || event.key == ui::key::KeypadEnter) {
        if (onTaken)
            onTaken();
        return true;
    }
    return false;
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


} // namespace bayu::shell
