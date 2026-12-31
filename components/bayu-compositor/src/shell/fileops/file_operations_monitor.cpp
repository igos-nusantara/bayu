// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/fileops/file_operations_monitor.h"

#include <algorithm>
#include <utility>

#include "shell/fileops/file_operation_activity.h"

namespace bayu::shell {

namespace dbus = base::dbus;

namespace {

// A task has to be at least this big (or this many items) before the island
// peeks open for it; smaller tasks finish too quickly to be worth a pop-up.
constexpr uint64_t kPeekTotalBytes = 10 * 1024 * 1024; // 10 MB
constexpr uint64_t kPeekTotalItems = 20;
// ... and it has to still be running this long after it first appeared.
constexpr auto kPeekDelay = std::chrono::milliseconds(1200);

constexpr const char *kService = "org.bayu.FileOperations";
constexpr const char *kManagerPath = "/org/bayu/FileOperations";
constexpr const char *kManagerInterface = "org.bayu.FileOperations.Manager1";
constexpr const char *kTaskInterface = "org.bayu.FileOperations.Task1";

void mergeSnapshot(dbus::VariantMap &into, const dbus::VariantMap &update)
{
    for (const auto &[key, value] : update)
        into[key] = value;
}

} // namespace

FileOperationsMonitor::FileOperationsMonitor(dbus::Connection *bus)
    : m_bus(bus)
    , m_manager(bus, kService, kManagerPath, kManagerInterface)
{
    m_tick.setSingleShot(false);
    m_tick.setInterval(m_updateInterval);
    m_tick.onTimeout = [this] { tick(); };
}

FileOperationsMonitor::~FileOperationsMonitor() = default;

void FileOperationsMonitor::start()
{
    if (!m_bus || m_started)
        return;
    m_started = true;
    m_taskAdded = m_manager.onSignal("TaskAdded", [this](const dbus::Message &message) {
        std::string path;
        if (!message.read(path)) {
            if (const auto objectPath = message.argument<dbus::ObjectPath>(0))
                path = objectPath->path;
        }
        if (!path.empty())
            adopt(path);
    });
    // Adopt the tasks that are already running when the shell starts. The
    // call also D-Bus-activates the daemon if no file operation has started
    // it yet.
    m_calls.track([this](std::function<void()> finished) {
        return m_manager.callAsync("TaskPaths", [this, finished](const dbus::Reply &reply) {
            if (const auto paths = reply.value<std::vector<std::string>>()) {
                for (const std::string &path : *paths)
                    adopt(path);
            }
            finished();
        });
    });
}

void FileOperationsMonitor::setUpdateInterval(std::chrono::milliseconds interval)
{
    m_updateInterval = std::max(interval, std::chrono::milliseconds(1));
    m_tick.setInterval(m_updateInterval);
}

void FileOperationsMonitor::adopt(const std::string &path)
{
    if (!m_bus || path.empty() || m_tasks.contains(path))
        return;
    const std::string activityId = fileOperationActivityId(path);
    if (activityId.empty())
        return;

    // A recycled path with the same activity id: drop the stale entry first.
    if (const auto existing = m_activityToPath.find(activityId);
        existing != m_activityToPath.end() && existing->second != path) {
        m_tasks.erase(existing->second);
        m_activityToPath.erase(existing);
    }

    TaskEntry entry;
    entry.path = path;
    entry.activityId = activityId;
    entry.task = dbus::Proxy(m_bus, kService, path, kTaskInterface);
    entry.firstSeen = std::chrono::steady_clock::now();
    // Subscribe before asking for the snapshot so no early update is lost.
    entry.changed = entry.task.onSignal("Changed", [this, path](const dbus::Message &message) {
        dbus::VariantMap update;
        if (message.read(update))
            onChanged(path, update);
    });
    entry.finishedSignal = entry.task.onSignal("Finished", [this, path](const dbus::Message &message) {
        dbus::VariantMap snapshot;
        if (message.read(snapshot))
            onFinished(path, snapshot);
    });

    const dbus::Proxy task = entry.task;
    const auto [it, inserted] = m_tasks.emplace(path, std::move(entry));
    if (!inserted)
        return;
    m_activityToPath[activityId] = path;
    // Keep the tick alive so a long-running task is noticed even if the
    // daemon never sends another signal.
    ensureTick();
    // Keep the tick alive so a long-running task is noticed even if the
    // daemon never sends another signal.
    ensureTick();

    // GetSnapshot fills the full state and is the task's first appearance.
    m_calls.track([this, path, task](std::function<void()> finished) {
        return task.callAsync("GetSnapshot", [this, path, finished](const dbus::Reply &reply) {
            if (const auto snapshot = reply.value<dbus::VariantMap>()) {
                const auto found = m_tasks.find(path);
                if (found != m_tasks.end()) {
                    mergeSnapshot(found->second.snapshot, *snapshot);
                    publishNow(found->second);
                }
            }
            finished();
        });
    });
}

void FileOperationsMonitor::onChanged(const std::string &path, const dbus::VariantMap &update)
{
    const auto it = m_tasks.find(path);
    if (it == m_tasks.end() || it->second.finished)
        return;
    mergeSnapshot(it->second.snapshot, update);
    // Progress ticks arrive up to ~12 times a second per task; coalesce them
    // onto the tick timer so the island is rebuilt at most at that cadence.
    it->second.dirty = true;
    ensureTick();
}

void FileOperationsMonitor::onFinished(const std::string &path, const dbus::VariantMap &snapshot)
{
    const auto it = m_tasks.find(path);
    if (it == m_tasks.end() || it->second.finished)
        return;
    TaskEntry &entry = it->second;
    mergeSnapshot(entry.snapshot, snapshot);
    entry.finished = true;
    entry.dirty = false;
    entry.canceling = false;

    // Reading the finished snapshot acknowledges the outcome so the daemon
    // can retire the task object instead of keeping it for five minutes.
    entry.task.send("GetSnapshot");

    FileOperationSnapshot parsed;
    fileOperationSnapshotFromMap(entry.snapshot, parsed);
    if (parsed.canceled) {
        // The user asked for it: the card goes at once.
        const std::string activityId = entry.activityId;
        m_activityToPath.erase(activityId);
        m_tasks.erase(it);
        if (hideActivity)
            hideActivity(activityId);
        return;
    }

    publishNow(entry);
    if (parsed.errorCode != 0) {
        // The error card stays until the user closes it; the task is over.
        m_activityToPath.erase(entry.activityId);
        m_tasks.erase(it);
        return;
    }
    // Success: keep the "Done" card briefly, then hide it.
    entry.hideAt = std::chrono::steady_clock::now() + m_finishedLinger;
    ensureTick();
}

void FileOperationsMonitor::publishNow(TaskEntry &entry)
{
    FileOperationSnapshot snapshot;
    if (!fileOperationSnapshotFromMap(entry.snapshot, snapshot))
        return;
    snapshot.canceling = entry.canceling;
    entry.dirty = false;
    IslandActivity activity = fileOperationActivity(entry.activityId, snapshot);
    if (snapshot.errorCode != 0) {
        // First error for this task: surface it, just once.
        if (!entry.errorPeeked) {
            entry.errorPeeked = true;
            activity.attention = IslandActivity::Attention::Interrupt;
        }
    } else if (!entry.finished && !entry.canceling) {
        // The long-running peek is armed and fired by tick(), which keeps
        // running until it has evaluated this task.
        if (snapshot.waitingForConflict) {
            // The operation is blocked on the user's choice: peek once per
            // conflict episode.
            if (!entry.conflictPeeked) {
                entry.conflictPeeked = true;
                activity.attention = IslandActivity::Attention::Peek;
            }
        } else {
            entry.conflictPeeked = false; // re-arm for a future conflict
        }
    }
    if (entry.peekPending) {
        entry.peekPending = false;
        activity.attention = IslandActivity::Attention::Peek;
    }
    if (showActivity)
        showActivity(std::move(activity));
}

void FileOperationsMonitor::armLongRunningPeek(TaskEntry &entry, std::chrono::steady_clock::time_point now)
{
    if (entry.peeked || entry.finished || entry.canceling)
        return;
    if (now - entry.firstSeen < kPeekDelay)
        return;
    // One evaluation per task, whether or not it ends up peeking: small and
    // instant tasks never pop the island open.
    entry.peeked = true;
    FileOperationSnapshot snapshot;
    if (!fileOperationSnapshotFromMap(entry.snapshot, snapshot))
        return;
    const bool significant = snapshot.progress.totalsKnown
        && (snapshot.progress.totalBytes >= kPeekTotalBytes || snapshot.progress.totalItems >= kPeekTotalItems);
    if (significant) {
        entry.peekPending = true;
        entry.dirty = true;
    }
}

void FileOperationsMonitor::tick()
{
    const auto now = std::chrono::steady_clock::now();
    for (auto it = m_tasks.begin(); it != m_tasks.end();) {
        TaskEntry &entry = it->second;
        if (entry.finished) {
            if (now >= entry.hideAt) {
                const std::string activityId = entry.activityId;
                m_activityToPath.erase(activityId);
                it = m_tasks.erase(it);
                if (hideActivity)
                    hideActivity(activityId);
                continue;
            }
            ++it;
            continue;
        }
        armLongRunningPeek(entry, now);
        if (entry.dirty)
            publishNow(entry);
        ++it;
    }
    const bool keepTicking = std::any_of(m_tasks.begin(), m_tasks.end(), [](const auto &item) {
        // Running tasks keep the timer alive until the long-running peek
        // has been evaluated at least once.
        return item.second.dirty || item.second.finished
            || (!item.second.finished && !item.second.peeked);
    });
    if (!keepTicking)
        m_tick.stop();
}

void FileOperationsMonitor::ensureTick()
{
    if (!m_tick.isActive())
        m_tick.start();
}

bool FileOperationsMonitor::handleAction(const std::string &activityId, const std::string &actionId)
{
    const auto mapped = m_activityToPath.find(activityId);
    if (mapped == m_activityToPath.end())
        return false;
    const auto it = m_tasks.find(mapped->second);
    if (it == m_tasks.end())
        return false;
    if (actionId == "close") {
        // The user dismissed the card: forget the task so the next progress
        // tick does not bring it straight back.
        m_activityToPath.erase(mapped);
        m_tasks.erase(it);
        return true;
    }
    if (actionId != "cancel" || it->second.finished)
        return false;
    it->second.canceling = true;
    it->second.task.send("Cancel");
    it->second.dirty = true;
    ensureTick();
    return true;
}

} // namespace bayu::shell
