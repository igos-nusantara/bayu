// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_DOWNLOADS_DOWNLOADS_MONITOR_H_
#define BAYU_SHELL_DOWNLOADS_DOWNLOADS_MONITOR_H_

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <string>

#include "base/dbus.h"
#include "base/timer.h"
#include "shell/downloads/download_activity.h"
#include "shell/island/island_activity.h"

namespace bayu::shell {

// Mirrors downloads registered over org.bayu.Downloads (session bus) as island
// activities: an app (the store, the installer, a browser) calls Create with
// the download's name and progress, Update while it runs and Finish when it
// ends, and the island shows the cyan download card, peeks once for large
// downloads, keeps a completed card briefly and an error card until dismissed.
// The island is reached through the showActivity and hideActivity sinks, so
// the monitor stays free of the view and Shell.
//
// org.bayu.Downloads at /org/bayu/Downloads:
//   Create(a{sv} properties) -> s id
//   Update(s id, a{sv} properties)
//   Finish(s id, b canceled, s error)
//   signal CancelRequested(s id)
class DownloadsMonitor
{
public:
    explicit DownloadsMonitor(base::dbus::Connection *bus);
    ~DownloadsMonitor();

    DownloadsMonitor(const DownloadsMonitor &) = delete;
    DownloadsMonitor &operator=(const DownloadsMonitor &) = delete;

    // Publishes org.bayu.Downloads on the bus.
    bool registerService();

    // The island's sink: show or update an activity, and hide one.
    std::function<void(const IslandActivity &)> showActivity;
    std::function<void(const std::string &)> hideActivity;
    // The user pressed Cancel: the producer cancels its transfer and reports
    // Finish. Apps on the bus get the CancelRequested signal instead.
    std::function<void(const std::string &)> onCancelRequested;

    // The service's operations, also callable in-process by the shell's own
    // producers (the system update download). Create returns the id.
    std::string create(const base::dbus::VariantMap &properties);
    void update(const std::string &id, const base::dbus::VariantMap &properties);
    void finish(const std::string &id, bool canceled, const std::string &error);

    // The island's custom action hook: "cancel" asks the producer to cancel,
    // "close" dismisses a card. Returns true when handled.
    bool handleAction(const std::string &activityId, const std::string &actionId);

    // How often coalesced progress updates reach the island (default 100 ms).
    void setUpdateInterval(std::chrono::milliseconds interval);
    // How long a finished "Download complete" card stays before hiding
    // (default 3 s).
    void setFinishedLinger(std::chrono::milliseconds linger) { m_finishedLinger = linger; }

private:
    struct DownloadEntry
    {
        std::string id;
        std::string activityId;
        base::dbus::VariantMap properties;
        bool finished = false;
        bool canceled = false;
        std::string error;
        bool dirty = false;
        bool canceling = false;
        bool dismissed = false;
        std::chrono::steady_clock::time_point hideAt{};
        // The smart auto-expand ("peek") bookkeeping: when the download first
        // showed up, and which one-shot peeks already fired.
        std::chrono::steady_clock::time_point firstSeen{};
        bool peeked = false;
        bool peekPending = false;
        bool errorPeeked = false;
    };

    void publishNow(DownloadEntry &entry);
    void eraseEntry(const std::string &id);
    // One-shot evaluation per running download: once it has been alive for
    // kPeekDelay, peek the island open when the total size is significant.
    void armLongRunningPeek(DownloadEntry &entry, std::chrono::steady_clock::time_point now);
    void tick();
    void ensureTick();

    base::dbus::Connection *m_bus = nullptr;
    std::unique_ptr<base::dbus::Object> m_object;
    // Keyed by download id; the activity-to-id map answers actions.
    std::map<std::string, DownloadEntry> m_downloads;
    std::map<std::string, std::string> m_activityToId;
    uint64_t m_nextId = 1;
    base::Timer m_tick;
    std::chrono::milliseconds m_updateInterval{100};
    std::chrono::milliseconds m_finishedLinger{3000};
};

} // namespace bayu::shell

#endif // BAYU_SHELL_DOWNLOADS_DOWNLOADS_MONITOR_H_
