// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <string>
#include <vector>

// The user's and the system's standard directories: the XDG base directory
// defaults. Only XDG_DATA_HOME and XDG_DATA_DIRS are read; the other XDG_*
// variables are not.
namespace bayu::base::paths {

// $HOME when it is an absolute path, else the user's passwd entry, else "/".
// Read once per process: a later change to $HOME is not seen.
std::string home();
// ~/.config
std::string configHome();
// $XDG_DATA_HOME when it is an absolute path, else ~/.local/share.
std::string dataHome();
// ~/.cache
std::string cacheHome();
// ~/.local/state
std::string stateHome();
// /run/user/<uid>
std::string runtimeDirectory();
// $XDG_DATA_DIRS, else /usr/local/share and /usr/share
std::vector<std::string> dataDirectories();
// /etc/xdg
std::vector<std::string> configDirectories();
// ~/.config/bayu/<name>.conf, a Bayu process's own settings.
std::string bayuConfig(const std::string& name);

enum class UserDirectory {
    Desktop,
    Documents,
    Downloads,
    Music,
    Pictures,
    PublicShare,
    Templates,
    Videos,
};

// The user's choice in ~/.config/user-dirs.dirs, with $HOME expanded, else
// ~/Desktop, ~/Documents, ~/Downloads, ~/Music, ~/Pictures, ~/Public,
// ~/Templates or ~/Videos. The directory may not exist.
std::string userDirectory(UserDirectory directory);
// The same from another user-dirs.dirs file, for tests.
std::string userDirectory(UserDirectory directory, const std::string& userDirsFile);

// The program's path through ~/.local/bin and the system's binary
// directories, or itself when it has a slash; empty when not executable.
std::string findExecutable(const std::string& program);

} // namespace bayu::base::paths
