// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "core/common.h"
#include "core/standardfolders.h"
#include "model/foldermodel.h"
#include "views/folderpage.h"

#include "base/signal.h"
#include "base/timer.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace bayu::ui {
class HeaderButton;
class Menu;
class Toast;
class Window;
class WindowTabBar;
}

namespace fm {

class FolderWindowRoot;
class PathBar;
class SideBar;

// What a browser window asks of the process: other windows and the dialogs.
class FileManagerHost
{
public:
    virtual ~FileManagerHost() = default;

    // Shown at once; with `from`, at its size rather than the one restored.
    virtual class FolderWindow* openFolderWindow(const FolderPage::Start& start, ui::Window* from) = 0;
    virtual void openFolders(const std::vector<std::string>& paths) = 0;
    virtual void showProperties(const FileItemList& items, ui::Window* parent) = 0;
    // Shares a folder with the network through Samba's user shares.
    virtual void shareFolder(const std::string& path, ui::Window* parent) = 0;
    virtual void showOpenWith(const std::string& url, ui::Window* parent) = 0;
    virtual void confirmDelete(const std::vector<std::string>& urls, ui::Window* parent) = 0;
    virtual void confirmEmptyTrash(ui::Window* parent) = 0;
    virtual void confirmLaunch(const std::string& path, ui::Window* parent) = 0;
    virtual void windowClosed(class FolderWindow* window) = 0;
    // A window on `path` as root, through bayu-admin-mount, which asks for
    // an administrator's password the first time (issue #98).
    virtual void openAsAdministrator(const std::string& path) = 0;
};

// The browser window. The sidebar, the header with back, forward,
// the path bar, search and the options, the tab bar, the search scope and
// trash bars over the pages, which run up under them.
class FolderWindow : public FolderModelHost
{
public:
    // An empty size restores the last window's.
    FolderWindow(FileManagerHost* host, const FolderPage::Start& start, ui::SizeF size = {});
    ~FolderWindow() override;

    ui::Window& window() const { return *m_window; }
    std::string title() const;
    FolderPage* currentPage() const;
    int tabCount() const { return int(m_tabs.size()); }
    int currentTab() const { return m_currentTab; }

    void openTab(const std::string& url);
    void openTabSelecting(const FolderPage::Start& start, int index = -1);
    void closeTab(int index);
    void setCurrentTab(int index);
    void moveTab(int from, int to);
    void show();
    void close();

    // FolderModelHost.
    void openFolders(const std::vector<std::string>& paths) override;
    void showProperties(const FileItemList& items) override;
    void showShare(const FileItemList& items) override;
    void showOpenWith(const std::string& url) override;
    void confirmDelete(const std::vector<std::string>& urls) override;
    void confirmEmptyTrash() override;
    void confirmLaunch(const std::string& path) override;
    void notify(const std::string& message) override;

    // The header's height: buttons 32 with 4 above and below.
    static constexpr double kHeaderInset = 40;
    static constexpr double kTabBarHeight = 38;

    // The pages that replace the folder view: This PC and the network
    // locations. Neither is a folder; both keep the sidebar and the bars.
    enum class PlacePage {
        None,
        Computer,
        Network,
    };

    // Shows This PC in the content pane, with the sidebar and bars kept.
    void showComputer();
    // Shows the network locations in the same pane.
    void showNetwork();

private:
    friend class FolderWindowRoot;

    struct Tab
    {
        FolderPage* page;
        std::vector<base::Subscription> subscriptions;
    };

    void insertTab(Tab tab, int index);
    void detachTab(int index, ui::PointF position);
    void adoptTab(FolderWindow* source, int index);
    // Leaves the place page for the folder click handlers below.
    void hidePlacePage();
    // Both pages share one view and one history entry.
    void showPlacePage(PlacePage page);
    void leaveComputer();
    void setIncoming(bool incoming);
    void showTabMenu(int index, ui::PointF position);
    void syncNavigation();
    void updateHeader();
    void retranslate();
    void updateBackground();
    void updateBlur();
    void updateTabBar();
    void showContextMenu(ui::PointF position);
    void showOptionsMenu();
    double headerHeight() const;
    void addShortcuts();

    FileManagerHost* m_host;
    // Its folders are bayu-admin-mount's, read and written as root.
    bool m_administrator = false;
    std::unique_ptr<ui::Window> m_window;
    FolderWindowRoot* m_root = nullptr;
    SideBar* m_sidebar = nullptr;
    PathBar* m_pathBar = nullptr;
    ui::WindowTabBar* m_tabBar = nullptr;
    ui::HeaderButton* m_back = nullptr;
    ui::HeaderButton* m_forward = nullptr;
    ui::HeaderButton* m_options = nullptr;
    std::vector<Tab> m_tabs;
    int m_currentTab = 0;
    // A tab pulled out into the window it is carried in, kept until the drag
    // ends so that Escape or a drop back here puts it back as it was.
    std::optional<Tab> m_detachedTab;
    int m_detachedIndex = -1;
    FolderWindow* m_detachedWindow = nullptr;
    bool m_detaching = false;
    bool m_incoming = false;
    bool m_closed = false;
    std::unique_ptr<ui::Menu> m_menu;
    std::unique_ptr<ui::Toast> m_toast;
    std::unique_ptr<class ArchiveProgressDialog> m_archiveDialog;
    // This PC or Jaringan, embedded in the pages area while it is shown.
    class ComputerView* m_computer = nullptr;
    PlacePage m_placePage = PlacePage::None;
    // The folder the place page was opened from, for Back.
    std::string m_computerReturnUrl;
    // Forward returns to the page that was last left, if any.
    PlacePage m_forwardPlacePage = PlacePage::None;
    std::vector<base::Subscription> m_pageSubscriptions;
    std::vector<base::Subscription> m_subscriptions;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace fm
