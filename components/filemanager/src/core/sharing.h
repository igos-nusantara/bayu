// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace fm::sharing {

// Where the shares live, away from /home.
inline constexpr const char* kPublicDir = "/srv/bayu-share/publik";
inline constexpr const char* kPrivateDir = "/srv/bayu-share/private";

struct Status
{
    // Whether bayu-share-admin answered at all.
    bool known = false;
    bool active = false;
    // This machine's address on the local network, e.g. 192.168.1.20.
    std::string address;
};

// The address of the first interface with a routable IPv4 address, or empty.
std::string localAddress();

// `bayu-share-admin status`, without privilege: whether smbd runs.
void statusAsync(std::function<void(Status)> done);

// Through pkexec: directories, /etc/samba/bayu-share.conf, the include in
// smb.conf, firewall, and the service. `error` is what the helper said.
void enableAsync(std::function<void(bool ok, const std::string& error)> done);
void disableAsync(std::function<void(bool ok, const std::string& error)> done);
// The account is the one running the file manager; its password is Samba's.
void setPasswordAsync(const std::string& password, std::function<void(bool ok, const std::string& error)> done);

} // namespace fm::sharing
