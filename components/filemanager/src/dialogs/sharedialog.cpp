// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "dialogs/sharedialog.h"
#include "core/shares.h"

#include "base/event_loop.h"
#include "base/i18n.h"
#include "ui/check_box.h"
#include "ui/cell_layout.h"
#include "ui/dialog_window.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "ui/window.h"

#include <algorithm>

using bayu::i18n::tr;

namespace fm {

class ShareDialog::Content : public ui::ColumnLayout
{
public:
    explicit Content(ShareDialog* dialog)
        : m_dialog(dialog)
    {
        setSpacing(10);
        // The dialog pads the sides and the bottom; the top takes 16 more.
        setPadding({0, 16, 0, 0});

        intro = addChild<ui::Label>();
        intro->setWrap(true);
        intro->setColor(ui::ColorId::DisabledText);
        ui::LayoutHints introHints {.fillWidth = true};
        intro->setLayoutHints(introHints);

        nameLabel = addChild<ui::Label>(tr("Share Name"));
        nameLabel->setFontSize(12);
        nameLabel->setColor(ui::ColorId::DisabledText);
        name = addChild<ui::TextField>();
        name->setLayoutHints({.fillWidth = true});
        name->onTextChanged = [this] { update(); };

        writable = addChild<ui::CheckBox>(tr("Others may write to this folder"));
        writable->setChecked(false);
        guest = addChild<ui::CheckBox>(tr("Guests may open it (no password)"));
        guest->setChecked(false);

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
        cancel = actions->addChild<ui::DialogButton>(tr("Cancel"));
        cancel->onClicked = [this] { m_dialog->m_dialog->close(); };
        confirm = actions->addChild<ui::DialogButton>(tr("Share"), true);
        confirm->onClicked = [this] { m_dialog->apply(!sharing()); };
    }

    void load(std::string share, bool shared, bool canShare, bool isWritable, bool guestShare)
    {
        m_share = std::move(share);
        m_shared = shared;
        m_canShare = canShare;
        if (shared) {
            name->setText(m_share);
            writable->setChecked(isWritable);
            guest->setChecked(guestShare);
        } else if (name->text().empty()) {
            name->setText(shares::defaultShareName(m_dialog->m_path, {}));
        }
        update();
    }

    bool sharing() const { return m_shared; }

    void update()
    {
        // Without Samba there is nothing to share through; say so and leave
        // the buttons off.
        const bool available = m_canShare || m_shared;
        nameLabel->setVisible(available && !m_shared);
        name->setVisible(available && !m_shared);
        writable->setVisible(available);
        guest->setVisible(available);
        writable->setEnabled(available);
        guest->setEnabled(available);
        confirm->setVisible(available);
        cancel->setVisible(available);

        if (!available) {
            status->setText(tr("Samba is not installed. Install samba-common-tools to share folders."));
            status->setVisible(true);
            confirm->setEnabled(false);
            return;
        }
        const std::string why = sharesError(name->text());
        if (m_shared) {
            confirm->setText(tr("Stop Sharing"));
            confirm->setPrimary(false);
            confirm->setEnabled(true);
            confirm->setDestructive(false);
            status->setVisible(!m_error.empty());
            return;
        }
        confirm->setText(tr("Share"));
        confirm->setPrimary(true);
        confirm->setDestructive(false);
        confirm->setEnabled(why.empty());
        if (!why.empty() && !name->text().empty()) {
            status->setText(why);
            status->setVisible(true);
        } else {
            status->setText(m_error);
            status->setVisible(!m_error.empty());
        }
    }

    std::string sharesError(const std::string& text)
    {
        std::string why;
        if (m_shared)
            return {};
        if (text.empty())
            return tr("The share needs a name.");
        if (!shares::validShareName(text, &why))
            return why;
        return {};
    }

    void setBusy(bool busy)
    {
        m_busy = busy;
        cancel->setEnabled(!busy);
        if (busy)
            confirm->setEnabled(false);
        else
            update();
    }

    void setError(const std::string& error)
    {
        m_error = error;
        status->setText(error);
        status->setVisible(!error.empty());
        update();
        requestLayout();
    }

    ShareDialog* m_dialog;
    ui::Label* intro = nullptr;
    ui::Label* nameLabel = nullptr;
    ui::TextField* name = nullptr;
    ui::CheckBox* writable = nullptr;
    ui::CheckBox* guest = nullptr;
    ui::Label* status = nullptr;
    ui::DialogButton* cancel = nullptr;
    ui::DialogButton* confirm = nullptr;

private:
    std::string m_share;
    bool m_shared = false;
    bool m_canShare = false;
    bool m_busy = false;
    std::string m_error;
};

ShareDialog::ShareDialog(ui::Window* parent, std::string path, std::string folderName)
    : m_path(std::move(path))
    , m_folderName(std::move(folderName))
{
    m_dialog = std::make_unique<ui::DialogWindow>(parent, tr("Share Folder"), 420);
    m_content = m_dialog->setContent<Content>(this);
    m_content->intro->setText(
            bayu::i18n::format(tr("Let other computers on this network read and write this folder, as “{name}”."),
                               {{"name", m_folderName}}));
    m_content->setBusy(true);
    m_dialog->onClosed = [this] {
        *m_alive = false;
        if (onDone)
            onDone();
    };
    m_dialog->window()->setBackgroundColor(ui::ColorId::SecondBackground);
    m_dialog->window()->addShortcut(ui::NoModifier, ui::key::Escape, [this] { m_dialog->close(); });

    // What the folder already shares, off the loop.
    shares::listAsync([this, alive = m_alive](std::vector<shares::Share> shares, bool available) {
        if (!*alive)
            return;
        const std::string name = shares::shareNameForPath(shares, m_path);
        bool writable = false;
        bool guest = false;
        for (const shares::Share& share : shares) {
            if (share.name == name) {
                writable = share.writable;
                guest = share.guest;
            }
        }
        m_shareName = name;
        m_content->load(name, !name.empty(), available, writable, guest);
        m_content->setBusy(false);
    });
}

ShareDialog::~ShareDialog()
{
    *m_alive = false;
}

void ShareDialog::show()
{
    m_dialog->show();
}

void ShareDialog::apply(bool wanted)
{
    shares::Share share;
    share.name = wanted ? m_content->name->text() : m_shareName;
    share.path = m_path;
    share.writable = m_content->writable->isChecked();
    share.guest = m_content->guest->isChecked();
    // A share that only becomes read-only keeps its name and changes its
    // options through replace.
    const bool renaming = m_content->sharing() && wanted && share.name != m_shareName;
    m_content->setBusy(true);
    shares::saveAsync(share, wanted, [this, alive = m_alive, wanted, renaming](bool ok, std::string error) {
        if (!*alive)
            return;
        m_content->setBusy(false);
        if (!ok) {
            m_content->setError(error.empty() ? tr("The share could not be changed.") : error);
            return;
        }
        if (renaming) {
            // The folder had a share under another name: drop that one.
            shares::Share old;
            old.name = m_shareName;
            shares::saveAsync(old, false, [this, alive](bool, const std::string&) {
                if (*alive)
                    m_dialog->close();
            });
            return;
        }
        m_dialog->close();
    });
}

} // namespace fm
