// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_FILEOPS_FILE_OPERATIONS_MONITOR_H_
#define BAYU_SHELL_FILEOPS_FILE_OPERATIONS_MONITOR_H_

#include <chrono>
#include <functional>
#include <map>
#include <string>

#include "base/dbus.h"
#include "base/timer.h"
#include "shell/common/pending_calls.h"
#include "shell/island/island_activity.h"

namespace bayu::shell {

// Mirrors the file manager's operations (org.bayu.FileOperations) as island
// activities: copy, move, delete, trash, archive and the rest, with live byte
// or item progress and a Cancel action. Follows TaskAdded and each task's
// Changed/Finished signals; the island is reached through the showActivity and
// hideActivity sinks, so the monitor stays free of the view and Shell.
class FileOperationsMonitor
{
public:
    explicit FileOperationsMonitor(base::dbus::Connection *bus);
    ~FileOperationsMonitor();

    FileOperationsMonitor(const FileOperationsMonitor &) = delete;
    FileOperationsMonitor &operator=(const FileOperationsMonitor &) = delete;

    // Starts following the daemon: subscribes to TaskAdded and adopts tasks
    // already running when the shell starts.
    void start();

    // The island's sink: show or update an activity, and hide one.
    std::function<void(const IslandActivity &)> showActivity;
    std::function<void(const std::string &)> hideActivity;

    // The island's custom action hook: "cancel" cancels the task, "close"
    // forgets a card the user dismissed. Returns true when handled.
    bool handleAction(const std::string &activityId, const std::string &actionId);

    // How often coalesced progress updates reach the island (default 100 ms).
    void setUpdateInterval(std::chrono::milliseconds interval);
    // How long a finished "Done" card stays before hiding (default 3 s).
    void setFinishedLinger(std::chrono::milliseconds linger) { m_finishedLinger = linger; }

private:
    struct TaskEntry
    {
        std::string path;
        std::string activityId;
        base::dbus::Proxy task;
        base::dbus::Match changed;
        base::dbus::Match finishedSignal;
        base::dbus::VariantMap snapshot;
        bool finished = false;
        bool dirty = false;
        bool canceling = false;
        std::chrono::steady_clock::time_point hideAt{};
        // The smart auto-expand ("peek") bookkeeping: when the task first
        // showed up, and which one-shot peeks already fired.
        std::chrono::steady_clock::time_point firstSeen{};
        bool peeked = false;
        bool peekPending = false;
        bool conflictPeeked = false;
        bool errorPeeked = false;
    };

    void adopt(const std::string &path);
    void onChanged(const std::string &path, const base::dbus::VariantMap &update);
    void onFinished(const std::string &path, const base::dbus::VariantMap &snapshot);
    void publishNow(TaskEntry &entry);
    // One-shot evaluation per running task: once it has been alive for
    // kPeekDelay, decide whether it is significant enough to peek open the
    // island. Fires even when the daemon sends no signals.
    void armLongRunningPeek(TaskEntry &entry, std::chrono::steady_clock::time_point now);
    void tick();
    void ensureTick();

    base::dbus::Connection *m_bus = nullptr;
    base::dbus::Proxy m_manager;
    base::dbus::Match m_taskAdded;
    PendingCalls m_calls;
    // Keyed by task object path; the activity-to-path map answers actions.
    std::map<std::string, TaskEntry> m_tasks;
    std::map<std::string, std::string> m_activityToPath;
    base::Timer m_tick;
    std::chrono::milliseconds m_updateInterval{100};
    std::chrono::milliseconds m_finishedLinger{3000};
    bool m_started = false;
};

} // namespace bayu::shell

#endif // BAYU_SHELL_FILEOPS_FILE_OPERATIONS_MONITOR_H_
