// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/dock/dock_window_list.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "shell/dock/dock.h"
#include "shell/dock/dock_window.h"
#include "shell/shell_data.h"
#include "shell/shell_host.h"
#include "shell/shell_window.h"
#include "ui/bubble_shape.h"
#include "ui/embedded_window.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "ui/view.h"
#include "ui/window.h"

namespace bayu::shell {

namespace {

constexpr double kRowHeight = 30;
constexpr double kPadding = 6;
constexpr double kMarker = 12;
constexpr double kMinimumWidth = 220;
constexpr double kMaximumWidth = 380;

} // namespace

// The list as a whole: hovering it, anywhere inside it, keeps the dock from
// giving it up while the pointer crosses from the icon.
class DockWindowList::Content final : public ui::View
{
public:
    Content() { setTracksHover(true); }

    std::function<void(bool)> onHoverChanged;

protected:
    void hoverChanged() override
    {
        if (onHoverChanged)
            onHoverChanged(isHovered());
    }
};

class DockWindowList::Row final : public ui::View
{
public:
    Row(uint64_t id, std::string title, bool active, std::function<void(uint64_t)> activate)
        : m_id(id)
        , m_active(active)
        , m_activate(std::move(activate))
    {
        setTracksHover(true);
        m_label = addChild<ui::Label>(std::move(title));
        m_label->setFontSize(ui::Theme::current().fontSize());
        m_label->setWeight(active ? 600 : 400);
        m_label->setElide(ui::Label::Elide::Right);
    }

    ui::Label *label() const { return m_label; }

    bool acceptsPointer() const override { return true; }

protected:
    void layout() override
    {
        const ui::SizeF hint = m_label->sizeHint();
        m_label->setGeometry({kMarker + kPadding, (geometry().height - hint.height) / 2,
                              std::max(0.0, geometry().width - kMarker - 2 * kPadding),
                              hint.height});
    }

    void paint(ui::Painter &painter) override
    {
        const ui::Theme &theme = ui::Theme::current();
        if (m_hovered)
            painter.fillRoundedRect(localRect().adjusted(2, 1, -2, -1), theme.smallRadius,
                                    theme.highlight.withAlpha(0.16));
        if (m_active)
            painter.fillRoundedRect({kPadding, (geometry().height - 6) / 2, 3, 6}, 1.5,
                                    theme.highlight);
    }

    void pointerEnter() override
    {
        m_hovered = true;
        requestPaint();
    }

    void pointerLeave() override
    {
        m_hovered = false;
        requestPaint();
    }

    void pointerRelease(const ui::PointerEvent &event) override
    {
        if (event.button == ui::MouseButton::Left && m_activate)
            m_activate(m_id);
    }

private:
    uint64_t m_id;
    bool m_active;
    bool m_hovered = false;
    std::function<void(uint64_t)> m_activate;
    ui::Label *m_label = nullptr;
};

DockWindowList::DockWindowList(DockWindow *dock, Shell *shell)
    : m_dock(dock)
    , m_shell(shell)
{
}

DockWindowList::~DockWindowList()
{
    m_window.reset();
}

bool DockWindowList::isShown() const
{
    return m_window && !m_window->isHidden();
}

void DockWindowList::hide()
{
    if (m_window)
        m_window->hide();
}

bool DockWindowList::containsPointer(const base::PointF &pointer) const
{
    return m_window && !m_window->isHidden() && m_globalRect.contains(pointer);
}

void DockWindowList::pointerEntered()
{
    if (onPointerEntered)
        onPointerEntered();
}

void DockWindowList::pointerLeft()
{
    if (onPointerLeft)
        onPointerLeft();
}

void DockWindowList::rebuild(const std::vector<DockModel::WindowInfo> &windows, double *textWidth)
{
    while (!m_content->children().empty())
        m_content->takeChild(m_content->children().back().get());
    m_rows.clear();

    for (const DockModel::WindowInfo &window : windows) {
        const auto callback = m_activate;
        Row *row = m_content->addChild<Row>(window.id, window.title, window.active, callback);
        m_rows.push_back(row);
        *textWidth = std::max(*textWidth, row->label()->sizeHint().width);
    }
}

void DockWindowList::show(const std::vector<DockModel::WindowInfo> &windows,
                          const base::PointF &target, std::function<void(uint64_t)> activate)
{
    if (windows.empty()) {
        hide();
        return;
    }
    m_activate = std::move(activate);

    if (!m_content) {
        auto content = std::make_unique<Content>();
        m_content = content.get();
        m_content->setTextLayoutMode(m_dock->window()->window()->textLayoutMode());
        m_content->onHoverChanged = [this](bool hovered) {
            if (hovered)
                pointerEntered();
            else
                pointerLeft();
        };
        m_contentStorage = std::move(content);
    }

    double textWidth = 0;
    rebuild(windows, &textWidth);
    const double width = std::clamp(textWidth + 2 * kPadding + kMarker, kMinimumWidth, kMaximumWidth);
    const double height = windows.size() * kRowHeight + 2 * kPadding;
    for (size_t i = 0; i < m_rows.size(); ++i) {
        m_rows[i]->setGeometry({0, kPadding + double(i) * kRowHeight, width, kRowHeight});
    }

    const ui::Theme &theme = ui::Theme::current();
    const DockSettings::Direction direction = m_dock->dock().settings().direction();
    const bool across = direction != DockSettings::Bottom;
    const base::Rect dock = m_dock->panelRect();
    const base::Rect window = m_dock->window()->geometry();
    const Shell::Output *output = m_shell->output({});
    base::Rect available = output ? m_shell->workArea(*output) : base::Rect();
    available.translate(-window.x(), -window.y());
    const double gap = theme.smallSpacing + 6;
    const auto within = [](double position, double size, double start, double length) {
        return std::round(std::max(start, std::min(position - size / 2, start + length - size)));
    };
    double x = 0;
    double y = 0;
    if (across) {
        x = direction == DockSettings::Left ? dock.x() + dock.width() + gap : dock.x() - gap - width;
        y = within(target.y(), height, available.y(), available.height());
    } else {
        x = within(target.x(), width, available.x(), available.width());
        y = dock.y() - gap - height;
    }
    m_globalRect = {double(window.x()) + x, double(window.y()) + y, width, height};

    ui::PopupPlacement placement;
    placement.anchorRect = {x, y, 1, 1};
    placement.anchor = ui::PopupAnchor::TopLeft;
    placement.gravity = ui::PopupAnchor::BottomRight;
    placement.flipX = placement.flipY = placement.slide = false;
    if (!m_window) {
        m_window = ui::Window::createPopup(m_dock->window()->window(), placement, false);
        m_window->setContentView(std::move(m_contentStorage));
        m_window->onCloseRequested = [this] { hide(); };
    } else {
        m_window->setPopupPlacement(placement);
    }
    m_window->resize({width, height});
    m_window->show();
    // A reused surface kept its hover state from the last time; work it out
    // afresh for where the pointer is now.
    m_content->setTracksHover(false);
    m_content->setTracksHover(true);
    updateGlass();
}

void DockWindowList::updateGlass()
{
    if (!m_window)
        return;
    ShellWindow *popup =
            m_shell->host()->windowFor(static_cast<ui::EmbeddedWindow *>(m_window.get()));
    if (!popup)
        return;
    const ui::Theme &theme = ui::Theme::current();
    const ui::SizeF size = m_window->size();
    const render::GlassParams glass = theme.darkMode ? popupGlass(0.17, 0.17, 0.19, 0.6)
                                                     : popupGlass(1, 1, 1, 0.6);
    ui::BubbleShape bubble;
    bubble.width = size.width;
    bubble.height = size.height;
    bubble.radius = theme.mediumRadius;
    bubble.continuousCorners = true;
    bubble.arrowEdge = ui::BubbleShape::Edge::None;
    popup->setBackgroundBlur({0, 0, base::roundToInt(size.width), base::roundToInt(size.height)},
                             int(std::lround(std::min(bubble.radius, std::min(bubble.width,
                                                                             bubble.height)
                                                                     / 2))),
                             glass, bubble.path());
}

} // namespace bayu::shell
