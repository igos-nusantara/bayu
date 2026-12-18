// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <optional>
#include <string>
#include <vector>

namespace fm {

// Registers local files with the portal's file transfer so a sandboxed drop
// target can retrieve them; returns the key identifying the transfer, or
// nothing when the portal is not there or refuses the files.
std::optional<std::string> startFileTransfer(const std::vector<std::string>& paths);

// Ends a transfer that no target retrieved.
void stopFileTransfer(const std::string& key);

} // namespace fm
