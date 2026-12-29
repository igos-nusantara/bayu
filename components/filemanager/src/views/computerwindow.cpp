// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "views/computerwindow.h"
#include "core/drives.h"
#include "core/fileitem.h"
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
#include "ui/theme.h"
#include "ui/window.h"
#include "ui/window_header.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

using bayu::i18n::format;
using bayu::i18n::tr;
using bayu::ui::rounding::centeredStart;

namespace fm {

static constexpr double kHeader = 44;
static constexpr double kInset = 20;
static constexpr double kGap = 12;
static constexpr double kGroupHeaderHeight = 36;
static constexpr double kGroupGap = 16;
static constexpr double kCardHeight = 96;
static constexpr double kMinimumCard = 270;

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

// Sections: Perangkat & Drive, Perangkat Portabel, Lokasi Jaringan.
class DriveList : public ui::View
{
public:
    DriveList(ComputerWindow* owner, PlacesModel& places,
              std::function<void()> onAddNetwork,
              std::function<void(const std::string&, const std::string&)> onError)
        : m_owner(owner)
        , m_places(places)
        , m_onAddNetwork(std::move(onAddNetwork))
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
        // First paint immediately with current PlacesModel data while lsblk runs async.
        rebuild(m_lastLocalDrives);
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
    };

    void clearChildrenDeferred()
    {
        auto gone = std::make_shared<std::vector<std::unique_ptr<ui::View>>>();
        while (!children().empty())
            gone->push_back(takeChild(children().front().get()));
        base::EventLoop::current()->post([gone] {});
    }

    void rebuild(const std::vector<drives::DriveEntry>& localDrives)
    {
        m_jobs.clear();
        clearChildrenDeferred();
        m_groups.clear();
        m_groups.resize(3);
        m_cards.clear();

        const char* titles[3] = {
            tr("Perangkat & Drive"),
            tr("Perangkat Portabel"),
            tr("Lokasi Jaringan"),
        };
        for (int i = 0; i < 3; ++i) {
            auto* label = addChild<ui::Label>(titles[i]);
            label->setFontSize(12);
            label->setWeight(700);
            label->setColor(ui::ColorId::DisabledText);
            label->setVerticallyCentered(true);
            m_groups[i].header = label;
        }
        auto* addNet = addChild<ui::Button>(tr("+ Tambah Koneksi Jaringan"));
        addNet->onClicked = [this] {
            if (m_onAddNetwork)
                m_onAddNetwork();
        };
        m_groups[2].action = addNet;

        std::set<std::string> seenMounts;
        std::set<std::string> seenIds;

        // 1 & 2: Local drives from lsblk + statvfs (root /, internal mounted & unmounted, USB/SD).
        for (const drives::DriveEntry& entry : localDrives) {
            const int groupIdx = entry.portable ? 1 : 0;
            addCard(groupIdx, entry);
            if (!entry.mountPoint.empty())
                seenMounts.insert(entry.mountPoint);
            if (!entry.devicePath.empty())
                seenIds.insert(entry.devicePath);
        }

        // Merge PlacesModel entries: MTP phones, any UDisks drives lsblk didn't list, and active network mounts.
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
                addCard(2, entry);
            } else {
                addCard(isMtp ? 1 : 0, entry);
            }
        }

        // 3: Saved network servers not currently mounted.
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
            addCard(2, entry);
        }

        if (m_groups[2].cards.empty()) {
            auto* hint = addChild<ui::Label>(tr("Belum ada lokasi jaringan tersimpan."));
            hint->setFontSize(12);
            hint->setColor(ui::ColorId::DisabledText);
            m_groups[2].emptyHint = hint;
        }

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
        // Mounted local/MTP/network drive -> open only if valid non-trash path.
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
            m_menu->addItem(tr("Buka"), [this, mp = entry.mountPoint] {
                if (m_owner->onOpen)
                    m_owner->onOpen(mp);
            });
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
        double y = 8;
        for (size_t i = 0; i < m_groups.size(); ++i) {
            const Group& group = m_groups[i];
            if (i < 2 && group.cards.empty())
                continue;
            y += kGroupHeaderHeight;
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
        double y = 8;
        for (size_t i = 0; i < m_groups.size(); ++i) {
            Group& group = m_groups[i];
            const bool showHeader = (i == 2) || !group.cards.empty();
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

    ComputerWindow* m_owner;
    PlacesModel& m_places;
    std::function<void()> m_onAddNetwork;
    std::function<void(const std::string&, const std::string&)> m_onError;
    std::vector<drives::DriveEntry> m_lastLocalDrives;
    std::vector<Group> m_groups;
    std::vector<DriveCard*> m_cards;
    std::vector<base::Job> m_jobs;
    std::unique_ptr<ui::Menu> m_menu;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

class ComputerWindow::Root : public ui::View
{
public:
    Root(ComputerWindow* owner, PlacesModel& places,
         std::function<void()> onAddNetwork,
         std::function<void(const std::string&, const std::string&)> onError)
    {
        setName("computerRoot");
        m_header = addChild<ui::WindowHeader>(kHeader);
        m_title = addChild<ui::Label>(tr("Komputer"));
        m_title->setFontSize(14);
        m_title->setWeight(700);
        m_title->setVerticallyCentered(true);
        m_refresh = addChild<ui::Button>(tr("Muat Ulang"));
        m_refresh->onClicked = [this] { m_list->refresh(); };

        m_scroll = addChild<ui::ScrollView>();
        m_list = m_scroll->setContent<DriveList>(owner, places, std::move(onAddNetwork), std::move(onError));
        m_scroll->setVerticalBarPadding(0, kInset);
        m_list->refresh();
    }

    DriveList& list() const { return *m_list; }

protected:
    void layout() override
    {
        const ui::RectF rect = localRect();
        m_header->setGeometry({0, 0, rect.width, kHeader});
        const ui::SizeF refreshHint = m_refresh->sizeHint();
        const double refreshW = refreshHint.width + 16;
        // Leave room for the window controls on the right side of WindowHeader.
        const double controlsReserve = 96;
        const double rightEdge = std::max(kInset + refreshW, rect.width - controlsReserve);
        m_refresh->setGeometry({rightEdge - refreshW,
                                centeredStart(kHeader, refreshHint.height), refreshW, refreshHint.height});
        m_title->setGeometry({kInset, 0, std::max(0.0, rightEdge - refreshW - kInset - 12), kHeader});
        m_scroll->setGeometry({0, kHeader, rect.width, std::max(0.0, rect.height - kHeader)});
    }

private:
    ui::WindowHeader* m_header;
    ui::Label* m_title;
    ui::Button* m_refresh;
    ui::ScrollView* m_scroll;
    DriveList* m_list;
};

ComputerWindow::ComputerWindow(PlacesModel& places)
    : m_window(std::make_unique<ui::Window>())
    , m_places(places)
{
    m_window->setTitle(tr("Komputer"));
    m_window->setMinimumSize({560, 420});
    m_window->resize({820, 600});
    m_window->setRestoresSize("computer");
    m_window->setBackgroundColor(ui::ColorId::SecondBackground);
    auto root = std::make_unique<Root>(
            this, places,
            [this] { openAddNetwork(); },
            [this](const std::string& title, const std::string& msg) { showError(title, msg); });
    m_root = root.get();
    m_window->setContentView(std::move(root));
    m_window->onCloseRequested = [this] { close(); };

    m_subscriptions.push_back(places.changed.connect([this] { m_root->list().rebuildFromPlaces(); }));
    m_subscriptions.push_back(places.recentServersChanged.connect([this] { m_root->list().rebuildFromPlaces(); }));
}

ComputerWindow::~ComputerWindow()
{
    *m_alive = false;
}

void ComputerWindow::openAddNetwork()
{
    m_connectDialog = std::make_unique<ConnectServerDialog>(m_window.get(), m_places);
    m_connectDialog->onDone = [this, alive = m_alive] {
        base::EventLoop::current()->post([this, alive] {
            if (*alive)
                m_connectDialog.reset();
        });
    };
    m_connectDialog->show();
}

void ComputerWindow::showError(const std::string& title, const std::string& message)
{
    std::fprintf(stderr, "bayu-filemanager: %s: %s\n", title.c_str(), message.c_str());
    m_errorDialog = std::make_unique<ui::ConfirmDialog>(m_window.get(), title, message);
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

void ComputerWindow::show()
{
    m_window->show();
}

void ComputerWindow::refresh()
{
    if (m_root)
        m_root->list().refresh();
}

void ComputerWindow::close()
{
    if (m_closed)
        return;
    m_closed = true;
    base::EventLoop::current()->post([this, alive = m_alive] {
        if (*alive && onClosed)
            onClosed();
    });
}

} // namespace fm
