// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "core/common.h"

#include "base/signal.h"

#include <functional>
#include <memory>
#include <string>

namespace bayu::ui {
class DialogWindow;
class Window;
}

namespace fm {

// Sharing a folder with the network through Samba's user shares: its share
// name, whether others may write there and whether guests may open it, or
// stopping the share the folder already has.
class ShareDialog
{
public:
    ShareDialog(ui::Window* parent, std::string path, std::string folderName);
    ~ShareDialog();

    void show();
    // After the share changed, so the folder can be shown as shared.
    std::function<void()> onDone;

private:
    class Content;

    void apply(bool wanted);

    std::unique_ptr<ui::DialogWindow> m_dialog;
    Content* m_content = nullptr;
    std::string m_path;
    std::string m_folderName;
    // The share the folder has now; empty when it has none.
    std::string m_shareName;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace fm
