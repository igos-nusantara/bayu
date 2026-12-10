// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_DOCK_DOCK_WINDOW_LIST_H_
#define BAYU_SHELL_DOCK_DOCK_WINDOW_LIST_H_

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "base/geometry.h"
#include "shell/dock/dock_model.h"

namespace bayu::ui {
class Window;
} // namespace bayu::ui

namespace bayu::shell {

class DockWindow;
class Shell;

// The dock's window list: a popup above the icon naming every window the
// application has open, the active one marked, so a click goes straight to a
// window instead of cycling through the rest. Unlike a menu it does not grab
// the pointer: leaving the icon for the list keeps it open, and clicking
// anywhere else carries on into the window below.
class DockWindowList
{
public:
    DockWindowList(DockWindow *dock, Shell *shell);
    ~DockWindowList();

    // `target`: the icon's centre in the dock window's coordinates.
    // `activate` runs with the window a row chose.
    void show(const std::vector<DockModel::WindowInfo> &windows, const base::PointF &target,
              std::function<void(uint64_t)> activate);
    void hide();
    bool isShown() const;
    // True when `pointer`, on the screen, is over the list.
    bool containsPointer(const base::PointF &pointer) const;

    // The pointer is over the list, not merely passing under it.
    void pointerEntered();
    void pointerLeft();

    // The dock's hover timers: entering keeps the list open, leaving gives it
    // up after a moment, so crossing the gap to the list does not close it.
    std::function<void()> onPointerEntered;
    std::function<void()> onPointerLeft;

private:
    class Row;
    class Content;

    void rebuild(const std::vector<DockModel::WindowInfo> &windows, double *textWidth);
    void updateGlass();

    DockWindow *m_dock;
    Shell *m_shell;
    std::unique_ptr<ui::Window> m_window;
    std::unique_ptr<Content> m_contentStorage;
    Content *m_content = nullptr;
    std::vector<Row *> m_rows;
    std::function<void(uint64_t)> m_activate;
    // Where the list sits on the screen, to tell whether the pointer is on it.
    base::RectF m_globalRect;
};

} // namespace bayu::shell

#endif // BAYU_SHELL_DOCK_DOCK_WINDOW_LIST_H_
