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
class ConfirmDialog;
class Window;
}

namespace fm {

class ConnectServerDialog;
class PlacesModel;

// This PC ("Komputer") window: shows Root (/), all internal mounted & unmounted
// partitions, portable/USB/MTP devices, and Network Locations (active mounts +
// saved servers) with a "+ Tambah Koneksi Jaringan" action. Errors never leave
// this view or reset active paths to trash:/.
class ComputerWindow
{
public:
    explicit ComputerWindow(PlacesModel& places);
    ~ComputerWindow();

    ComputerWindow(const ComputerWindow&) = delete;
    ComputerWindow& operator=(const ComputerWindow&) = delete;

    void show();
    void refresh();
    // Goes once the event being handled is over.
    void close();
    // The window, for tests and captures.
    ui::Window* window() const { return m_window.get(); }

    // The local folder path a card leads to (never called on mount error).
    std::function<void(const std::string& path)> onOpen;
    std::function<void()> onClosed;

private:
    class Root;

    void openAddNetwork();
    void showError(const std::string& title, const std::string& message);

    std::unique_ptr<ui::Window> m_window;
    Root* m_root = nullptr;
    PlacesModel& m_places;
    std::unique_ptr<ConnectServerDialog> m_connectDialog;
    std::unique_ptr<ui::ConfirmDialog> m_errorDialog;
    std::vector<base::Subscription> m_subscriptions;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    bool m_closed = false;
};

} // namespace fm
