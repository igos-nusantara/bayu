// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "core/common.h"

#include "base/signal.h"
#include "ui/view.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace bayu::ui {
class Button;
class ConfirmDialog;
class DialogWindow;
class Label;
class ScrollView;
}

namespace fm {

class ConnectServerDialog;
class DriveList;
class PlacesModel;

// Embedded pages rendered inside FolderWindow's content pane.
//
// Page::Computer ("computer:///") is this machine: Perangkat & Drive,
// Perangkat Portabel, and Berbagi File Jaringan.
// Page::Network ("network:///") is other machines: the servers bayu-mountd
// serves and the saved ones, with "+ Tambah Koneksi Jaringan".
// The two are separate routes: the page decides what is built, and the
// sidebar's selection and the path bar's crumb follow it. Errors never leave
// this view or reset active paths to trash:/.
class ComputerView : public ui::View
{
public:
    enum class Page {
        Computer,
        Network,
    };

    explicit ComputerView(PlacesModel& places);
    ~ComputerView() override;

    // The page shown: the drives, or the network locations.
    void setPage(Page page);
    Page page() const { return m_page; }

    ComputerView(const ComputerView&) = delete;
    ComputerView& operator=(const ComputerView&) = delete;

    void setHeaderHeight(double height);
    void refresh();
    // "+ Tambah Koneksi Jaringan", for the sidebar's row that opens this page.
    void startAddNetwork();

    // The local folder path a card leads to (never called on mount error).
    std::function<void(const std::string& path)> onOpen;
    std::function<void(const std::string& path)> onOpenInNewTab;
    std::function<void(const std::string& path)> onOpenInNewWindow;

protected:
    void layout() override;
    void paint(ui::Painter& painter) override;

private:
    void buildList();
    void askPrivatePassword();
    void showError(const std::string& title, const std::string& message);

    PlacesModel& m_places;
    Page m_page = Page::Computer;
    ui::Button* m_refresh = nullptr;
    ui::ScrollView* m_scroll = nullptr;
    DriveList* m_list = nullptr;
    double m_headerHeight = 0;

    std::unique_ptr<ConnectServerDialog> m_connectDialog;
    std::unique_ptr<ui::DialogWindow> m_passwordDialog;
    std::unique_ptr<ui::ConfirmDialog> m_errorDialog;
    std::vector<base::Subscription> m_subscriptions;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace fm
