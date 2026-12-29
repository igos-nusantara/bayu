// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/statusbar/dbus_menu_popup.h"

#include <algorithm>

#include "shell/statusbar/dbus_menu.h"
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

constexpr double summaryWidth = 360;
constexpr double summaryRadius = 16;
constexpr double summaryGap = 10;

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

class MetricStrip final : public ui::Row
{
protected:
    void paint(ui::Painter &painter) override
    {
        const bool dark = ui::Theme::current().darkMode;
        painter.fillRoundedRect(localRect(), 14,
            ui::Color::rgb(dark ? 0x35363A : 0xFCFCFE), ui::Corners::Continuous);
    }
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

protected:
    void paint(ui::Painter &painter) override
    {
        if (!isEnabled()) {
            ui::Button::paint(painter);
            return;
        }
        const auto &theme = ui::Theme::current();
        const bool dark = theme.darkMode;
        const uint32_t fill = m_pressed ? (dark ? 0x264465 : 0xAEC8F3)
            : m_hovered ? (dark ? 0x3A618C : 0xBAD2F8) : (dark ? 0x305378 : 0xCBDFFB);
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
};

ui::Label *addMetric(MetricStrip &strip, const DBusMenuItem &item)
{
    auto *column = strip.addChild<ui::Column>();
    column->setLayoutHints({.preferredWidth = 103, .margins = {}});
    column->setSpacing(4);
    auto *caption = column->addChild<ui::Label>(item.summaryTitle);
    caption->setFontSize(12);
    caption->setElide(ui::Label::Elide::Right);
    auto *value = column->addChild<ui::Label>(item.summaryValue);
    value->setFontSize(18);
    value->setWeight(650);
    value->setFontFeatures({{"tnum", 1}});
    value->setElide(ui::Label::Elide::Right);
    return value;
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
    for (int32_t id : dbus->root().children) {
        const auto *item = dbus->item(id);
        if (!item || !item->visible || item->separator || item->hasSubmenu)
            continue;
        if (item->summaryRole == "status")
            status = item;
        else if (item->summaryRole == "metric" && metrics.size() < 3)
            metrics.push_back(item);
        else if (item->summaryRole == "primary")
            primary = item;
        else if (item->summaryRole == "secondary")
            secondary = item;
    }
    if (!status || metrics.size() != 3 || !primary || !secondary)
        return false;

    close();
    ui::PopupPlacement placement;
    placement.anchorRect = anchor;
    placement.offset = {0, 6};
    m_summaryWindow = ui::Window::createPopup(parent, placement, true);
    m_summaryWindow->setBackgroundColor(ui::ColorRecipe(ui::Color::fromArgb(0)));
    m_summaryWindow->setTranslucentSubpixelText(false);
    m_summaryWindow->resize({summaryWidth, 180});
    m_summaryWindow->setFitsContentHeight(true);

    auto card = std::make_unique<SummarySurface>();
    card->setMargins(ui::Margins::all(12));
    card->setSpacing(summaryGap);
    auto *heading = card->addChild<ui::Row>();
    heading->setLayoutHints({.fillWidth = true, .margins = {}});
    heading->setMargins({4, 4, 4, 0});
    heading->setSpacing(8);
    auto *title = heading->addChild<ui::Label>(dbus->root().summaryTitle);
    title->setFontSize(17);
    title->setWeight(650);
    title->setElide(ui::Label::Elide::Right);
    heading->addStretch();
    auto *badge = heading->addChild<StatusPlate>(*status);
    badge->setLayoutHints({.preferredWidth = 148, .margins = {}});

    auto *strip = card->addChild<MetricStrip>();
    strip->setLayoutHints({.fillWidth = true, .margins = {}});
    strip->setMargins({14, 11, 8, 11});
    strip->setSpacing(3);
    std::vector<std::pair<int32_t, ui::Label *>> readings;
    for (const auto *metric : metrics)
        readings.emplace_back(metric->id, addMetric(*strip, *metric));

    auto *footer = card->addChild<ui::Row>();
    footer->setLayoutHints({.fillWidth = true, .margins = {}});
    footer->setSpacing(8);
    auto finish = [state = m_state](std::optional<int32_t> action) {
        ui::Application::instance()->loop().post([state, action] {
            if (!state->owner || !state->owner->summaryWindow())
                return;
            if (state->dbus && action)
                state->dbus->activate(*action);
            state->owner->close();
        });
    };
    auto *open = footer->addChild<PrimaryAction>(plainLabel(primary->label));
    open->setEnabled(primary->enabled);
    open->onClicked = [finish, id = primary->id] { finish(id); };
    footer->addStretch();
    auto *quit = footer->addChild<ui::Button>(plainLabel(secondary->label));
    quit->setEnabled(secondary->enabled);
    quit->onClicked = [finish, id = secondary->id] { finish(id); };

    m_summaryUpdates = dbus->itemChanged.connect(
        [state = m_state, badge, statusId = status->id, readings = std::move(readings)](int32_t id) {
            const auto *updated = state->dbus ? state->dbus->item(id) : nullptr;
            if (!updated)
                return;
            if (id == statusId)
                badge->setItem(*updated);
            for (const auto &[metricId, view] : readings) {
                if (id == metricId)
                    view->setText(updated->summaryValue);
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
