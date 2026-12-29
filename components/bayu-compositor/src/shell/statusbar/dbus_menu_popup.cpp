// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/statusbar/dbus_menu_popup.h"

#include <algorithm>

#include "shell/statusbar/dbus_menu.h"
#include "shell/statusbar/summary_style.h"
#include "ui/application.h"
#include "ui/button.h"
#include "ui/icon.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/menu.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "ui/window.h"

namespace bayu::shell {

namespace {

// The card's corner radius; its geometry (width, gap, cell width) and the
// pure styling helpers live in summary_style.h, so a test can check them
// without a scene.
constexpr double summaryRadius = 16;

class SummarySurface final : public ui::Column
{
protected:
    void layout() override
    {
        ui::Column::layout();
        if (auto *popup = window())
            popup->setBackgroundBlur(localRect(), summaryRadius);
    }

    void paint(ui::Painter &painter) override
    {
        const bool dark = ui::Theme::current().darkMode;
        painter.fillRoundedRect(localRect(), summaryRadius,
            ui::Color::rgb(dark ? 0x27282C : 0xEFF0F4).withAlpha(0.97), ui::Corners::Continuous);
    }
};

// The metric grid's surface: the theme's card tone with a faint accent tint
// and a hairline border, as the design shows in both modes.
class MetricStrip final : public ui::Column
{
public:
    explicit MetricStrip(std::optional<uint32_t> accent = std::nullopt)
        : m_accent(accent) {}

    // One row of metric cells; the caller fills it.
    ui::Row *addRow()
    {
        auto *row = addChild<ui::Row>();
        row->setLayoutHints({.fillWidth = true, .margins = {}});
        row->setSpacing(3);
        return row;
    }

protected:
    void paint(ui::Painter &painter) override
    {
        const bool dark = ui::Theme::current().darkMode;
        uint32_t surface = dark ? 0x35363A : 0xFCFCFE;
        if (m_accent)
            surface = mixRgb(surface, *m_accent, 0.07f);
        const uint32_t border = dark ? 0x4A4C55 : 0xD8DAE2;
        painter.drawRoundedRect(localRect(), {14, 0, ui::themeCorners()},
            ui::Color::rgb(surface), 1 / painter.scale(), ui::Color::rgb(border));
    }

private:
    std::optional<uint32_t> m_accent;
};

// A live progress bar: a neutral track with an accent (or the theme
// highlight) fill whose width follows the exporter's percentage.
class ProgressBar final : public ui::View
{
public:
    explicit ProgressBar(std::optional<uint32_t> accent = std::nullopt)
        : m_accent(accent) {}

    void setPercent(double percent)
    {
        m_percent = std::clamp(percent, 0.0, 100.0);
        requestPaint();
    }

    ui::SizeF sizeHint() const override { return {120, 8}; }

protected:
    void paint(ui::Painter &painter) override
    {
        const bool dark = ui::Theme::current().darkMode;
        const ui::RectF rect = localRect();
        const double radius = rect.height / 2;
        painter.drawSmoothRectangle(rect, radius,
            ui::Color::rgb(dark ? 0x4A4C55 : 0xDDE0E8));
        if (m_percent > 0) {
            const ui::Color fill = m_accent
                ? ui::Color::rgb(*m_accent) : ui::Theme::current().highlight;
            painter.drawSmoothRectangle({rect.x, rect.y, rect.width * m_percent / 100, rect.height},
                radius, fill);
        }
    }

private:
    double m_percent = 0;
    std::optional<uint32_t> m_accent;
};

// One progress entry of the card: its title and live value over a bar.
class SummaryProgress final : public ui::Column
{
public:
    explicit SummaryProgress(std::optional<uint32_t> accent = std::nullopt)
    {
        setSpacing(6);
        auto *heading = addChild<ui::Row>();
        heading->setLayoutHints({.fillWidth = true, .margins = {}});
        heading->setSpacing(8);
        m_title = heading->addChild<ui::Label>();
        m_title->setFontSize(13);
        m_title->setElide(ui::Label::Elide::Right);
        heading->addStretch();
        m_value = heading->addChild<ui::Label>();
        m_value->setFontSize(13);
        m_value->setWeight(650);
        m_value->setFontFeatures({{"tnum", 1}});
        m_value->setElide(ui::Label::Elide::Right);
        m_bar = addChild<ProgressBar>(accent);
        m_bar->setLayoutHints({.fillWidth = true, .margins = {}});
    }

    void setItem(const DBusMenuItem &item)
    {
        m_title->setText(item.summaryTitle.empty()
            ? DBusMenuPopup::plainLabel(item.label) : item.summaryTitle);
        m_value->setText(item.summaryValue);
        m_bar->setPercent(parsePercent(item.summaryValue));
    }

private:
    ui::Label *m_title;
    ui::Label *m_value;
    ProgressBar *m_bar;
};

// An interactive on/off switch: clicking it activates the menu entry and the
// exporter's toggle-state follows; the card stays open so the flip is seen.
class ToggleSwitch final : public ui::Button
{
public:
    explicit ToggleSwitch(std::optional<uint32_t> accent = std::nullopt)
        : m_accent(accent)
    {
        setLayoutHints({.preferredWidth = 46, .margins = {}});
    }

    // toggle-state 1 is on; anything else renders off.
    void setItem(const DBusMenuItem &item)
    {
        m_on = item.toggleState == 1;
        requestPaint();
    }

    ui::SizeF sizeHint() const override { return {46, 26}; }

protected:
    void paint(ui::Painter &painter) override
    {
        const bool dark = ui::Theme::current().darkMode;
        const ui::RectF rect = localRect();
        uint32_t track = m_on
            ? m_accent.value_or(dark ? 0x62A0EA : 0x3584E4)
            : (dark ? 0x5E6069 : 0xC6C9D1);
        if (m_hovered)
            track = mixRgb(track, dark ? 0xFFFFFFu : 0x000000u, 0.08f);
        if (m_pressed)
            track = mixRgb(track, dark ? 0x000000u : 0xFFFFFFu, 0.12f);
        painter.drawSmoothRectangle(rect, rect.height / 2, ui::Color::rgb(track));
        const double knob = rect.height - 6;
        const double x = m_on ? rect.right() - knob - 3 : rect.x + 3;
        painter.drawSmoothRectangle({x, rect.y + 3, knob, knob}, knob / 2,
            ui::Color::rgb(dark ? 0xECEEF4 : 0xFFFFFF));
        if (hasVisibleFocus())
            painter.drawSmoothRectangle(rect.adjusted(-2, -2, 2, 2), rect.height / 2 + 2,
                ui::Color{0, 0, 0, 0}, 2 / painter.scale(), ui::Theme::current().highlight);
    }

    void pointerEnter() override
    {
        m_hovered = true;
        ui::Button::pointerEnter();
        requestPaint();
    }

    void pointerLeave() override
    {
        m_hovered = false;
        ui::Button::pointerLeave();
        requestPaint();
    }

    void pointerPress(const ui::PointerEvent &event) override
    {
        m_pressed = event.button == ui::MouseButton::Left;
        ui::Button::pointerPress(event);
        requestPaint();
    }

    void pointerRelease(const ui::PointerEvent &event) override
    {
        m_pressed = false;
        ui::Button::pointerRelease(event);
        requestPaint();
    }

private:
    bool m_on = false;
    bool m_hovered = false;
    bool m_pressed = false;
    std::optional<uint32_t> m_accent;
};

// A compact trend chart for a metric: a polyline of its series across the
// cell width, scaled to the series' own min and max so the shape reads at
// any load. Draws nothing until at least two points arrive.
class Sparkline final : public ui::View
{
public:
    explicit Sparkline(std::optional<uint32_t> accent = std::nullopt)
        : m_accent(accent) {}

    void setSeries(std::vector<double> values)
    {
        m_values = std::move(values);
        requestPaint();
    }

    ui::SizeF sizeHint() const override { return {120, 24}; }

protected:
    void paint(ui::Painter &painter) override
    {
        if (m_values.size() < 2)
            return;
        const bool dark = ui::Theme::current().darkMode;
        const ui::RectF rect = localRect();
        double lo = m_values[0];
        double hi = m_values[0];
        for (const double v : m_values) {
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
        if (hi - lo < 1e-6)
            hi = lo + 1;  // a flat series: centre the line
        const double inset = 2;
        const double span = rect.height - 2 * inset;
        const auto y = [&](double v) {
            return rect.bottom() - inset - ((v - lo) / (hi - lo)) * span;
        };
        const auto x = [&](size_t i) {
            return rect.x + double(i) / double(m_values.size() - 1) * rect.width;
        };
        const ui::Color ink = m_accent
            ? ui::Color::rgb(*m_accent)
            : ui::Color::rgb(dark ? 0x62A0EA : 0x3584E4);
        for (size_t i = 1; i < m_values.size(); ++i)
            painter.drawLine({x(i - 1), y(m_values[i - 1])}, {x(i), y(m_values[i])}, ink, 1.5);
    }

private:
    std::vector<double> m_values;
    std::optional<uint32_t> m_accent;
};

class StatusPlate final : public ui::Row
{
public:
    explicit StatusPlate(const DBusMenuItem &item)
        : m_label(addChild<ui::Label>())
    {
        setMargins({10, 5, 10, 5});
        m_label->setFontSize(12);
        m_label->setWeight(650);
        m_label->setElide(ui::Label::Elide::Right);
        setItem(item);
    }

    void setItem(const DBusMenuItem &item)
    {
        m_label->setText(DBusMenuPopup::plainLabel(item.label));
        if (item.summaryTone != m_tone) {
            m_tone = item.summaryTone;
            requestPaint();
        }
    }

protected:
    void paint(ui::Painter &painter) override
    {
        const bool dark = ui::Theme::current().darkMode;
        uint32_t surface = dark ? 0x42444B : 0xDCE0E8;
        uint32_t ink = dark ? 0xECEEF4 : 0x353C4A;
        if (m_tone == "active") {
            surface = dark ? 0x21463B : 0xDAF1E7;
            ink = dark ? 0xACF4D7 : 0x1D604B;
        } else if (m_tone == "paused") {
            surface = dark ? 0x4D3923 : 0xFFF1D1;
            ink = dark ? 0xFFE1A9 : 0x784300;
        } else if (m_tone == "error") {
            surface = dark ? 0x542E36 : 0xFCE1E5;
            ink = dark ? 0xFFCDD5 : 0x99263E;
        }
        painter.fillRoundedRect(localRect(), localRect().height / 2, ui::Color::rgb(surface));
        m_label->setColor(ui::ColorRecipe(ui::Color::rgb(ink)));
    }

private:
    ui::Label *m_label;
    std::string m_tone;
};

class PrimaryAction final : public ui::Button
{
public:
    using ui::Button::Button;

    // Optional accent override: the fill derives from the exporter's accent
    // and the label takes the readable ink over it; hover/press tints stay
    // derived from the accent as well.
    void setAccent(std::optional<uint32_t> accent)
    {
        m_accent = accent;
        if (accent)
            label().setColor(ui::ColorRecipe(ui::Color::rgb(contrastInk(*accent))));
        requestPaint();
    }

    void layout() override
    {
        ui::Button::layout();
        // The base layout resets the label to the theme's ink; on an accent
        // fill the readable ink follows the fill's luminance.
        if (m_accent)
            label().setColor(ui::ColorRecipe(ui::Color::rgb(contrastInk(*m_accent))));
    }

protected:
    void paint(ui::Painter &painter) override
    {
        if (!isEnabled()) {
            ui::Button::paint(painter);
            return;
        }
        const auto &theme = ui::Theme::current();
        const bool dark = theme.darkMode;
        uint32_t fill = m_pressed ? (dark ? 0x264465 : 0xAEC8F3)
            : m_hovered ? (dark ? 0x3A618C : 0xBAD2F8) : (dark ? 0x305378 : 0xCBDFFB);
        if (m_accent) {
            const uint32_t accent = *m_accent;
            fill = m_pressed ? mixRgb(accent, 0x1A1A1Au, 0.22f)
                : m_hovered ? mixRgb(accent, 0xFFFFFFu, 0.16f) : accent;
        }
        painter.drawRoundedRect(localRect(), {theme.mediumRadius, 0, ui::themeCorners()},
            ui::Color::rgb(fill), 1 / painter.scale(),
            hasVisibleFocus() ? theme.highlight : ui::Color{0, 0, 0, 0});
    }

    void pointerEnter() override
    {
        m_hovered = true;
        ui::Button::pointerEnter();
    }

    void pointerLeave() override
    {
        m_hovered = false;
        ui::Button::pointerLeave();
    }

    void pointerPress(const ui::PointerEvent &event) override
    {
        m_pressed = event.button == ui::MouseButton::Left;
        ui::Button::pointerPress(event);
    }

    void pointerRelease(const ui::PointerEvent &event) override
    {
        m_pressed = false;
        ui::Button::pointerRelease(event);
    }

    bool keyPress(const ui::KeyEvent &event) override
    {
        if (event.key == ui::key::Space && event.modifiers == ui::NoModifier)
            m_pressed = true;
        return ui::Button::keyPress(event);
    }

    bool keyRelease(const ui::KeyEvent &event) override
    {
        if (event.key == ui::key::Space)
            m_pressed = false;
        return ui::Button::keyRelease(event);
    }

private:
    bool m_hovered = false;
    bool m_pressed = false;
    std::optional<uint32_t> m_accent;
};

// One metric cell, laid out as the design shows: the exporter's icon at the
// left, its caption over the live value at the right, and a sparkline under
// the value when the exporter sent a series. Returns the value label and
// the sparkline (null when the metric has no series).
std::pair<ui::Label *, Sparkline *> addMetric(ui::Row &row, const DBusMenuItem &item,
                                              double metricWidth = 103,
                                              std::optional<uint32_t> accent = std::nullopt)
{
    auto *cell = row.addChild<ui::Row>();
    cell->setLayoutHints({.fillWidth = true, .preferredWidth = metricWidth, .margins = {}});
    cell->setSpacing(9);
    if (!item.iconName.empty()) {
        // An exporter without an icon simply gets the text-only cell.
        cell->addChild<ui::ThemeIcon>(item.iconName, 18);
    }
    auto *text = cell->addChild<ui::Column>();
    text->setLayoutHints({.fillWidth = true, .margins = {}});
    text->setSpacing(1);
    auto *caption = text->addChild<ui::Label>(item.summaryTitle);
    caption->setFontSize(12);
    caption->setElide(ui::Label::Elide::Right);
    auto *value = text->addChild<ui::Label>(item.summaryValue);
    value->setFontSize(18);
    value->setWeight(650);
    value->setFontFeatures({{"tnum", 1}});
    value->setElide(ui::Label::Elide::Right);
    Sparkline *sparkline = nullptr;
    if (!item.summarySeries.empty()) {
        sparkline = text->addChild<Sparkline>(accent);
        sparkline->setLayoutHints({.fillWidth = true, .margins = {}});
        sparkline->setSeries(parseSeries(item.summarySeries));
    }
    return {value, sparkline};
}

} // namespace

// What the menus' closures share with the popup: null once it is gone, so a
// menu still on its way out reaches no exporter.
struct DBusMenuPopup::State {
    DBusMenu *dbus = nullptr;
    DBusMenuPopup *owner = nullptr;
    bool prepared = false;
};

DBusMenuPopup::DBusMenuPopup(DBusMenu *menu, int32_t id)
    : m_id(id)
    , m_state(std::make_shared<State>())
    , m_menu(std::make_unique<ui::Menu>())
{
    m_state->dbus = menu;
    m_state->owner = this;
    wire(m_state, *m_menu, m_id);
}

DBusMenuPopup::~DBusMenuPopup()
{
    m_state->dbus = nullptr;
    m_state->owner = nullptr;
    onClosed = nullptr;
    m_menu->onClosed = nullptr;
    close();
}

bool DBusMenuPopup::popupSummary(ui::Window *parent, const ui::RectF &anchor)
{
    DBusMenu *dbus = m_state->dbus;
    if (!parent || !dbus || m_id != 0 || dbus->root().summaryTitle.empty())
        return false;

    const DBusMenuItem *status = nullptr;
    const DBusMenuItem *primary = nullptr;
    const DBusMenuItem *secondary = nullptr;
    std::vector<const DBusMenuItem *> metrics;
    std::vector<const DBusMenuItem *> progresses;
    std::vector<const DBusMenuItem *> toggles;
    std::vector<const DBusMenuItem *> contents;
    for (int32_t id : dbus->root().children) {
        const auto *item = dbus->item(id);
        if (!item || !item->visible || item->separator || item->hasSubmenu)
            continue;
        if (item->summaryRole == "status")
            status = item;
        else if (item->summaryRole == "metric" && metrics.size() < 4)
            metrics.push_back(item);
        else if (item->summaryRole == "progress" && progresses.size() < 4)
            progresses.push_back(item);
        else if (item->summaryRole == "toggle" && toggles.size() < 4)
            toggles.push_back(item);
        else if (item->summaryRole == "content" && contents.size() < 3)
            contents.push_back(item);
        else if (item->summaryRole == "primary")
            primary = item;
        else if (item->summaryRole == "secondary")
            secondary = item;
    }
    if (!status || metrics.empty() || !primary || !secondary)
        return false;

    close();
    const auto &root = dbus->root();
    const auto geom = summaryMetricsFor(root.trayDensity);
    const auto accent = parseAccent(root.trayAccent);
    ui::PopupPlacement placement;
    placement.anchorRect = anchor;
    placement.offset = {0, 6};
    m_summaryWindow = ui::Window::createPopup(parent, placement, true);
    m_summaryWindow->setBackgroundColor(ui::ColorRecipe(ui::Color::fromArgb(0)));
    m_summaryWindow->setTranslucentSubpixelText(false);
    m_summaryWindow->resize({geom.width, 180});
    m_summaryWindow->setFitsContentHeight(true);

    auto card = std::make_unique<SummarySurface>();
    card->setMargins(ui::Margins::all(12));
    card->setSpacing(geom.gap);
    auto *heading = card->addChild<ui::Row>();
    heading->setLayoutHints({.fillWidth = true, .margins = {}});
    heading->setMargins({4, 4, 4, 0});
    heading->setSpacing(8);
    // The app's icon when the theme has one, as the design shows it.
    if (!root.iconName.empty() && !ui::themeIconPath(root.iconName, 24).empty())
        heading->addChild<ui::ThemeIcon>(root.iconName, 24);
    auto *title = heading->addChild<ui::Label>(root.summaryTitle);
    title->setFontSize(17);
    title->setWeight(650);
    title->setElide(ui::Label::Elide::Right);
    heading->addStretch();
    auto *badge = heading->addChild<StatusPlate>(*status);
    badge->setLayoutHints({.preferredWidth = 148, .margins = {}});

    // The metric grid: one row up to three cells, a 2x2 grid at four.
    auto *strip = card->addChild<MetricStrip>(accent);
    strip->setLayoutHints({.fillWidth = true, .margins = {}});
    strip->setMargins({14, 11, 8, 11});
    std::vector<std::pair<int32_t, ui::Label *>> readings;
    std::vector<std::pair<int32_t, Sparkline *>> seriesViews;
    const size_t perRow = metrics.size() == 4 ? 2 : metrics.size();
    for (size_t i = 0; i < metrics.size(); i += perRow) {
        auto *row = strip->addRow();
        for (size_t j = i; j < std::min(i + perRow, metrics.size()); ++j) {
            auto [value, sparkline] = addMetric(*row, *metrics[j], geom.metricWidth, accent);
            readings.emplace_back(metrics[j]->id, value);
            if (sparkline)
                seriesViews.emplace_back(metrics[j]->id, sparkline);
        }
    }

    // A chosen row activates the exporter and closes the card; the toggle
    // below activates without closing, so its switch can be seen flipping.
    auto finish = [state = m_state](std::optional<int32_t> action) {
        ui::Application::instance()->loop().post([state, action] {
            if (!state->owner || !state->owner->summaryWindow())
                return;
            if (state->dbus && action)
                state->dbus->activate(*action);
            state->owner->close();
        });
    };

    std::vector<std::pair<int32_t, SummaryProgress *>> progressViews;
    for (const auto *progress : progresses) {
        auto *view = card->addChild<SummaryProgress>(accent);
        view->setLayoutHints({.fillWidth = true, .margins = {}});
        view->setItem(*progress);
        progressViews.emplace_back(progress->id, view);
    }

    std::vector<std::pair<int32_t, ToggleSwitch *>> toggleViews;
    for (const auto *toggleItem : toggles) {
        auto *row = card->addChild<ui::Row>();
        row->setLayoutHints({.fillWidth = true, .margins = {}});
        row->setSpacing(8);
        row->setMargins({2, 0, 2, 0});
        auto *label = row->addChild<ui::Label>(plainLabel(toggleItem->label));
        label->setFontSize(13);
        label->setElide(ui::Label::Elide::Right);
        row->addStretch();
        auto *view = row->addChild<ToggleSwitch>(accent);
        view->setItem(*toggleItem);
        const int32_t id = toggleItem->id;
        view->onClicked = [state = m_state, id] {
            if (state->dbus)
                state->dbus->activate(id);
        };
        toggleViews.emplace_back(id, view);
    }

    std::vector<std::pair<int32_t, ui::Button *>> contentViews;
    for (const auto *content : contents) {
        auto *row = card->addChild<ui::Row>();
        row->setLayoutHints({.fillWidth = true, .margins = {}});
        row->setSpacing(8);
        if (!content->iconName.empty() && !ui::themeIconPath(content->iconName, 16).empty())
            row->addChild<ui::ThemeIcon>(content->iconName, 16);
        const int32_t id = content->id;
        auto *button = row->addChild<ui::Button>(plainLabel(content->label));
        button->setLayoutHints({.fillWidth = true, .margins = {}});
        button->setEnabled(content->enabled);
        button->onClicked = [finish, id] { finish(id); };
        contentViews.emplace_back(id, button);
    }

    auto *footer = card->addChild<ui::Row>();
    footer->setLayoutHints({.fillWidth = true, .margins = {}});
    footer->setSpacing(8);
    auto *open = footer->addChild<PrimaryAction>(plainLabel(primary->label));
    open->setAccent(accent);
    open->setEnabled(primary->enabled);
    open->onClicked = [finish, id = primary->id] { finish(id); };
    footer->addStretch();
    auto *quit = footer->addChild<ui::Button>(plainLabel(secondary->label));
    quit->setEnabled(secondary->enabled);
    quit->onClicked = [finish, id = secondary->id] { finish(id); };

    m_summaryUpdates = dbus->itemChanged.connect(
        [state = m_state, badge, statusId = status->id, readings = std::move(readings),
         seriesViews = std::move(seriesViews), progressViews = std::move(progressViews),
         toggleViews = std::move(toggleViews), contentViews = std::move(contentViews)](int32_t id) {
            const auto *updated = state->dbus ? state->dbus->item(id) : nullptr;
            if (!updated)
                return;
            if (id == statusId)
                badge->setItem(*updated);
            for (const auto &[metricId, view] : readings) {
                if (id == metricId)
                    view->setText(updated->summaryValue);
            }
            for (const auto &[seriesId, view] : seriesViews) {
                if (id == seriesId)
                    view->setSeries(parseSeries(updated->summarySeries));
            }
            for (const auto &[progressId, view] : progressViews) {
                if (id == progressId)
                    view->setItem(*updated);
            }
            for (const auto &[toggleId, view] : toggleViews) {
                if (id == toggleId)
                    view->setItem(*updated);
            }
            for (const auto &[contentId, view] : contentViews) {
                if (id == contentId)
                    view->setText(plainLabel(updated->label));
            }
        });

    m_summaryWindow->onCloseRequested = [finish] { finish(std::nullopt); };
    m_summaryWindow->addShortcut(ui::NoModifier, ui::key::Escape, [finish] { finish(std::nullopt); });
    m_summaryWindow->setContentView(std::move(card));
    m_summaryWindow->show();
    open->setFocus(ui::FocusReason::Other);
    m_state->prepared = false;
    dbus->opened(0);
    return true;
}

bool DBusMenuPopup::isOpen() const
{
    return m_summaryWindow || m_menu->isOpen();
}

void DBusMenuPopup::close()
{
    if (!m_summaryWindow) {
        m_menu->close();
        return;
    }
    m_summaryUpdates.reset();
    m_summaryWindow->onCloseRequested = nullptr;
    m_summaryWindow.reset();
    if (m_state->dbus)
        m_state->dbus->closed(0);
    if (onClosed)
        onClosed();
}

void DBusMenuPopup::detach()
{
    m_state->dbus = nullptr;
}

void DBusMenuPopup::setPrepared()
{
    m_state->prepared = true;
}

std::string DBusMenuPopup::plainLabel(const std::string &label)
{
    std::string text;
    text.reserve(label.size());
    for (size_t i = 0; i < label.size(); ++i) {
        if (label[i] == '_') {
            if (i + 1 < label.size() && label[i + 1] == '_') {
                text += '_';
                ++i;
            }
            continue;
        }
        text += label[i];
    }
    return text;
}

void DBusMenuPopup::wire(const std::shared_ptr<State> &state, ui::Menu &menu, int32_t id)
{
    ui::Menu *target = &menu;
    // The exporter fills the menu on aboutToShow, and the
    // rows show what has arrived so far.
    const bool root = id == (state->owner ? state->owner->m_id : -1);
    auto changes = std::make_shared<base::Subscription>();
    menu.onAboutToShow = [state, target, changes, id, root] {
        if (!state->dbus)
            return;
        if (root && state->prepared) {
            state->prepared = false;
            state->dbus->opened(id);
        } else {
            state->dbus->aboutToShow(id);
        }
        auto rows = fill(state, *target, id);
        *changes = state->dbus->itemChanged.connect([state, target, rows = std::move(rows)](int32_t id) {
            if (!state->dbus || !target->isOpen())
                return;
            const auto row = std::find(rows.begin(), rows.end(), id);
            const auto *item = state->dbus->item(id);
            if (row != rows.end() && item && !item->separator)
                target->setItemText(size_t(row - rows.begin()), plainLabel(item->label));
        });
    };
    menu.onClosed = [state, changes, id, root] {
        changes->reset();
        if (!state->dbus)
            return;
        state->dbus->closed(id);
        if (root && state->owner && state->owner->onClosed)
            state->owner->onClosed();
    };
}

std::vector<int32_t> DBusMenuPopup::fill(const std::shared_ptr<State> &state, ui::Menu &menu, int32_t id)
{
    menu.clear();
    DBusMenu *dbus = state->dbus;
    const DBusMenuItem *parent = dbus ? dbus->item(id) : nullptr;
    if (!parent)
        return {};

    std::vector<const DBusMenuItem *> rows;
    for (int32_t childId : parent->children) {
        const DBusMenuItem *child = dbus->item(childId);
        if (!child || !child->visible)
            continue;
        // A separator is only worth a line between two entries.
        if (child->separator && (rows.empty() || rows.back()->separator))
            continue;
        rows.push_back(child);
    }
    while (!rows.empty() && rows.back()->separator)
        rows.pop_back();

    // Rows are counted as the menu counts them, separators included.
    std::vector<int32_t> ids;
    ids.reserve(rows.size());
    size_t index = 0;
    for (const DBusMenuItem *row : rows) {
        ids.push_back(row->id);
        if (row->separator) {
            menu.addSeparator();
            ++index;
            continue;
        }
        const std::string text = plainLabel(row->label);
        if (row->hasSubmenu || !row->children.empty()) {
            wire(state, *menu.addSubmenu(text), row->id);
            // Its rows ready for when it opens.
            if (!row->childrenLoaded)
                dbus->refresh(row->id);
        } else {
            const int32_t rowId = row->id;
            menu.addItem(text, [state, rowId] {
                if (state->dbus)
                    state->dbus->activate(rowId);
            });
        }
        menu.setItemEnabled(index, row->enabled);
        menu.setItemChecked(index, row->toggle != DBusMenuItem::Toggle::None && row->toggleState == 1);
        // A name the theme has; a picture of the exporter's own is not shown.
        if (!row->iconName.empty() && !ui::themeIconPath(row->iconName, 22).empty())
            menu.setItemIcon(index, row->iconName);
        ++index;
    }
    return ids;
}

} // namespace bayu::shell
