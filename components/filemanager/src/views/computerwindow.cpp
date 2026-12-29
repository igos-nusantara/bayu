// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "views/computerwindow.h"
#include "core/fileitem.h"
#include "model/places.h"
#include "views/style.h"

#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/thread_pool.h"
#include "ui/cell_layout.h"
#include "ui/color_provider.h"
#include "ui/icon.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/scroll_view.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "ui/window_header.h"

#include <sys/statvfs.h>

#include <algorithm>
#include <cmath>


using bayu::i18n::format;
using bayu::i18n::tr;
using bayu::ui::rounding::centeredStart;

namespace fm {

static constexpr double kHeader = 40;
static constexpr double kInset = 20;
static constexpr double kGap = 12;
static constexpr double kGroupHeaderHeight = 34;
static constexpr double kGroupGap = 14;
static constexpr double kCardHeight = 92;
static constexpr double kMinimumCard = 250;

// The space left on a mounted filesystem, read off the main thread: a card
// asks its mount point, which may be a server's.
struct Space
{
    uint64_t free = 0;
    uint64_t total = 0;
    bool valid = false;
};

static Space spaceOf(const std::string& path)
{
    struct statvfs info;
    if (::statvfs(path.c_str(), &info) != 0 || info.f_blocks == 0)
        return {};
    Space space;
    space.total = uint64_t(info.f_blocks) * info.f_frsize;
    // What this user may still write there, not what root could.
    space.free = uint64_t(info.f_bavail) * info.f_frsize;
    space.valid = true;
    return space;
}

static int rowOf(const PlacesModel& places, const std::string& udi)
{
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

// A disk or a phone: its icon, name, mount point, what is free on it and how
// much of it that is, with an eject button over the corner where one goes.
class DriveCard : public ui::View
{
public:
    DriveCard()
    {
        m_icon = addChild<ui::ThemeIcon>(std::string(), 40);
        m_name = addChild<ui::Label>();
        m_name->setFontSize(13);
        m_name->setElide(ui::Label::Elide::Middle);
        m_detail = addChild<ui::Label>();
        m_detail->setFontSize(11);
        m_detail->setElide(ui::Label::Elide::Middle);
        m_detail->setColor(ui::ColorId::DisabledText);
        m_space = addChild<ui::Label>();
        m_space->setFontSize(11);
        m_space->setColor(ui::ColorId::DisabledText);
        m_eject = addChild<ui::ThemeIcon>("media-eject-symbolic", 16);
        m_eject->setVisible(false);
    }

    // What the card shows; `path` is the mount point, empty when unmounted.
    void setPlace(const PlacesModel::Place& place, const std::string& path)
    {
        m_udi = place.udi;
        m_icon->setIconName(place.iconName.empty() ? "drive-harddisk" : place.iconName);
        m_name->setText(place.name);
        m_detail->setText(path.empty() ? tr("Not Mounted") : path);
        m_eject->setVisible(place.canEject);
        m_accessible = !path.empty();
        m_needsSetup = place.setupNeeded();
        m_space->setText(tr("Size Unknown"));
        m_fraction = 0;
        requestLayout();
        requestPaint();
    }

    void setSpace(uint64_t free, uint64_t total)
    {
        if (total == 0) {
            m_space->setText(tr("Size Unknown"));
            m_fraction = 0;
            requestPaint();
            return;
        }
        m_space->setText(
                format(tr("{free} free of {total}"), {{"free", formatSize(free)}, {"total", formatSize(total)}}));
        m_fraction = double(total - std::min(free, total)) / double(total);
        requestPaint();
        requestLayout();
    }

    std::string udi() const { return m_udi; }

    bool acceptsPointer() const override { return true; }

    std::function<void()> onOpen;
    std::function<void()> onEject;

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
        const double textWidth = std::max(0.0, rect.width - textLeft - pad);

        const ui::SizeF nameHint = m_name->sizeHint();
        m_name->setGeometry({textLeft, pad - 2, textWidth, nameHint.height});
        m_detail->setGeometry({textLeft, pad + 18, textWidth, m_detail->sizeHint().height});
        m_space->setGeometry({textLeft, pad + 36, textWidth, m_space->sizeHint().height});
        m_bar = {textLeft, rect.height - pad - 6, textWidth, 6};
    }

    void paint(ui::Painter& painter) override
    {
        const ui::Theme& theme = ui::Theme::current();
        const ui::RectF rect = localRect();
        painter.fillRoundedRect(rect, theme.mediumRadius, theme.alternateBackground);
        if (isHovered())
            painter.fillRoundedRect(rect, theme.mediumRadius, style::textAlpha(0.04));

        const double radius = m_bar.height / 2;
        painter.fillRoundedRect(m_bar, radius, style::textAlpha(0.12));
        if (m_fraction <= 0)
            return;
        const double width = std::max(m_bar.height, m_bar.width * std::min(m_fraction, 1.0));
        // Nearly full is worth a warning colour.
        const ui::Color fill = m_fraction > 0.9 ? style::kDanger : theme.highlight;
        painter.fillRoundedRect({m_bar.x, m_bar.y, width, m_bar.height}, radius, fill);
    }

    void hoverChanged() override
    {
        m_eject->setOpacity(isHovered() ? 0.85 : 0.45);
        requestPaint();
    }

    void pointerPress(const ui::PointerEvent& event) override
    {
        if (m_eject->isVisible() && m_ejectRect.contains(event.position)) {
            if (onEject)
                onEject();
            return;
        }
        if (onOpen)
            onOpen();
    }

    bool acceptsFocus() const override { return false; }

private:
    ui::ThemeIcon* m_icon = nullptr;
    ui::Label* m_name = nullptr;
    ui::Label* m_detail = nullptr;
    ui::Label* m_space = nullptr;
    ui::ThemeIcon* m_eject = nullptr;
    ui::RectF m_ejectRect;
    ui::RectF m_bar;
    std::string m_udi;
    double m_fraction = 0;
    bool m_accessible = false;
    bool m_needsSetup = false;
};

// The cards under their section titles, as many columns as fit.
class DriveList : public ui::View
{
public:
    DriveList(ComputerWindow* window, PlacesModel& places)
        : m_window(window)
        , m_places(places)
    {
        setName("driveList");
    }

    ~DriveList() override { *m_alive = false; }

    bool acceptsPointer() const override { return true; }
    ui::SizeF sizeHint() const override { return {0, heightForWidth(0)}; }
    double heightForWidth(double width) const override { return measure(width); }

    void rebuild()
    {
        // The jobs read the old cards' mount points.
        m_jobs.clear();

        // The views go once the event being handled is over; until then the
        // cards' own children stay with them.
        auto gone = std::make_shared<std::vector<std::unique_ptr<ui::View>>>();
        while (!children().empty())
            gone->push_back(takeChild(children().front().get()));
        base::EventLoop::current()->post([gone] {});
        m_groups.clear();
        m_groups.resize(2);

        for (int row = 0; row < m_places.count(); ++row) {
            const PlacesModel::Place& place = m_places.at(row);
            // A phone's row is mtp://; the servers (smb://, sftp://, ...) are
            // the sidebar's Network, not disks.
            if (!place.isDevice())
                continue;
            const bool portable = place.udi.rfind("mtp://", 0) == 0;
            if (!portable && place.udi.find("://") != std::string::npos)
                continue;
            Group& group = m_groups[portable ? 1 : 0];
            if (!group.header) {
                group.header = addChild<ui::Label>(portable ? tr("Portable Devices") : tr("Devices & Drives"));
                group.header->setFontSize(11);
                group.header->setWeight(700);
                group.header->setColor(ui::ColorId::DisabledText);
            }

            auto card = std::make_unique<DriveCard>();
            DriveCard* raw = card.get();
            addChild(std::move(card));
            const std::string path = place.path();
            raw->setPlace(place, path);
            raw->onOpen = [this, udi = place.udi] { activate(udi); };
            raw->onEject = [this, udi = place.udi] {
                const int current = rowOf(m_places, udi);
                if (current >= 0)
                    m_places.requestEject(current);
            };
            group.cards.push_back(raw);

            if (path.empty())
                continue;
            m_jobs.push_back(base::runInThread(
                    [path] { return spaceOf(path); },
                    [raw, alive = m_alive](const Space& space) {
                        if (*alive && space.valid)
                            raw->setSpace(space.free, space.total);
                    }));
        }

        requestLayout();
        requestPaint();
    }

protected:
    void layout() override { place(geometry().width, true); }

private:
    struct Group
    {
        ui::Label* header = nullptr;
        std::vector<DriveCard*> cards;
    };

    double measure(double width) const
    {
        double y = 0;
        for (const Group& group : m_groups) {
            if (group.cards.empty())
                continue;
            const int columns = columnsFor(width);
            const int rows = (int(group.cards.size()) + columns - 1) / columns;
            y += kGroupHeaderHeight + rows * (kCardHeight + kGap) + kGroupGap;
        }
        return y;
    }

    void activate(const std::string& udi)
    {
        const int row = rowOf(m_places, udi);
        if (row < 0)
            return;
        const PlacesModel::Place& place = m_places.at(row);
        if (place.setupNeeded()) {
            m_places.requestSetup(row);
            return;
        }
        if (!place.path().empty() && m_window->onOpen)
            m_window->onOpen(place.path());
    }

    // The height the cards need at this width, or their placement as well.
    double place(double width, bool placeCards)
    {
        double y = 0;
        for (Group& group : m_groups) {
            const bool shown = !group.cards.empty();
            if (group.header)
                group.header->setVisible(shown);
            if (!shown)
                continue;
            if (placeCards)
                group.header->setGeometry(
                        {kInset, y, std::max(0.0, width - kInset * 2), kGroupHeaderHeight});
            y += kGroupHeaderHeight;

            const int columns = columnsFor(width);
            const double cardWidth = cardWidthFor(width);
            for (size_t i = 0; i < group.cards.size(); ++i) {
                const int column = int(i) % columns;
                const int row = int(i) / columns;
                if (placeCards)
                    group.cards[i]->setGeometry({kInset + column * (cardWidth + kGap),
                                                 y + row * (kCardHeight + kGap), cardWidth, kCardHeight});
            }
            const int rows = (int(group.cards.size()) + columns - 1) / columns;
            y += rows * (kCardHeight + kGap) + kGroupGap;
        }
        return y;
    }

    ComputerWindow* m_window;
    PlacesModel& m_places;
    std::vector<Group> m_groups;
    std::vector<base::Job> m_jobs;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

class ComputerWindow::Root : public ui::View
{
public:
    Root(ComputerWindow* window, PlacesModel& places)
    {
        setName("computerRoot");
        m_header = addChild<ui::WindowHeader>(kHeader);
        m_scroll = addChild<ui::ScrollView>();
        m_list = m_scroll->setContent<DriveList>(window, places);
        m_scroll->setVerticalBarPadding(0, kInset);
        m_title = addChild<ui::Label>(tr("Computer"));
        m_title->setFontSize(14);
        m_title->setWeight(700);
        m_title->setVerticallyCentered(true);
        m_list->rebuild();
    }

    DriveList& list() const { return *m_list; }

protected:
    void layout() override
    {
        const ui::RectF rect = localRect();
        m_header->setGeometry({0, 0, rect.width, kHeader});
        m_title->setGeometry({kInset, 0, std::max(0.0, rect.width - kInset * 3), kHeader});
        m_scroll->setGeometry({0, kHeader, rect.width, std::max(0.0, rect.height - kHeader)});
    }

private:
    ui::WindowHeader* m_header;
    ui::ScrollView* m_scroll;
    DriveList* m_list;
    ui::Label* m_title;
};

ComputerWindow::ComputerWindow(PlacesModel& places)
    : m_window(std::make_unique<ui::Window>())
    , m_places(places)
{
    m_window->setTitle(tr("Computer"));
    m_window->setMinimumSize({520, 380});
    m_window->resize({760, 540});
    m_window->setRestoresSize("computer");
    m_window->setBackgroundColor(ui::ColorId::SecondBackground);
    auto root = std::make_unique<Root>(this, places);
    m_root = root.get();
    m_window->setContentView(std::move(root));
    m_window->onCloseRequested = [this] { close(); };

    m_subscriptions.push_back(places.changed.connect([this] { m_root->list().rebuild(); }));
}

ComputerWindow::~ComputerWindow()
{
    *m_alive = false;
}

void ComputerWindow::show()
{
    m_window->show();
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
