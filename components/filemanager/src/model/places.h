// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "core/common.h"

#include "base/dbus.h"
#include "base/signal.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace bayu::files {
class VolumeManager;
struct Volume;
}

namespace fm {

// The row above the disks, which shows them as cards instead of a folder.
inline constexpr const char* kComputerUrl = "computer:///";
// The row under Computer: the servers and the way to add one. Neither is a
// folder; the sidebar and FolderWindow intercept both.
inline constexpr const char* kNetworkUrl = "network-hub:///";
inline constexpr const char* kAddNetworkUrl = "network-add:///";

// PlacesModel: the sidebar's rows. Favourites (kept in filemanager.conf
// [Sidebar] favorites), the trash, Computer with its drives and shared
// folders, Jaringan with the servers bayu-mountd serves, and the removable
// disks under Locations.
class PlacesModel
{
public:
    struct Place
    {
        std::string name;
        std::string iconName;
        // file:// or trash:///; empty for a disk that is not mounted.
        std::string url;
        std::string category;
        // A disk's UDisks object path, or a mount's URL; empty for a folder.
        std::string udi;
        bool opticalDisc = false;
        bool canEject = false;
        bool hasFilesystem = false;
        // An encrypted disk that takes a passphrase before it can be mounted.
        bool locked = false;
        bool accessible = false;
        // A row nested under another one, by that row's URL, one level in.
        std::string parent;
        int depth = 0;
        // Computer and Jaringan: the rows they hold, folded away or not.
        bool expandable = false;
        bool expanded = false;

        bool isDevice() const { return !udi.empty(); }
        bool setupNeeded() const { return (hasFilesystem || locked) && !accessible; }
        // A local path, or the URL for the trash.
        std::string path() const;
        // The name shown: "Computer" for the root folder.
        std::string displayName() const;
    };

    // Disks from UDisks2 on the system bus unless another bus is given, or
    // none (tests). filemanager.conf unless another settings file is given
    // (tests).
    explicit PlacesModel(bool volumes = true, std::string settingsFile = {},
                         base::dbus::Connection* volumeBus = nullptr);
    ~PlacesModel();

    // The rows as the sidebar sees them: folded-away rows are not there.
    int count() const { return int(m_visible.size()); }
    const Place& at(int row) const { return m_items[m_visible[size_t(row)]]; }
    // Folds Computer or Jaringan open or shut.
    void setExpanded(const std::string& url, bool expanded);
    // The standard folders' and the trash's names in the language of now.
    void retranslate();
    int favoriteCount() const;

    bool canAddFavorites(const std::vector<std::string>& urls) const;
    bool addFavorites(const std::vector<std::string>& urls, int before);
    bool moveFavorite(int from, int before);
    bool canDropInto(const std::vector<std::string>& urls, int row, uint32_t action) const;
    bool dropInto(const std::vector<std::string>& urls, int row, uint32_t action);
    void removeFavorite(int row);

    // Asks the mounts again: servers come and go while the page is open.
    void reloadMounts() { syncMounts(); }

    // A locked disk asks for its passphrase through passphraseRequested.
    void requestSetup(int row);
    void requestEject(int row);
    void requestTeardown(int row);

    std::vector<std::string> recentServers() const;
    void removeRecentServer(const std::string& address);
    // Connects to a server, asking through passwordRequested and hostKeyRequested.
    void connectToServer(const std::string& address);
    void answerPassword(const std::string& address, const std::string& user, const std::string& domain,
                        const std::string& password, bool anonymous, bool remember);
    void acceptHostKey(const std::string& address, const std::string& fingerprint);
    void cancelConnection(const std::string& address);
    // Unlocks the encrypted disk and mounts it; a wrong passphrase asks again.
    void answerPassphrase(const std::string& udi, const std::string& passphrase);

    base::Signal<> changed;
    base::Signal<> favoritesChanged;
    base::Signal<std::string> deviceSetupDone;
    base::Signal<std::string> deviceOperationFailed;
    base::Signal<> recentServersChanged;
    // address, user, domain, needsDomain, anonymousAllowed, retry
    base::Signal<std::string, std::string, std::string, bool, bool, bool> passwordRequested;
    // address, fingerprint, changed
    base::Signal<std::string, std::string, bool> hostKeyRequested;
    // udi, name, retry
    base::Signal<std::string, std::string, bool> passphraseRequested;

private:
    std::string m_settingsFile;

    void saveFavorites();
    void syncMounts();
    void insertLocation(Place place, const std::string& category);
    void mountLocation(const std::string& address);
    void addRecentServer(const std::string& address);
    void deviceAdded(const std::string& id);
    void deviceRemoved(const std::string& id);
    void setVolume(Place& place, const files::Volume& volume);
    void unmountLocation(const std::string& id);

    std::vector<Place> m_items;
    // The rows after folding: indices into m_items, children after parent.
    std::vector<size_t> m_visible;
    void rebuildVisible();
    // Rebuilds the rows and tells the sidebar; every change goes through it.
    void notifyChanged();
    std::unique_ptr<files::VolumeManager> m_volumes;
    std::map<std::string, base::dbus::VariantMap> m_connecting;
    std::vector<base::Subscription> m_subscriptions;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace fm
