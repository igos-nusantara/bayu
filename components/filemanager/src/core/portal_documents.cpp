// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "core/portal_documents.h"

#include "base/dbus.h"

#include <algorithm>
#include <chrono>
#include <fcntl.h>

namespace fm {

namespace {

constexpr const char* kPortalService = "org.freedesktop.portal.Documents";
constexpr const char* kPortalPath = "/org/freedesktop/portal/documents";
constexpr const char* kFileTransferInterface = "org.freedesktop.portal.FileTransfer";

// A call to the local portal; when it is busy this long the drag starts
// without it instead of freezing.
constexpr auto kPortalTimeout = std::chrono::milliseconds(500);

void stopTransfer(bayu::base::dbus::Connection* bus, const std::string& key)
{
    if (!bus || key.empty())
        return;
    bayu::base::dbus::Message call =
        bus->newMethodCall(kPortalService, kPortalPath, kFileTransferInterface, "StopTransfer");
    call.append(key);
    bus->call(call, kPortalTimeout);
}

} // namespace

std::optional<std::string> startFileTransfer(const std::vector<std::string>& paths)
{
    bayu::base::dbus::Connection* bus = bayu::base::dbus::Connection::session();
    if (!bus || paths.empty())
        return std::nullopt;

    bayu::base::dbus::Message start =
        bus->newMethodCall(kPortalService, kPortalPath, kFileTransferInterface, "StartTransfer");
    start.append(bayu::base::dbus::VariantMap{});
    const bayu::base::dbus::Reply started = bus->call(start, kPortalTimeout);
    std::string key;
    if (!started.read(key) || key.empty())
        return std::nullopt;

    std::vector<bayu::base::dbus::UnixFd> fds;
    fds.reserve(paths.size());
    for (const std::string& path : paths) {
        const int fd = ::open(path.c_str(), O_PATH | O_CLOEXEC);
        if (fd < 0) {
            stopTransfer(bus, key);
            return std::nullopt;
        }
        fds.push_back(bayu::base::dbus::UnixFd::adopt(fd));
    }

    // The session bus caps the file descriptors in one message (usually 16),
    // so larger selections go in several AddFiles calls.
    constexpr size_t kMaxFdsPerCall = 16;
    for (size_t offset = 0; offset < fds.size(); offset += kMaxFdsPerCall) {
        const size_t end = std::min(fds.size(), offset + kMaxFdsPerCall);
        const std::vector<bayu::base::dbus::UnixFd> batch(fds.begin() + offset, fds.begin() + end);
        bayu::base::dbus::Message add =
            bus->newMethodCall(kPortalService, kPortalPath, kFileTransferInterface, "AddFiles");
        add.append(key, batch, bayu::base::dbus::VariantMap{});
        const bayu::base::dbus::Reply added = bus->call(add, kPortalTimeout);
        if (added.isError()) {
            stopTransfer(bus, key);
            return std::nullopt;
        }
    }
    return key;
}

void stopFileTransfer(const std::string& key)
{
    stopTransfer(bayu::base::dbus::Connection::session(), key);
}

} // namespace fm
