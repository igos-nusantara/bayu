// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "core/common.h"

#include <functional>
#include <string>
#include <vector>

namespace bayu::base {
class EventLoop;
}

namespace fm::shares {

// A folder served to the network by Samba's user shares, as
// `net usershare info` reports it.
struct Share
{
    std::string name;
    std::string path;
    std::string comment;
    // Read and write is share writable (or a mode that says so),
    // read-only anything else.
    bool writable = false;
    // Guests allowed to write: a share the whole network may open.
    bool guest = false;
};

// The folder a share is for, or empty when none shares it.
std::string shareNameForPath(const std::vector<Share>& shares, const std::string& path);
// The name a folder gets by default: its own, as a share may be called
// (letters, digits, spaces, dashes and underscores), and not one the machine
// already shares.
std::string defaultShareName(const std::string& path, const std::vector<Share>& shares);
// Whether `name` can be a share's name, and why not when it cannot.
bool validShareName(const std::string& name, std::string* why = nullptr);
// A share name from arbitrary text: anything outside the allowed characters
// becomes a space, runs of spaces a single one, the ends trimmed.
std::string sanitizeShareName(const std::string& text);

// What `net usershare info --long` printed.
std::vector<Share> parseUsershareInfo(const std::string& output);

class Client
{
public:
    // The shares now configured. Blocks; call from a worker.
    std::vector<Share> list() const;
    // Shares a folder, or changes the share of that name. False with the
    // reason when `net` is missing or refuses.
    bool create(const std::string& name, const std::string& path, const std::string& comment, bool writable,
                bool guest, std::string* error) const;
    bool remove(const std::string& name, std::string* error) const;
    // Whether this machine can serve shares at all: a `net` program that
    // knows usershare.
    bool available() const;

private:
    bool run(const std::vector<std::string>& arguments, std::string* output, std::string* error) const;
};

// The whole flow on the loop: the work on a worker, the callback back on the
// loop. listAsync also says whether this machine can share at all.
void listAsync(std::function<void(std::vector<Share> shares, bool available)> done);
void saveAsync(const Share& share, bool wanted,
               std::function<void(bool ok, const std::string& error)> done);

} // namespace fm::shares
