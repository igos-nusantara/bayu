// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_ISLAND_ISLAND_ACTION_VIEW_H_
#define BAYU_SHELL_ISLAND_ISLAND_ACTION_VIEW_H_

#include <functional>
#include <string>

#include "ui/view.h"

namespace bayu::ui {
class Label;
}

namespace bayu::shell {

// The action pills' horizontal padding and the gap between them.
inline constexpr double kActionPadding = 12;
inline constexpr double kActionGap = 8;

// One action pill of the expanded card: a rounded rect with its label,
// the ink over the fill by the island's contrast rule. Taken on release.
// One action pill of the expanded card: a rounded rect with its label,
// the ink over the fill by the island's contrast rule. Taken on release.
class IslandActionView : public ui::View
{
public:
    explicit IslandActionView(std::string label = {});

    void setLabel(std::string label);
    std::string labelText() const;
    // The fill's packed 0xRRGGBB; the label's ink follows it.
    void setFill(uint32_t rgb);
    uint32_t fill() const { return m_fill; }
    // Overrides a Pill-style capsule's ink and gives it an optional 1 px
    // hairline (packed 0xRRGGBB; 0 removes it). The mini action pills — the Now
    // Playing CTA and the live-task Stop/Batal — use this for their spec ink.
    void setPillInk(uint32_t rgb);
    // default 1.0; mini action pills may pass a translucent fill/hairline.
    void setPillBorder(uint32_t rgb, double alpha = 1.0);
    void setPillSurface(uint32_t rgb, double alpha);
    uint32_t pillBorder() const { return m_border; }
    // A round icon button (the media controls): a circle of `diameter` with
    // the glyph centred and a luminous ring, instead of the label-sized pill.
    void setCircular(bool circular, double diameter = 36);
    // A compact pill's height (the transfer cards' 30 px pills); defaults to
    // kActionHeight.
    void setPillHeight(double height);
    // The recording stop button's 10 px corner radius (0 keeps the capsule)
    // and its left 10 px stop glyph with a 7 px gap before the label.
    void setPillShape(double radius, bool stopIcon);
    // Overrides the label's font size and weight (the recording stop label is
    // 12 px / 650).
    void setLabelFont(double size, int weight);
    // Overrides a circular Toggle's fill (rgb + rest/hover alpha and optional
    // hover rgb) and lets a transfer control drop its hairline outline for the
    // iOS soft-disc look.
    void setCircleSurface(uint32_t rgb, double alpha, double hoverAlpha,
                          uint32_t hoverRgb = 0);
    void setCircleOutline(bool outline);
    // The primary control (play/pause): a dark glass disc with a luminous
    // gradient ring. The secondary controls (skip) are transparent with a
    // subtle hover disc. Defaults to false.
    void setPrimary(bool primary);
    // The expanded media card's circular controls (single.media spec):
    // 26 px skip discs filled whiteA08 / whiteA16 on hover, and the 28 px
    // play/pause disc filled tokMedia / mediaHover, white glyphs. When false
    // the circular control keeps its existing theme-glass look.
    void setMediaControl(bool media, bool primary = false);
    // An SVG icon file drawn in place of the label. The media controls use the
    // shell's symbolic icons rather than font glyphs, whose coverage varies by
    // font (the play/pause/skip glyphs are missing from many).
    void setIconFile(std::string file);

    // The button's visual style. Pill (default) is the label-sized capsule the
    // media controls use; Card and Toggle are the idle hub's rounded-rectangle
    // surfaces (10 px / 12 px corners, translucent fill + hairline border);
    // Ghost is a borderless text button (a subtle pill only on hover).
    // Segmented is the hub top bar's tab: transparent until active, then a
    // white glass pill inside the capsule drawn by the island. TinyIcon is the
    // expanded media card's 20 px hairline close button with an 11 px x.
    enum class Style { Pill, Card, Toggle, Ghost, Segmented, TinyIcon };
    void setStyle(Style style);
    // Whether a Toggle-style button is on: lit with its cyan accent fill and a
    // glowing accent border instead of the resting translucent surface.
    void setActive(bool active);
    // Overrides the active accent (fill, border and glyph ink) of a Toggle-style
    // button, e.g. the DND indigo. Zero keeps the theme accent.
    void setAccent(uint32_t rgb);
    // The crisp 16 px vector icon a Toggle-style button draws at its left, so
    // no tile is text-only.
    enum class ToggleIcon {
        None,
        Moon,
        Sun,
        Stopwatch,
        Speaker,
        Play,
        Pause,
        Prev,
        Next,
        Open,
        Clear,
        Folder,
    };
    void setToggleIcon(ToggleIcon icon);
    // The label's natural (single-line) size, so the island can size a tile to
    // its text instead of breaking words mid-string.
    ui::SizeF labelSize() const;

    // A circular button's vector chevron: -1 points left, +1 points right
    // (0 draws none). Used by the idle hub's month navigation.
    void setChevron(int direction);

    // Taken on release; the island decides what it means.
    std::function<void()> onTaken;

    bool acceptsFocus() const override { return isEnabled() && isVisible(); }
    bool acceptsPointer() const override { return true; }
    ui::SizeF sizeHint() const override;

protected:
    bool keyPress(const ui::KeyEvent &event) override;
    void focusIn(ui::FocusReason reason) override;
    void focusOut() override;
    void paint(ui::Painter &painter) override;
    void layout() override;
    void pointerPress(const ui::PointerEvent &event) override;
    void pointerRelease(const ui::PointerEvent &event) override;
    void hoverChanged() override;

private:
    // Draws the Toggle-style button's 16 px vector icon centred at (cx, cy),
    // in `ink`: a crescent, a sun, a stopwatch or a speaker with sound waves.
    void paintToggleIcon(ui::Painter &painter, double cx, double cy, const ui::Color &ink) const;

    ui::Label *m_label = nullptr;
    uint32_t m_fill = 0x1A1A1A;
    double m_pillAlpha = 1.0;
    uint32_t m_pillInk = 0;
    uint32_t m_border = 0;
    double m_borderAlpha = 1.0;
    uint32_t m_accent = 0;
    bool m_circular = false;
    double m_diameter = 36;
    double m_pillHeight = 26;
    double m_pillRadius = 0;
    bool m_stopIcon = false;
    uint32_t m_circleFill = 0;
    double m_circleAlpha = 0;
    double m_circleHoverAlpha = 0;
    uint32_t m_circleHoverFill = 0;
    bool m_circleOutline = true;
    bool m_primary = false;
    bool m_mediaControl = false;
    std::string m_iconFile;
    bool m_pressed = false;
    Style m_style = Style::Pill;
    bool m_active = false;
    ToggleIcon m_toggleIcon = ToggleIcon::None;
    int m_chevron = 0;
};

} // namespace bayu::shell

#endif // BAYU_SHELL_ISLAND_ISLAND_ACTION_VIEW_H_
