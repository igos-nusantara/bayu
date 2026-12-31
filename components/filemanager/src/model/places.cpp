// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "model/places.h"
#include "core/config.h"
#include "core/mounts.h"
#include "core/preferences.h"
#include "core/standardfolders.h"
#include "ops/operations.h"

#include "base/i18n.h"
#include "base/paths.h"
#include "base/settings.h"
#include "base/strings.h"
#include "base/url.h"
#include "ui/drag.h"

#include "bayu/files/file_item.h"
#include "bayu/files/volume_manager.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

namespace fm {

using base::dbus::Variant;
using base::dbus::VariantMap;
using bayu::base::paths::UserDirectory;
using bayu::i18n::format;
using bayu::i18n::tr;
using bayu::i18n::trNoop;

static constexpr const char* kFavorites = trNoop("Favorites");
static constexpr const char* kLocations = trNoop("Locations");
static constexpr const char* kInternalDrives = trNoop("Internal Drives");
static constexpr const char* kNetwork = trNoop("Network");

static std::string settingsPath()
{
    return settingsFile();
}

static bool isDirectory(const std::string& path)
{
    struct stat st;
    return ::stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

static PlacesModel::Place folderPlace(const std::string& path)
{
    PlacesModel::Place place;
    const std::string standard = standardFolderName(path);
    place.name = standard.empty() ? fileName(path) : standard;
    place.url = base::url::fromLocalFile(path);
    const std::string icon = files::standardFolderIconName(path);
    place.iconName = icon.empty() ? "folder" : icon;
    return place;
}

// Phones and servers have URLs for ids; disks have UDisks object paths.
static bool isMountId(const std::string& id)
{
    return id.find("://") != std::string::npos;
}

std::string PlacesModel::Place::path() const
{
    if (url.empty())
        return {};
    if (const auto local = base::url::toLocalFile(url))
        return *local;
    return url;
}

std::string PlacesModel::Place::displayName() const
{
    return path() == "/" && parent.empty() ? std::string(tr("Computer")) : name;
}

PlacesModel::PlacesModel(bool volumes, std::string settingsFile, base::dbus::Connection* volumeBus)
    : m_settingsFile(settingsFile.empty() ? settingsPath() : std::move(settingsFile))
{
    using base::paths::userDirectory;
    const std::vector<std::pair<std::string, std::string>> defaults = {
        {homePath(), "folder-home"},
        {userDirectory(UserDirectory::Desktop), "folder-desktop"},
        {userDirectory(UserDirectory::Documents), "folder-documents"},
        {userDirectory(UserDirectory::Downloads), "folder-download"},
        {userDirectory(UserDirectory::Music), "folder-music"},
        {userDirectory(UserDirectory::Pictures), "folder-picture"},
        {userDirectory(UserDirectory::Videos), "folder-video"},
    };
    std::vector<Place> standard;
    for (const auto& [path, icon] : defaults) {
        if (path.empty() || !isDirectory(path))
            continue;
        Place place;
        place.name = standardFolderName(path);
        place.url = base::url::fromLocalFile(path);
        place.iconName = icon;
        standard.push_back(place);
    }
    // Android's shared storage, under lapis' data, which Android's users own:
    // it opens as an administrator (issue #98).
    if (const std::string data = homePath() + "/.local/share/lapis/data"; isDirectory(data)) {
        Place place;
        place.name = tr("Android");
        place.url = base::url::fromLocalFile(data + "/media/0");
        place.iconName = "phone";
        standard.push_back(place);
    }

    base::Settings settings(m_settingsFile);
    if (settings.contains("Sidebar/favorites")) {
        for (const std::string& entry : settings.stringListValue("Sidebar/favorites")) {
            const auto local = base::url::toLocalFile(entry);
            if (!local)
                continue;
            const auto known = std::find_if(standard.begin(), standard.end(),
                                            [&entry](const Place& place) { return place.url == entry; });
            m_items.push_back(known != standard.end() ? *known : folderPlace(*local));
        }
    } else {
        m_items = standard;
    }
    for (Place& place : m_items)
        place.category = kFavorites;

    if (volumes) {
        m_volumes = volumeBus ? std::make_unique<files::VolumeManager>(volumeBus)
                              : std::make_unique<files::VolumeManager>();
        m_subscriptions.push_back(m_volumes->volumeAdded.connect([this](const std::string& id) { deviceAdded(id); }));
        m_subscriptions.push_back(
                m_volumes->volumeRemoved.connect([this](const std::string& id) { deviceRemoved(id); }));
        m_subscriptions.push_back(m_volumes->volumeChanged.connect([this](const std::string& id) { deviceAdded(id); }));
        m_subscriptions.push_back(m_volumes->operationFinished.connect(
                [this](const std::string& id, const std::string& operation, const std::string& path) {
                    if ((operation != "mount" && operation != "unlock") || path.empty())
                        return;
                    for (Place& place : m_items) {
                        if (place.udi != id)
                            continue;
                        files::Volume volume = m_volumes->volume(id);
                        volume.mountPoints = {path};
                        setVolume(place, volume);
                        notifyChanged();
                        deviceSetupDone.emit(path);
                        break;
                    }
                }));
        m_subscriptions.push_back(m_volumes->operationFailed.connect(
                [this](const std::string& id, const std::string& op, const std::string& message) {
                    const std::string msg = message.empty()
                            ? format(tr("Operation “{op}” failed for “{id}”."), {{"op", op}, {"id", id}})
                            : message;
                    std::fprintf(stderr, "bayu-filemanager: volume %s %s failed: %s\n", id.c_str(), op.c_str(),
                                 msg.c_str());
                    deviceOperationFailed.emit(msg);
                }));
        m_subscriptions.push_back(m_volumes->passphraseRejected.connect([this](const std::string& id) {
            passphraseRequested.emit(id, m_volumes->volume(id).name, true);
        }));
    }

    Place trash;
    trash.name = tr("Trash");
    trash.url = "trash:///";
    trash.iconName = "user-trash";
    m_items.push_back(trash);

    m_subscriptions.push_back(MountsClient::instance().mountsChanged.connect([this] { syncMounts(); }));
    // This PC, at the top of the locations: the disks as cards.
    Place computer;
    computer.name = tr("Computer");
    computer.url = kComputerUrl;
    computer.iconName = "computer";
    computer.expandable = true;
    computer.expanded = false;
    insertLocation(computer, kLocations);

    // What Computer holds: the system folders, the two shared folders, and
    // later the disks themselves as UDisks reports them.
    const auto addChild = [this](const char* name, const char* path, const char* icon, const char* parent) {
        Place child;
        child.name = tr(name);
        child.url = base::url::fromLocalFile(path);
        child.iconName = icon;
        child.category = kLocations;
        child.parent = parent;
        child.depth = 1;
        m_items.push_back(std::move(child));
    };
    addChild("Sistem (/)", "/", "drive-harddisk", kComputerUrl);
    const char* home = std::getenv("HOME");
    if (home && std::string(home) != "/")
        addChild("Beranda", home, "folder-home", kComputerUrl);
    if (::access("/boot", R_OK | X_OK) == 0)
        addChild("Boot", "/boot", "drive-harddisk", kComputerUrl);
    addChild("Publik", "/srv/bayu-share/publik", "folder-publicshare", kComputerUrl);
    addChild("Private", "/srv/bayu-share/private", "folder", kComputerUrl);

    // Jaringan: the servers, after Computer's own rows, and the way to add one.
    Place network;
    network.name = tr("Jaringan");
    network.url = kNetworkUrl;
    network.iconName = "folder-remote";
    network.category = kLocations;
    network.expandable = true;
    network.expanded = false;
    m_items.push_back(std::move(network));

    Place addNetwork;
    addNetwork.name = tr("Tambah Koneksi Jaringan");
    addNetwork.url = kAddNetworkUrl;
    addNetwork.iconName = "list-add";
    addNetwork.category = kLocations;
    addNetwork.parent = kNetworkUrl;
    addNetwork.depth = 1;
    m_items.push_back(std::move(addNetwork));

    syncMounts();
    if (m_volumes) {
        for (const files::Volume& volume : m_volumes->volumes())
            deviceAdded(volume.id);
    }
    rebuildVisible();
}

PlacesModel::~PlacesModel()
{
    *m_alive = false;
}

void PlacesModel::retranslate()
{
    for (Place& place : m_items) {
        if (place.isDevice())
            continue;
        if (place.url == "trash:///") {
            place.name = tr("Trash");
            continue;
        }
        if (place.url == kComputerUrl) {
            place.name = tr("Computer");
            continue;
        }
        if (place.url == kNetworkUrl) {
            place.name = tr("Jaringan");
            continue;
        }
        if (place.url == kAddNetworkUrl) {
            place.name = tr("Tambah Koneksi Jaringan");
            continue;
        }
        const std::string standard = standardFolderName(place.path());
        if (!standard.empty())
            place.name = standard;
    }
    notifyChanged();
}

void PlacesModel::rebuildVisible()
{
    m_visible.clear();
    for (size_t i = 0; i < m_items.size(); ++i) {
        const Place& place = m_items[i];
        if (!place.parent.empty()) {
            // A child shows only while its parent is there and open.
            const auto parent = std::find_if(m_items.begin(), m_items.end(), [&place](const Place& existing) {
                return existing.url == place.parent;
            });
            if (parent == m_items.end() || !parent->expanded)
                continue;
        }
        m_visible.push_back(i);
    }
}

void PlacesModel::notifyChanged()
{
    rebuildVisible();
    changed.emit();
}

void PlacesModel::setExpanded(const std::string& url, bool expanded)
{
    for (Place& place : m_items) {
        if (place.url == url && place.expandable && place.expanded != expanded) {
            place.expanded = expanded;
            notifyChanged();
            return;
        }
    }
}

void PlacesModel::setVolume(Place& place, const files::Volume& volume)
{
    place.udi = volume.id;
    place.name = volume.name;
    place.iconName = volume.icon;
    place.opticalDisc = volume.optical;
    place.canEject = volume.ejectable || volume.canPowerOff;
    place.hasFilesystem = volume.filesystem;
    place.locked = volume.locked();
    place.accessible = !volume.mountPoints.empty();
    place.url = place.accessible ? base::url::fromLocalFile(volume.mountPoints.front()) : std::string();
}

int PlacesModel::favoriteCount() const
{
    int count = 0;
    while (count < int(m_items.size()) && m_items[size_t(count)].category == kFavorites)
        ++count;
    return count;
}

void PlacesModel::syncMounts()
{
    std::set<std::string> present;
    for (const MountsClient::Mount& mount : MountsClient::instance().mounts()) {
        present.insert(mount.id);
        files::Volume volume;
        volume.id = mount.id;
        volume.name = mount.name;
        volume.icon = mount.icon;
        volume.filesystem = true;
        volume.ejectable = mount.device;
        if (!mount.path.empty())
            volume.mountPoints = {mount.path};

        const auto existing = std::find_if(m_items.begin(), m_items.end(),
                                           [&mount](const Place& place) { return place.udi == mount.id; });
        if (existing != m_items.end()) {
            setVolume(*existing, volume);
            continue;
        }
        Place place;
        setVolume(place, volume);
        // Servers sit under Jaringan; this machine's disks under Computer.
        if (mount.network) {
            place.parent = kNetworkUrl;
            place.depth = 1;
        }
        insertLocation(place, mount.network ? kNetwork : kLocations);
    }

    std::erase_if(m_items, [&present](const Place& place) {
        return isMountId(place.udi) && !present.contains(place.udi);
    });
    notifyChanged();
}

// Sections need their rows together: Locations, then Internal Drives, then Network.
static int sectionOrder(const std::string& category)
{
    if (category == kNetwork)
        return 3;
    if (category == kInternalDrives)
        return 2;
    return category == kLocations ? 1 : 0;
}

void PlacesModel::insertLocation(Place place, const std::string& category)
{
    place.category = category;
    const int order = sectionOrder(category);
    // After the last row of the same section, so the section's rows stay
    // together and a child follows its parent.
    auto at = m_items.end();
    for (auto it = m_items.begin(); it != m_items.end(); ++it) {
        if (sectionOrder(it->category) <= order)
            at = it + 1;
    }
    m_items.insert(at, std::move(place));
}

void PlacesModel::deviceAdded(const std::string& id)
{
    const files::Volume volume = m_volumes->volume(id);
    if (!volume.filesystem && !volume.optical && !volume.locked()) {
        deviceRemoved(id);
        return;
    }
    for (Place& place : m_items) {
        if (place.udi == id) {
            setVolume(place, volume);
            notifyChanged();
            return;
        }
    }
    Place place;
    setVolume(place, volume);
    // A disk of this machine is a child of Computer; a stick or a phone keeps
    // its own section in the sidebar.
    if (volume.system) {
        place.parent = kComputerUrl;
        place.depth = 1;
    }
    insertLocation(place, volume.system ? kInternalDrives : kLocations);
    notifyChanged();
}

void PlacesModel::deviceRemoved(const std::string& id)
{
    const size_t before = m_items.size();
    std::erase_if(m_items, [&id](const Place& place) { return place.udi == id; });
    if (m_items.size() != before)
        notifyChanged();
}

std::vector<std::string> PlacesModel::recentServers() const
{
    return Preferences::instance().recentServers();
}

void PlacesModel::addRecentServer(const std::string& address)
{
    Preferences::instance().addRecentServer(address);
    recentServersChanged.emit();
}

void PlacesModel::removeRecentServer(const std::string& address)
{
    std::vector<std::string> servers = recentServers();
    if (std::erase(servers, address) == 0)
        return;
    base::Settings settings(m_settingsFile);
    settings.setValue("Network/recentServers", servers);
    settings.sync();
    recentServersChanged.emit();
}

void PlacesModel::connectToServer(const std::string& address)
{
    const std::string location = MountsClient::normalizedAddress(address);
    if (location.empty()) {
        deviceOperationFailed.emit(format(tr("“{address}” is not a server address. Enter one such as "
                                             "smb://server/share or sftp://user@server."),
                                          {{"address", base::strings::trimmed(address)}}));
        return;
    }
    m_connecting[location] = {};
    mountLocation(location);
}

void PlacesModel::mountLocation(const std::string& address)
{
    MountsClient::instance().requestMount(
            address, m_connecting[address],
            [this, alive = m_alive, address](const std::string& status, const VariantMap& details) {
                if (!*alive || !m_connecting.contains(address))
                    return;
                const auto text = [&details](const char* key) {
                    const auto found = details.find(key);
                    return found != details.end() ? found->second.value<std::string>() : std::string();
                };
                const auto flag = [&details](const char* key) {
                    const auto found = details.find(key);
                    return found != details.end() && found->second.value<bool>();
                };
                if (status == "password") {
                    passwordRequested.emit(address, text("user"), text("domain"), flag("needsDomain"),
                                           flag("anonymousAllowed"), flag("retry"));
                    return;
                }
                if (status == "hostkey") {
                    hostKeyRequested.emit(address, text("fingerprint"), flag("changed"));
                    return;
                }
                m_connecting.erase(address);
                if (status == "mounted") {
                    const std::string mp = text("path");
                    if (!mp.empty()) {
                        addRecentServer(address);
                        deviceSetupDone.emit(mp);
                    } else {
                        const std::string msg = tr("The server mounted, but returned an empty path.");
                        std::fprintf(stderr, "bayu-filemanager: mount %s failed: %s\n", address.c_str(), msg.c_str());
                        deviceOperationFailed.emit(msg);
                    }
                } else {
                    const std::string msg = text("message").empty()
                            ? format(tr("Could not connect to “{address}” ({status})."),
                                     {{"address", address}, {"status", status.empty() ? "failed" : status}})
                            : text("message");
                    std::fprintf(stderr, "bayu-filemanager: mount %s failed: %s\n", address.c_str(), msg.c_str());
                    deviceOperationFailed.emit(msg);
                }
            });
}

void PlacesModel::answerPassword(const std::string& address, const std::string& user, const std::string& domain,
                                 const std::string& password, bool anonymous, bool remember)
{
    if (!m_connecting.contains(address))
        return;
    VariantMap& options = m_connecting[address];
    options["user"] = Variant(user);
    options["domain"] = Variant(domain);
    options["password"] = Variant(password);
    options["anonymous"] = Variant(anonymous);
    options["remember"] = Variant(remember);
    mountLocation(address);
}

void PlacesModel::acceptHostKey(const std::string& address, const std::string& fingerprint)
{
    if (!m_connecting.contains(address))
        return;
    m_connecting[address]["hostKey"] = Variant(fingerprint);
    mountLocation(address);
}

void PlacesModel::cancelConnection(const std::string& address)
{
    m_connecting.erase(address);
}

void PlacesModel::answerPassphrase(const std::string& udi, const std::string& passphrase)
{
    if (m_volumes)
        m_volumes->unlock(udi, passphrase);
}

bool PlacesModel::canAddFavorites(const std::vector<std::string>& urls) const
{
    if (urls.empty())
        return false;
    for (const std::string& url : urls) {
        const auto local = base::url::toLocalFile(url);
        if (!local || !isDirectory(*local))
            return false;
    }
    return true;
}

bool PlacesModel::addFavorites(const std::vector<std::string>& urls, int before)
{
    if (before < 0 || before > favoriteCount() || !canAddFavorites(urls))
        return false;
    for (const std::string& input : urls) {
        const std::string path = cleanPath(*base::url::toLocalFile(input));
        const std::string url = base::url::fromLocalFile(path);
        bool duplicate = false;
        for (int row = 0; row < favoriteCount(); ++row)
            duplicate |= m_items[size_t(row)].url == url;
        if (duplicate)
            continue;
        Place place = folderPlace(path);
        place.category = kFavorites;
        m_items.insert(m_items.begin() + before++, place);
    }
    saveFavorites();
    notifyChanged();
    return true;
}

bool PlacesModel::moveFavorite(int from, int before)
{
    const int count = favoriteCount();
    if (from < 0 || from >= count || before < 0 || before > count)
        return false;
    if (before == from || before == from + 1)
        return true;
    Place place = m_items[size_t(from)];
    m_items.erase(m_items.begin() + from);
    m_items.insert(m_items.begin() + (before > from ? before - 1 : before), place);
    saveFavorites();
    notifyChanged();
    return true;
}

bool PlacesModel::canDropInto(const std::vector<std::string>& urls, int row, uint32_t action) const
{
    if (urls.empty() || row < 0 || row >= count())
        return false;
    const Place& place = at(row);
    const bool toTrash = place.url.starts_with("trash:");
    const std::string target = cleanPath(place.path());
    if (!toTrash) {
        if (place.path().empty() || !isDirectory(target) || ::access(target.c_str(), W_OK | X_OK) != 0)
            return false;
    }
    const bool moving = toTrash || action == ui::MoveAction;
    for (const std::string& url : urls) {
        const auto local = base::url::toLocalFile(url);
        if (!local)
            return false;
        if (moving && !files::canMoveStandardFolderTo(files::Url(url), files::Url(place.url)))
            return false;
        if (toTrash)
            continue;
        const std::string source = cleanPath(*local);
        // Into the parent is a no-op; into itself or a descendant impossible.
        if (parentPath(source) == target || target == source || target.starts_with(source + '/'))
            return false;
    }
    return true;
}

bool PlacesModel::dropInto(const std::vector<std::string>& urls, int row, uint32_t action)
{
    if (!canDropInto(urls, row, action))
        return false;
    const Place& place = at(row);
    if (place.url.starts_with("trash:"))
        OperationsClient::instance().trash(urls);
    else if (action == ui::CopyAction)
        OperationsClient::instance().copy(urls, base::url::fromLocalFile(place.path()));
    else
        OperationsClient::instance().move(urls, base::url::fromLocalFile(place.path()));
    return true;
}

void PlacesModel::removeFavorite(int row)
{
    if (row < 0 || row >= favoriteCount())
        return;
    m_items.erase(m_items.begin() + row);
    saveFavorites();
    notifyChanged();
}

void PlacesModel::saveFavorites()
{
    std::vector<std::string> urls;
    for (int row = 0; row < favoriteCount(); ++row)
        urls.push_back(m_items[size_t(row)].url);
    base::Settings settings(m_settingsFile);
    settings.setValue("Sidebar/favorites", urls);
    settings.sync();
    favoritesChanged.emit();
}

void PlacesModel::requestSetup(int row)
{
    if (row < 0 || row >= count() || !at(row).isDevice())
        return;
    const std::string id = at(row).udi;
    if (at(row).locked) {
        passphraseRequested.emit(id, at(row).name, false);
        return;
    }
    if (!isMountId(id)) {
        if (m_volumes)
            m_volumes->mount(id);
        return;
    }
    MountsClient::instance().requestMount(
            id, {}, [this, alive = m_alive, id](const std::string& status, const VariantMap& details) {
                if (!*alive)
                    return;
                const auto found = details.find(status == "mounted" ? "path" : "message");
                const std::string text = found != details.end() ? found->second.value<std::string>() : std::string();
                if (status == "mounted" && !text.empty()) {
                    deviceSetupDone.emit(text);
                } else {
                    const std::string msg = !text.empty()
                            ? text
                            : format(tr("Could not mount “{device}” ({status})."),
                                     {{"device", id}, {"status", status.empty() ? "failed" : status}});
                    std::fprintf(stderr, "bayu-filemanager: mount %s failed: %s\n", id.c_str(), msg.c_str());
                    deviceOperationFailed.emit(msg);
                }
            });
}

void PlacesModel::unmountLocation(const std::string& id)
{
    MountsClient::instance().requestUnmount(id, [this, alive = m_alive](const std::string& error) {
        if (!*alive || error.empty())
            return;
        // fusermount refuses while anything has files open there.
        deviceOperationFailed.emit(error.find("busy") != std::string::npos
                                           ? std::string(tr("It is in use. Close the files open there and try again."))
                                           : error);
    });
}

void PlacesModel::requestEject(int row)
{
    if (row < 0 || row >= count() || !at(row).isDevice())
        return;
    const std::string id = at(row).udi;
    if (isMountId(id))
        unmountLocation(id);
    else if (m_volumes)
        m_volumes->eject(id);
}

void PlacesModel::requestTeardown(int row)
{
    if (row < 0 || row >= count() || !at(row).isDevice())
        return;
    const std::string id = at(row).udi;
    if (isMountId(id))
        unmountLocation(id);
    else if (m_volumes)
        m_volumes->unmount(id);
}

} // namespace fm
