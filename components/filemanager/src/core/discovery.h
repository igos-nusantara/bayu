// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <string>
#include <vector>

namespace fm::discovery {

struct Service
{
    std::string name;
    std::string scheme;  // smb, sftp, ftp, nfs
    std::string address; // e.g. smb://192.168.1.10/
};

// Parses `avahi-browse -rtpk` output (semicolon-delimited, resolved '=' lines).
std::vector<Service> parseAvahiBrowse(const std::string &output);
// Parses `smbtree -N -b` output for shared SMB folders.
std::vector<Service> parseSmbtree(const std::string &output);

// Runs discovery on a worker thread (avahi-browse, with smbtree fallback).
void discoverAsync(std::function<void(std::vector<Service>)> done);

} // namespace fm::discovery
