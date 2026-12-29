// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "views/computerwindow.h"
#include "core/drives.h"
#include "core/fileitem.h"
#include "core/sharing.h"
#include "dialogs/serverdialogs.h"
#include "model/places.h"
#include "views/style.h"

#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/thread_pool.h"
#include "ui/button.h"
#include "ui/cell_layout.h"
#include "ui/color_provider.h"
#include "ui/dialog_window.h"
#include "ui/icon.h"
#include "ui/label.h"
#include "ui/menu.h"
#include "ui/painter.h"
#include "ui/scroll_view.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "ui/window.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <unistd.h>

using bayu::i18n::format;
using bayu::i18n::tr;
using bayu::ui::rounding::centeredStart;

namespace fm {

static constexpr double kSubHeaderHeight = 40;
static constexpr double kInset = 20;
static constexpr double kGap = 12;
static constexpr double kGroupHeaderHeight = 36;
static constexpr double kGroupGap = 16;
static constexpr double kCardHeight = 96;
static constexpr double kMinimumCard = 270;
static constexpr double kSharingHeight = 132;

static constexpr ui::Color kWarningAmber {234, 179, 8}; // #EAB308

static int rowOf(const PlacesModel& places, const std::string& udi)
{
    if (udi.empty())
        return -1;
    for (int row = 0; row < places.count(); ++row) {
        if (places.at(row).udi == udi)
            return row;
    }
    return -1;
}

static int columnsFor(double width)
{
    const double available = std::max(0.0, width - kInset * 2);
    return std::max(1, int((available + kGap) / (kMinimumCard + kGap)));
}

static double cardWidthFor(double width)
{
    const int columns = columnsFor(width);
    return (width - kInset * 2 - kGap * (columns - 1)) / columns;
}

static std::string hostLabelForNetwork(const std::string& address)
{
    const size_t schemeEnd = address.find("://");
    if (schemeEnd == std::string::npos)
        return address;
    return address.substr(schemeEnd + 3);
}

// One drive, portable device, or network location card.
class DriveCard : public ui::View
{
public:
    DriveCard()
    {
        m_icon = addChild<ui::ThemeIcon>(std::string(), 40);
        m_name = addChild<ui::Label>();
        m_name->setFontSize(13);
        m_name->setWeight(600);
        m_name->setElide(ui::Label::Elide::Middle);
        m_detail = addChild<ui::Label>();
        m_detail->setFontSize(11);
        m_detail->setElide(ui::Label::Elide::Middle);
        m_detail->setColor(ui::ColorId::DisabledText);
        m_space = addChild<ui::Label>();
        m_space->setFontSize(11);
        m_space->setElide(ui::Label::Elide::Right);
        m_space->setColor(ui::ColorId::DisabledText);
        m_eject = addChild<ui::ThemeIcon>("media-eject-symbolic", 16);
        m_eject->setVisible(false);
    }

    void setEntry(const drives::DriveEntry& entry)
    {
        m_entry = entry;
        m_icon->setIconName(entry.iconName.empty() ? "drive-harddisk" : entry.iconName);
        m_name->setText(entry.name);

        std::string detail;
        if (entry.network) {
            detail = entry.mounted ? entry.mountPoint : tr("Tersimpan (belum terhubung)");
        } else if (entry.mounted) {
            detail = entry.mountPoint;
            if (!entry.fsType.empty())
                detail += "  •  " + entry.fsType;
        } else {
            detail = entry.locked ? tr("Terkunci") : tr("Belum di-mount");
            if (!entry.fsType.empty())
                detail += "  •  " + entry.fsType;
        }
        m_detail->setText(detail);

        m_eject->setVisible(entry.canEject && (entry.mounted || entry.portable));
        updateSpace();
        requestLayout();
        requestPaint();
    }

    void setSelected(bool selected)
    {
        if (m_selected == selected)
            return;
        m_selected = selected;
        requestPaint();
    }

    const drives::DriveEntry& entry() const { return m_entry; }

    bool acceptsPointer() const override { return true; }

    std::function<void()> onSelect;
    std::function<void()> onActivate;
    std::function<void()> onEject;
    std::function<void(ui::PointF)> onContextMenu;

protected:
    void layout() override
    {
        const ui::RectF rect = localRect();
        const double pad = 14;
        const double iconSize = 40;
        m_icon->setGeometry({pad, centeredStart(rect.height, iconSize), iconSize, iconSize});

        const double textLeft = pad + iconSize + 12;
        const double ejectRight = rect.width - pad;
        m_ejectRect = {ejectRight - 24, pad - 2, 24, 24};
        m_eject->setGeometry({m_ejectRect.x + centeredStart(24, 16),
                              m_ejectRect.y + centeredStart(24, 16), 16, 16});
        const double nameRight = m_eject->isVisible() ? m_ejectRect.x - 4 : rect.width - pad;
        const double nameWidth = std::max(0.0, nameRight - textLeft);
        const double textWidth = std::max(0.0, rect.width - textLeft - pad);

        const ui::SizeF nameHint = m_name->sizeHint();
        m_name->setGeometry({textLeft, pad - 2, nameWidth, nameHint.height});
        m_detail->setGeometry({textLeft, pad + 19, textWidth, m_detail->sizeHint().height});
        m_space->setGeometry({textLeft, pad + 38, textWidth, m_space->sizeHint().height});
        m_bar = {textLeft, rect.height - pad - 7, textWidth, 7};
    }

    void paint(ui::Painter& painter) override
    {
        const ui::Theme& theme = ui::Theme::current();
        const ui::RectF rect = localRect();
        painter.fillRoundedRect(rect, theme.mediumRadius, theme.alternateBackground);
        if (m_selected)
            painter.fillRoundedRect(rect, theme.mediumRadius, style::withAlpha(theme.highlight, 0.14));
        else if (isHovered())
            painter.fillRoundedRect(rect, theme.mediumRadius, style::textAlpha(0.05));

        const double radius = m_bar.height / 2;
        if (!m_entry.network || m_entry.mounted) {
            painter.fillRoundedRect(m_bar, radius, style::textAlpha(0.12));
            if (m_fraction > 0) {
                const double width = std::max(m_bar.height, m_bar.width * std::min(m_fraction, 1.0));
                ui::Color fill = theme.highlight;
                if (m_fraction > 0.90)
                    fill = style::kDanger;
                else if (m_fraction > 0.85)
                    fill = kWarningAmber;
                painter.fillRoundedRect({m_bar.x, m_bar.y, width, m_bar.height}, radius, fill);
            }
        }
    }

    void hoverChanged() override
    {
        m_eject->setOpacity(isHovered() ? 0.90 : 0.45);
        requestPaint();
    }

    void pointerPress(const ui::PointerEvent& event) override
    {
        if (event.button == ui::MouseButton::Right) {
            if (onSelect)
                onSelect();
            if (onContextMenu)
                onContextMenu(event.position);
            return;
        }
        if (event.button != ui::MouseButton::Left)
            return;
        if (m_eject->isVisible() && m_ejectRect.contains(event.position)) {
            if (onEject)
                onEject();
            return;
        }
        if (onSelect)
            onSelect();
        if (event.clickCount >= 2 && onActivate)
            onActivate();
    }

    bool acceptsFocus() const override { return false; }

private:
    void updateSpace()
    {
        if (m_entry.hasSpace && m_entry.totalBytes > 0) {
            m_space->setText(format(tr("{used} terpakai • {free} bebas dari {total}"),
                                    {{"used", formatSize(m_entry.usedBytes)},
                                     {"free", formatSize(m_entry.freeBytes)},
                                     {"total", formatSize(m_entry.totalBytes)}}));
            m_fraction = double(m_entry.usedBytes) / double(m_entry.totalBytes);
        } else if (m_entry.totalBytes > 0) {
            m_space->setText(format(tr("Kapasitas {total}"), {{"total", formatSize(m_entry.totalBytes)}}));
            m_fraction = 0;
        } else if (m_entry.network) {
            m_space->setText(m_entry.mounted ? tr("Terhubung") : tr("Klik dua kali untuk menghubungkan"));
            m_fraction = 0;
        } else {
            m_space->setText(tr("Ukuran tidak diketahui"));
            m_fraction = 0;
        }
    }

    ui::ThemeIcon* m_icon = nullptr;
    ui::Label* m_name = nullptr;
    ui::Label* m_detail = nullptr;
    ui::Label* m_space = nullptr;
    ui::ThemeIcon* m_eject = nullptr;
    ui::RectF m_ejectRect;
    ui::RectF m_bar;
    drives::DriveEntry m_entry;
    double m_fraction = 0;
    bool m_selected = false;
};

// Berbagi File Jaringan: whether smbd serves /srv/bayu-share, and the way to
// its two folders and to the private share's password.
class SharingPanel : public ui::View
{
public:
    SharingPanel(ComputerView* owner,
                 std::function<void()> onAddPassword,
                 std::function<void(const std::string&, const std::string&)> onError)
        : m_owner(owner)
        , m_onAddPassword(std::move(onAddPassword))
        , m_onError(std::move(onError))
    {
        m_status = addChild<ui::Label>();
        m_status->setFontSize(12);
        m_status->setWeight(600);
        m_status->setElide(ui::Label::Elide::Right);
        m_public = addChild<ui::Label>();
        m_public->setFontSize(11);
        m_public->setColor(ui::ColorId::DisabledText);
        m_public->setElide(ui::Label::Elide::Middle);
        m_private = addChild<ui::Label>();
        m_private->setFontSize(11);
        m_private->setColor(ui::ColorId::DisabledText);
        m_private->setElide(ui::Label::Elide::Middle);

        m_toggle = addChild<ui::Button>(tr("Aktifkan Berbagi Jaringan"));
        m_toggle->onClicked = [this] { toggle(); };

        m_openPublic = addChild<ui::Button>(tr("Buka Folder Publik"));
        m_openPublic->onClicked = [this] { openFolder(sharing::kPublicDir); };
        m_openPrivate = addChild<ui::Button>(tr("Buka Folder Private"));
        m_openPrivate->onClicked = [this] { openFolder(sharing::kPrivateDir); };
        m_password = addChild<ui::Button>(tr("Atur Kata Sandi Private"));
        m_password->onClicked = [this] {
            if (m_onAddPassword)
                m_onAddPassword();
        };

        refresh();
    }

    ~SharingPanel() override { *m_alive = false; }

    void refresh()
    {
        setBusy(true);
        sharing::statusAsync([this, alive = m_alive](sharing::Status status) {
            if (!*alive)
                return;
            apply(status);
        });
    }

    ui::SizeF sizeHint() const override { return {0, kSharingHeight}; }
    double heightForWidth(double) const override { return kSharingHeight; }
    bool acceptsPointer() const override { return true; }

protected:
    void layout() override
    {
        const ui::RectF rect = localRect();
        const double pad = 16;
        const double width = std::max(0.0, rect.width - pad * 2);
        m_status->setGeometry({pad, pad - 2, width, m_status->sizeHint().height});
        m_public->setGeometry({pad, pad + 22, width, m_public->sizeHint().height});
        m_private->setGeometry({pad, pad + 42, width, m_private->sizeHint().height});

        const double top = rect.height - pad - 32;
        double x = pad;
        ui::Button* buttons[] = {m_toggle, m_openPublic, m_openPrivate, m_password};
        for (int i = 0; i < 4; ++i) {
            const ui::SizeF hint = buttons[i]->sizeHint();
            const double w = hint.width + 20;
            buttons[i]->setGeometry({x, top, w, 32});
            x += w + 8;
        }
    }

    void paint(ui::Painter&) override {}

private:
    void setBusy(bool busy)
    {
        m_toggle->setEnabled(!busy);
        m_openPublic->setEnabled(!busy && m_active);
        m_openPrivate->setEnabled(!busy && m_active);
        m_password->setEnabled(!busy);
        if (busy)
            m_status->setText(tr("Memeriksa…"));
    }

    void apply(const sharing::Status& status)
    {
        m_active = status.active;
        m_toggle->setText(status.active ? tr("Nonaktifkan Berbagi Jaringan") : tr("Aktifkan Berbagi Jaringan"));
        m_toggle->setEnabled(true);
        m_openPublic->setEnabled(status.active);
        m_openPrivate->setEnabled(status.active);
        m_password->setEnabled(true);

        if (!status.known) {
            m_status->setText(tr("Berbagi tidak tersedia: bayu-share-admin tidak ditemukan"));
            m_public->setText({});
            m_private->setText({});
            return;
        }
        m_status->setText(status.active ? tr("Aktif") : tr("Nonaktif"));
        m_status->setColor(status.active ? ui::ColorId::Text : ui::ColorId::DisabledText);
        const std::string host = status.address.empty() ? std::string("<IP-lokal>") : status.address;
        m_public->setText(status.active ? "smb://" + host + "/publik" : tr("smb://<IP-lokal>/publik"));
        m_private->setText(status.active ? "smb://" + host + "/private" : tr("smb://<IP-lokal>/private"));
        requestLayout();
    }

    void toggle()
    {
        setBusy(true);
        const bool wasActive = m_active;
        auto done = [this, alive = m_alive, wasActive](bool ok, const std::string& error) {
            if (!*alive)
                return;
            if (!ok) {
                if (m_onError)
                    m_onError(wasActive ? tr("Gagal menonaktifkan berbagi") : tr("Gagal mengaktifkan berbagi"),
                              error);
            }
            refresh();
        };
        if (wasActive)
            sharing::disableAsync(done);
        else
            sharing::enableAsync(done);
    }

    void openFolder(const std::string& path)
    {
        // The helper makes the folders; without it, say so rather than opening nothing.
        if (::access(path.c_str(), R_OK | X_OK) != 0) {
            if (m_onError)
                m_onError(tr("Folder belum ada"),
                          format(tr("Aktifkan Berbagi Jaringan lebih dulu untuk membuat {path}."),
                                 {{"path", path}}));
            return;
        }
        if (m_owner->onOpen)
            m_owner->onOpen(path);
    }

    ComputerView* m_owner;
    std::function<void()> m_onAddPassword;
    std::function<void(const std::string&, const std::string&)> m_onError;
    ui::Label* m_status = nullptr;
    ui::Label* m_public = nullptr;
    ui::Label* m_private = nullptr;
    ui::Button* m_toggle = nullptr;
    ui::Button* m_openPublic = nullptr;
    ui::Button* m_openPrivate = nullptr;
    ui::Button* m_password = nullptr;
    bool m_active = false;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

// One page's sections: Perangkat & Drive and Perangkat Portabel and
// Berbagi File Jaringan for this machine, or the network locations alone.
class DriveList : public ui::View
{
public:
    DriveList(ComputerView* owner, PlacesModel& places, ComputerView::Page page,
              std::function<void()> onAddNetwork,
              std::function<void()> onAddPassword,
              std::function<void(const std::string&, const std::string&)> onError)
        : m_owner(owner)
        , m_places(places)
        , m_page(page)
        , m_onAddNetwork(std::move(onAddNetwork))
        , m_onAddPassword(std::move(onAddPassword))
        , m_onError(std::move(onError))
    {
        setName("driveList");
    }

    ~DriveList() override { *m_alive = false; }

    bool acceptsPointer() const override { return true; }
    ui::SizeF sizeHint() const override { return {0, heightForWidth(0)}; }
    double heightForWidth(double width) const override { return measure(width); }

    void refresh()
    {
        rebuild(m_lastLocalDrives);
        // Only this machine's page lists its disks; the network page is
        // places and saved servers alone, which need no lsblk.
        if (m_page != ComputerView::Page::Computer)
            return;
        drives::listLocalDrivesAsync([this, alive = m_alive](std::vector<drives::DriveEntry> localDrives) {
            if (!*alive)
                return;
            m_lastLocalDrives = std::move(localDrives);
            rebuild(m_lastLocalDrives);
        });
    }

    void rebuildFromPlaces()
    {
        rebuild(m_lastLocalDrives);
    }

protected:
    void layout() override { place(geometry().width, true); }

private:
    struct Group
    {
        ui::Label* header = nullptr;
        ui::Button* action = nullptr;
        ui::Label* emptyHint = nullptr;
        std::vector<DriveCard*> cards;
        // This group is the sharing panel's row, not a card grid.
        bool sharing = false;
        // Drives and portables hide their header while they have no cards.
        bool headerNeedsCards = false;
    };

    void clearChildrenDeferred()
    {
        auto gone = std::make_shared<std::vector<std::unique_ptr<ui::View>>>();
        while (!children().empty())
            gone->push_back(takeChild(children().front().get()));
        base::EventLoop::current()->post([gone] {});
    }

    // The sections each page has: this machine's disks and shares, or the
    // network locations alone. Group indices are positions in m_groups.
    struct Section
    {
        enum Kind { Drives, Portables, Network, Sharing };
        Kind kind;
        const char* title;
    };

    std::vector<Section> sectionsForPage() const
    {
        if (m_page == ComputerView::Page::Network)
            return {{Section::Network, tr("Lokasi Jaringan")}};
        return {
            {Section::Drives, tr("Perangkat & Drive")},
            {Section::Portables, tr("Perangkat Portabel")},
            {Section::Sharing, tr("Berbagi File Jaringan")},
        };
    }

    void rebuild(const std::vector<drives::DriveEntry>& localDrives)
    {
        m_jobs.clear();
        clearChildrenDeferred();
        m_sharing = nullptr;
        m_sections = sectionsForPage();
        m_groups.clear();
        m_groups.resize(m_sections.size());
        m_cards.clear();

        for (size_t i = 0; i < m_sections.size(); ++i) {
            auto* label = addChild<ui::Label>(m_sections[i].title);
            label->setFontSize(12);
            label->setWeight(700);
            label->setColor(ui::ColorId::DisabledText);
            label->setVerticallyCentered(true);
            m_groups[i].header = label;
            m_groups[i].headerNeedsCards = m_sections[i].kind == Section::Drives
                    || m_sections[i].kind == Section::Portables;
            m_groups[i].sharing = m_sections[i].kind == Section::Sharing;
        }

        const auto sectionIndex = [this](Section::Kind kind) -> int {
            for (size_t i = 0; i < m_sections.size(); ++i) {
                if (m_sections[i].kind == kind)
                    return int(i);
            }
            return -1;
        };
        const int drivesIdx = sectionIndex(Section::Drives);
        const int portablesIdx = sectionIndex(Section::Portables);
        const int networkIdx = sectionIndex(Section::Network);
        const int sharingIdx = sectionIndex(Section::Sharing);

        if (networkIdx >= 0) {
            auto* addNet = addChild<ui::Button>(tr("+ Tambah Koneksi Jaringan"));
            addNet->onClicked = [this] {
                if (m_onAddNetwork)
                    m_onAddNetwork();
            };
            m_groups[size_t(networkIdx)].action = addNet;
        }

        // The sharing section's own row, which talks to bayu-share-admin.
        if (sharingIdx >= 0) {
            m_sharing = addChild<SharingPanel>(m_owner, m_onAddPassword, m_onError);
            m_groups[size_t(sharingIdx)].sharing = true;
        }

        std::set<std::string> seenMounts;

        for (const drives::DriveEntry& entry : localDrives) {
            if (!entry.mountPoint.empty())
                seenMounts.insert(entry.mountPoint);
            if (m_page != ComputerView::Page::Computer)
                continue;
            addCard(entry.portable ? portablesIdx : drivesIdx, entry);
        }

        std::set<std::string> activeNetworkUrls;
        for (int row = 0; row < m_places.count(); ++row) {
            const PlacesModel::Place& place = m_places.at(row);
            if (!place.isDevice())
                continue;
            const std::string mp = place.path();
            if (!mp.empty() && seenMounts.contains(mp))
                continue;

            const bool isMtp = place.udi.rfind("mtp://", 0) == 0;
            const bool isNetwork = !isMtp && place.udi.find("://") != std::string::npos;

            drives::DriveEntry entry;
            entry.id = place.udi;
            entry.udi = place.udi;
            entry.name = place.name;
            entry.mountPoint = mp;
            entry.iconName = place.iconName.empty()
                    ? (isNetwork ? "folder-remote" : (isMtp ? "phone" : "drive-harddisk"))
                    : place.iconName;
            entry.mounted = !mp.empty() && !place.setupNeeded();
            entry.portable = isMtp;
            entry.network = isNetwork;
            entry.canEject = place.canEject || isMtp;
            entry.locked = place.locked;

            if (isNetwork) {
                activeNetworkUrls.insert(place.udi);
                if (networkIdx >= 0)
                    addCard(networkIdx, entry);
            } else if (m_page == ComputerView::Page::Computer) {
                addCard(isMtp ? portablesIdx : drivesIdx, entry);
            }
        }

        if (networkIdx >= 0) {
            for (const std::string& server : m_places.recentServers()) {
                if (activeNetworkUrls.contains(server))
                    continue;
                drives::DriveEntry entry;
                entry.id = server;
                entry.udi = server;
                entry.name = hostLabelForNetwork(server);
                entry.mountPoint = {};
                entry.iconName = "folder-remote";
                entry.mounted = false;
                entry.network = true;
                entry.canEject = false;
                addCard(networkIdx, entry);
            }

            if (m_groups[size_t(networkIdx)].cards.empty()) {
                auto* hint = addChild<ui::Label>(tr("Belum ada lokasi jaringan tersimpan."));
                hint->setFontSize(12);
                hint->setColor(ui::ColorId::DisabledText);
                m_groups[size_t(networkIdx)].emptyHint = hint;
            }
        }

        if (m_sharing)
            m_sharing->refresh();

        requestLayout();
        requestPaint();
    }

    void addCard(int groupIdx, const drives::DriveEntry& entry)
    {
        auto card = std::make_unique<DriveCard>();
        DriveCard* raw = card.get();
        addChild(std::move(card));
        raw->setEntry(entry);
        raw->onSelect = [this, raw] { selectCard(raw); };
        raw->onActivate = [this, entry = raw->entry()] { activateEntry(entry); };
        raw->onEject = [this, entry = raw->entry()] { ejectEntry(entry); };
        raw->onContextMenu = [this, raw, entry = raw->entry()](ui::PointF pos) {
            showCardMenu(raw, entry, pos);
        };
        m_groups[groupIdx].cards.push_back(raw);
        m_cards.push_back(raw);

        if (entry.mounted && !entry.hasSpace && !entry.mountPoint.empty() && !entry.network) {
            drives::DriveEntry copy = entry;
            m_jobs.push_back(base::runInThread(
                    [copy]() mutable {
                        drives::fillStatvfs(copy);
                        return copy;
                    },
                    [raw, alive = m_alive](const drives::DriveEntry& updated) {
                        if (*alive && updated.hasSpace)
                            raw->setEntry(updated);
                    }));
        }
    }

    void selectCard(DriveCard* selected)
    {
        for (DriveCard* card : m_cards)
            card->setSelected(card == selected);
    }

    void activateEntry(const drives::DriveEntry& entry)
    {
        if (entry.mounted && !entry.mountPoint.empty() && !entry.mountPoint.starts_with("trash:")) {
            if (m_owner->onOpen)
                m_owner->onOpen(entry.mountPoint);
            return;
        }

        if (entry.network) {
            m_places.connectToServer(entry.udi);
            return;
        }

        if (!entry.udi.empty()) {
            const int row = rowOf(m_places, entry.udi);
            if (row >= 0) {
                m_places.requestSetup(row);
                return;
            }
        }

        if (!entry.devicePath.empty())
            mountBlockDevice(entry.devicePath);
    }

    void mountBlockDevice(const std::string& devicePath)
    {
        drives::mountDeviceAsync(devicePath, [this, alive = m_alive, devicePath](const drives::MountResult& res) {
            if (!*alive)
                return;
            if (!res.ok) {
                if (m_onError)
                    m_onError(format(tr("Gagal me-mount {device}"), {{"device", devicePath}}), res.error);
                return;
            }
            refresh();
        });
    }

    void unmountBlockDevice(const std::string& devicePath)
    {
        drives::unmountDeviceAsync(devicePath, [this, alive = m_alive, devicePath](const drives::MountResult& res) {
            if (!*alive)
                return;
            if (!res.ok) {
                if (m_onError)
                    m_onError(format(tr("Gagal melepas {device}"), {{"device", devicePath}}), res.error);
                return;
            }
            refresh();
        });
    }

    void ejectEntry(const drives::DriveEntry& entry)
    {
        if (!entry.udi.empty()) {
            const int row = rowOf(m_places, entry.udi);
            if (row >= 0) {
                m_places.requestEject(row);
                return;
            }
        }
        if (!entry.devicePath.empty() && entry.mounted)
            unmountBlockDevice(entry.devicePath);
    }

    void showCardMenu(DriveCard* card, const drives::DriveEntry& entry, ui::PointF localPos)
    {
        m_menu = std::make_unique<ui::Menu>();
        if (entry.mounted && !entry.mountPoint.empty() && !entry.mountPoint.starts_with("trash:")) {
            const std::string target = entry.mountPoint;
            m_menu->addItem(tr("Buka"), [this, target] {
                if (m_owner->onOpen)
                    m_owner->onOpen(target);
            });
            m_menu->addItem(tr("Buka di Tab Baru"), [this, target] {
                if (m_owner->onOpenInNewTab)
                    m_owner->onOpenInNewTab(target);
            });
            m_menu->addItem(tr("Buka di Jendela Baru"), [this, target] {
                if (m_owner->onOpenInNewWindow)
                    m_owner->onOpenInNewWindow(target);
            });
            m_menu->addSeparator();
            if (entry.mountPoint != "/") {
                m_menu->addSeparator();
                if (!entry.udi.empty()) {
                    m_menu->addItem(tr("Unmount"), [this, udi = entry.udi] {
                        const int row = rowOf(m_places, udi);
                        if (row >= 0)
                            m_places.requestTeardown(row);
                    });
                } else if (!entry.devicePath.empty()) {
                    m_menu->addItem(tr("Unmount"), [this, dev = entry.devicePath] { unmountBlockDevice(dev); });
                }
            }
            if (entry.canEject) {
                m_menu->addItem(tr("Keluarkan"), [this, entry] { ejectEntry(entry); });
            }
        } else if (entry.network) {
            m_menu->addItem(tr("Hubungkan"), [this, udi = entry.udi] { m_places.connectToServer(udi); });
            m_menu->addItem(tr("Hapus dari Riwayat"), [this, udi = entry.udi] {
                m_places.removeRecentServer(udi);
                rebuildFromPlaces();
            });
        } else {
            m_menu->addItem(tr("Mount"), [this, entry] { activateEntry(entry); });
        }

        const ui::PointF inWindow = card->mapToWindow(localPos);
        m_menu->popup(window(), inWindow);
    }

    double measure(double width) const
    {
        double y = 4;
        for (size_t i = 0; i < m_groups.size(); ++i) {
            const Group& group = m_groups[i];
            if (group.headerNeedsCards && group.cards.empty())
                continue;
            y += kGroupHeaderHeight;
            if (group.sharing) {
                y += kSharingHeight + kGroupGap;
                continue;
            }
            if (group.cards.empty()) {
                y += 28 + kGroupGap;
                continue;
            }
            const int columns = columnsFor(width);
            const int rows = (int(group.cards.size()) + columns - 1) / columns;
            y += rows * (kCardHeight + kGap) + kGroupGap;
        }
        return y;
    }

    double place(double width, bool placeCards)
    {
        double y = 4;
        for (size_t i = 0; i < m_groups.size(); ++i) {
            Group& group = m_groups[i];
            const bool showHeader = !group.headerNeedsCards || !group.cards.empty();
            if (group.header)
                group.header->setVisible(showHeader);
            if (group.action)
                group.action->setVisible(showHeader);
            if (!showHeader)
                continue;

            if (placeCards) {
                double headerWidth = std::max(0.0, width - kInset * 2);
                if (group.action) {
                    const ui::SizeF btnHint = group.action->sizeHint();
                    const double btnW = std::max(btnHint.width + 16, 180.0);
                    group.action->setGeometry({width - kInset - btnW,
                                               y + centeredStart(kGroupHeaderHeight, btnHint.height),
                                               btnW, btnHint.height});
                    headerWidth = std::max(0.0, headerWidth - btnW - 12);
                }
                group.header->setGeometry({kInset, y, headerWidth, kGroupHeaderHeight});
            }
            y += kGroupHeaderHeight;

            if (group.sharing) {
                if (placeCards && m_sharing)
                    m_sharing->setGeometry({kInset, y, std::max(0.0, width - kInset * 2), kSharingHeight});
                y += kSharingHeight + kGroupGap;
                continue;
            }

            if (group.cards.empty()) {
                if (group.emptyHint && placeCards)
                    group.emptyHint->setGeometry({kInset, y, std::max(0.0, width - kInset * 2), 24});
                y += 28 + kGroupGap;
                continue;
            }

            const int columns = columnsFor(width);
            const double cardWidth = cardWidthFor(width);
            for (size_t c = 0; c < group.cards.size(); ++c) {
                const int column = int(c) % columns;
                const int row = int(c) / columns;
                if (placeCards)
                    group.cards[c]->setGeometry({kInset + column * (cardWidth + kGap),
                                                 y + row * (kCardHeight + kGap), cardWidth, kCardHeight});
            }
            const int rows = (int(group.cards.size()) + columns - 1) / columns;
            y += rows * (kCardHeight + kGap) + kGroupGap;
        }
        return y;
    }

    ComputerView* m_owner;
    PlacesModel& m_places;
    ComputerView::Page m_page = ComputerView::Page::Computer;
    std::function<void()> m_onAddNetwork;
    std::function<void()> m_onAddPassword;
    std::function<void(const std::string&, const std::string&)> m_onError;
    std::vector<drives::DriveEntry> m_lastLocalDrives;
    std::vector<Section> m_sections;
    std::vector<Group> m_groups;
    std::vector<DriveCard*> m_cards;
    SharingPanel* m_sharing = nullptr;
    std::vector<base::Job> m_jobs;
    std::unique_ptr<ui::Menu> m_menu;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

// The password the account's Samba share takes, masked until it is sent.
class SharePasswordContent : public ui::ColumnLayout
{
public:
    SharePasswordContent(std::function<void()> onCancel, std::function<void(const std::string&)> onAccepted)
    {
        setSpacing(10);
        setPadding({0, 16, 0, 0});

        intro = addChild<ui::Label>(tr("Masukkan kata sandi untuk mengakses share private dari perangkat lain."));
        intro->setWrap(true);
        intro->setColor(ui::ColorId::DisabledText);
        intro->setLayoutHints({.fillWidth = true});

        first = addChild<ui::TextField>();
        first->setEchoMode(ui::TextField::EchoMode::Password);
        first->setPlaceholder(tr("Kata sandi Samba"));
        first->setInputPurpose(ui::TextPurpose::Password);
        first->setLayoutHints({.fillWidth = true});

        second = addChild<ui::TextField>();
        second->setEchoMode(ui::TextField::EchoMode::Password);
        second->setPlaceholder(tr("Ulangi kata sandi"));
        second->setInputPurpose(ui::TextPurpose::Password);
        second->setLayoutHints({.fillWidth = true});

        status = addChild<ui::Label>();
        status->setWrap(true);
        status->setFontSize(12);
        status->setColor(ui::ColorId::DisabledText);
        status->setLayoutHints({.fillWidth = true});
        status->setVisible(false);

        auto* actions = addChild<ui::RowLayout>();
        actions->setSpacing(8);
        ui::LayoutHints actionHints {.horizontalAlignment = ui::Alignment::End};
        actionHints.margins.top = 4;
        actions->setLayoutHints(actionHints);
        auto* cancel = actions->addChild<ui::DialogButton>(tr("Batal"));
        cancel->onClicked = [onCancel] { onCancel(); };
        confirm = actions->addChild<ui::DialogButton>(tr("Simpan"), true);
        confirm->onClicked = [this, onAccepted] {
            if (busy)
                return;
            if (first->text().empty()) {
                status->setText(tr("Kata sandi tidak boleh kosong."));
                status->setVisible(true);
                return;
            }
            if (first->text() != second->text()) {
                status->setText(tr("Kata sandi tidak sama."));
                status->setVisible(true);
                return;
            }
            onAccepted(first->text());
        };

        first->onAccepted = [this] { second->setFocus(); };
        second->onAccepted = [this] { confirm->onClicked(); };
    }

    void setNote(const std::string& text)
    {
        status->setText(text);
        status->setVisible(!text.empty());
    }

    // While the password is on its way: the fields and the button rest, so a
    // second click cannot send it twice. The password is never shown again.
    void setBusy(bool sending)
    {
        busy = sending;
        confirm->setEnabled(!sending);
        first->setReadOnly(sending);
        second->setReadOnly(sending);
        if (sending)
            setNote(tr("Menyimpan kata sandi…"));
    }

    void clearFields()
    {
        first->setText({});
        second->setText({});
    }

    ui::TextField* first;
    ui::TextField* second;

private:
    ui::Label* intro;
    ui::Label* status;
    ui::DialogButton* confirm;
    bool busy = false;
};

void ComputerView::askPrivatePassword()
{
    if (m_passwordDialog) {
        m_passwordDialog->window()->activate();
        return;
    }
    auto dialog = std::make_unique<ui::DialogWindow>(window(), tr("Atur Kata Sandi Private"), 420);
    // The answer can arrive after the dialog is gone. The content is tracked
    // by a weak flag of its own rather than read back from the window: the
    // window's content view is the dialog's frame, not our content, and
    // casting that to SharePasswordContent wrote over unrelated memory.
    struct ContentRef
    {
        SharePasswordContent* content = nullptr;
        std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    };
    auto content = std::make_shared<ContentRef>();
    SharePasswordContent* raw = dialog->setContent<SharePasswordContent>(
            [this, alive = m_alive] {
                base::EventLoop::current()->post([this, alive] {
                    if (*alive && m_passwordDialog)
                        m_passwordDialog->close();
                });
            },
            [this, alive = m_alive, content](const std::string& password) {
                content->content->setBusy(true);
                sharing::setPasswordAsync(password, [this, alive, content](bool ok, const std::string& error) {
                    if (!*alive || !*content->alive)
                        return;
                    content->content->setBusy(false);
                    if (!ok) {
                        content->content->setNote(error);
                        return;
                    }
                    content->content->clearFields();
                    content->content->setNote(tr("Kata sandi disimpan."));
                });
            });
    content->content = raw;
    dialog->onClosed = [this, alive = m_alive, content] {
        *content->alive = false;
        content->content = nullptr;
        base::EventLoop::current()->post([this, alive] {
            if (*alive)
                m_passwordDialog.reset();
        });
    };
    dialog->show();
    m_passwordDialog = std::move(dialog);
}

ComputerView::ComputerView(PlacesModel& places)
    : m_places(places)
{
    setName("computerView");
    m_refresh = addChild<ui::Button>(tr("Muat Ulang"));
    m_refresh->onClicked = [this] { refresh(); };

    m_scroll = addChild<ui::ScrollView>();
    m_scroll->setVerticalBarPadding(0, kInset);
    buildList();

    m_subscriptions.push_back(places.changed.connect([this] {
        if (m_list)
            m_list->rebuildFromPlaces();
    }));
    m_subscriptions.push_back(places.recentServersChanged.connect([this] {
        if (m_list)
            m_list->rebuildFromPlaces();
    }));
}

// The list is made for the page, so switching pages replaces it rather than
// hiding half its rows.
void ComputerView::buildList()
{
    m_list = m_scroll->setContent<DriveList>(
            this, m_places, m_page,
            [this] { startAddNetwork(); },
            [this] { askPrivatePassword(); },
            [this](const std::string& title, const std::string& msg) { showError(title, msg); });
    m_list->refresh();
}

void ComputerView::setPage(Page page)
{
    if (m_page == page)
        return;
    m_page = page;
    buildList();
    requestLayout();
    requestPaint();
}

ComputerView::~ComputerView()
{
    *m_alive = false;
}

void ComputerView::setHeaderHeight(double height)
{
    if (m_headerHeight == height)
        return;
    m_headerHeight = height;
    requestLayout();
}

void ComputerView::refresh()
{
    // The network page lists what bayu-mountd has, so it asks the mounts
    // again; the computer page reads lsblk.
    if (m_page == Page::Network)
        m_places.reloadMounts();
    if (m_list)
        m_list->refresh();
}

void ComputerView::startAddNetwork()
{
    m_connectDialog = std::make_unique<ConnectServerDialog>(window(), m_places);
    m_connectDialog->onDone = [this, alive = m_alive] {
        base::EventLoop::current()->post([this, alive] {
            if (*alive)
                m_connectDialog.reset();
        });
    };
    m_connectDialog->show();
}

void ComputerView::showError(const std::string& title, const std::string& message)
{
    std::fprintf(stderr, "bayu-filemanager: %s: %s\n", title.c_str(), message.c_str());
    m_errorDialog = std::make_unique<ui::ConfirmDialog>(window(), title, message);
    m_errorDialog->setConfirmText(tr("Tutup"));
    m_errorDialog->setCancelVisible(false);
    m_errorDialog->onAccepted = [this, alive = m_alive] {
        base::EventLoop::current()->post([this, alive] {
            if (*alive)
                m_errorDialog.reset();
        });
    };
    m_errorDialog->onRejected = [this, alive = m_alive] {
        base::EventLoop::current()->post([this, alive] {
            if (*alive)
                m_errorDialog.reset();
        });
    };
    m_errorDialog->show();
}

void ComputerView::layout()
{
    const ui::RectF rect = localRect();
    const double top = m_headerHeight;
    const ui::SizeF refreshHint = m_refresh->sizeHint();
    const double refreshW = refreshHint.width + 16;
    m_refresh->setGeometry({std::max(kInset, rect.width - kInset - refreshW),
                            top + centeredStart(kSubHeaderHeight, refreshHint.height),
                            refreshW, refreshHint.height});
    const double listTop = top + kSubHeaderHeight;
    m_scroll->setGeometry({0, listTop, rect.width, std::max(0.0, rect.height - listTop)});
}

void ComputerView::paint(ui::Painter& painter)
{
    painter.fillRect(localRect(), ui::Theme::current().secondBackground);
}

} // namespace fm
