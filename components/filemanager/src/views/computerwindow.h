// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "core/common.h"

#include "base/signal.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace bayu::ui {
class Window;
}

namespace fm {

class PlacesModel;

// This PC in a window of its own: the disks and the phones each as a card,
// with what it holds and how much of that is free, and an eject button where
// one goes. A card opens its folder, mounts its disk or unlocks it.
class ComputerWindow
{
public:
    explicit ComputerWindow(PlacesModel& places);
    ~ComputerWindow();

    ComputerWindow(const ComputerWindow&) = delete;
    ComputerWindow& operator=(const ComputerWindow&) = delete;

    void show();
    // Goes once the event being handled is over.
    void close();
    // The window, for tests and captures.
    ui::Window* window() const { return m_window.get(); }

    // The folder a card leads to.
    std::function<void(const std::string& path)> onOpen;
    std::function<void()> onClosed;

private:
    class Root;

    std::unique_ptr<ui::Window> m_window;
    Root* m_root = nullptr;
    PlacesModel& m_places;
    std::vector<base::Subscription> m_subscriptions;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    bool m_closed = false;
};

} // namespace fm
