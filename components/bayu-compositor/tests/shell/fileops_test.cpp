// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The file manager's operations mirrored into the island: the pure snapshot
// mapper, and the monitor following a fake org.bayu.FileOperations daemon on
// a private session bus.

#include <algorithm>
#include <chrono>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "base/dbus.h"
#include "core/main_loop.h"
#include "dbus_test_client.h"
#include "loop_test_util.h"
#include "shell/fileops/file_operation_activity.h"
#include "shell/fileops/file_operations_monitor.h"
#include "shell/island/island_activity.h"

using namespace bayu;
namespace dbus = base::dbus;
using namespace bayu::shell;

namespace {

dbus::Connection *sessionBus()
{
    return dbus::Connection::session(core::mainLoop());
}

dbus::VariantMap progressMap(bool preparing, bool totalsKnown, uint64_t processedBytes, uint64_t totalBytes,
                             uint64_t processedItems, uint64_t totalItems,
                             const std::string &currentPath = {})
{
    return {
        {"preparing", dbus::Variant(preparing)},
        {"totalsKnown", dbus::Variant(totalsKnown)},
        {"processedBytes", dbus::Variant(processedBytes)},
        {"totalBytes", dbus::Variant(totalBytes)},
        {"processedItems", dbus::Variant(processedItems)},
        {"totalItems", dbus::Variant(totalItems)},
        {"elapsedMs", dbus::Variant(int64_t(1200))},
        {"currentPath", dbus::Variant(currentPath)},
    };
}

dbus::VariantMap copySnapshot(uint64_t processedBytes, uint64_t totalBytes)
{
    return {
        {"operationName", dbus::Variant(std::string("copy"))},
        {"sourceCount", dbus::Variant(int32_t(1))},
        {"sourceName", dbus::Variant(std::string("video.mp4"))},
        {"destinationName", dbus::Variant(std::string("Videos"))},
        {"progress", dbus::Variant(progressMap(false, true, processedBytes, totalBytes, 1, 1))},
        {"finished", dbus::Variant(false)},
        {"waitingForConflict", dbus::Variant(false)},
        {"waitingForPassword", dbus::Variant(false)},
        {"canceled", dbus::Variant(false)},
        {"errorCode", dbus::Variant(int32_t(0))},
        {"errorString", dbus::Variant(std::string())},
    };
}

// A fake org.bayu.FileOperations daemon: Manager1 with TaskPaths/TaskAdded,
// and per-task Task1 objects with GetSnapshot/Cancel and Changed/Finished.
class FakeFileOperations
{
public:
    explicit FakeFileOperations(dbus::Connection *bus)
        : m_bus(bus)
        , m_manager(bus, "/org/bayu/FileOperations", "org.bayu.FileOperations.Manager1")
    {
        m_manager.addMethod("TaskPaths", [this] { return m_paths; });
        m_manager.addSignal("TaskAdded", "s");
        EXPECT_TRUE(m_manager.publish());
        EXPECT_TRUE(m_bus->requestName("org.bayu.FileOperations"));
    }

    struct Task
    {
        std::unique_ptr<dbus::Object> object;
        dbus::VariantMap snapshot;
        int cancelCalls = 0;
    };

    std::string addTask(const std::string &id, const dbus::VariantMap &snapshot, bool announce = true)
    {
        const std::string path = "/org/bayu/FileOperations/tasks/" + id;
        auto task = std::make_unique<Task>();
        task->snapshot = snapshot;
        task->object = std::make_unique<dbus::Object>(m_bus, path, "org.bayu.FileOperations.Task1");
        Task *raw = task.get();
        task->object->addMethod("GetSnapshot", [raw] { return raw->snapshot; });
        task->object->addMethod("Cancel", [raw] { ++raw->cancelCalls; });
        task->object->addSignal("Changed", "a{sv}");
        task->object->addSignal("Finished", "a{sv}");
        EXPECT_TRUE(task->object->publish());
        m_tasks[path] = std::move(task);
        m_paths.push_back(path);
        if (announce)
            m_manager.emitSignal("TaskAdded", path);
        return path;
    }

    Task *task(const std::string &path)
    {
        const auto it = m_tasks.find(path);
        return it == m_tasks.end() ? nullptr : it->second.get();
    }

    void change(const std::string &path, const dbus::VariantMap &update)
    {
        Task *entry = task(path);
        ASSERT_NE(entry, nullptr);
        for (const auto &[key, value] : update)
            entry->snapshot[key] = value;
        entry->object->emitSignal("Changed", update);
    }

    void finish(const std::string &path, const dbus::VariantMap &update)
    {
        Task *entry = task(path);
        ASSERT_NE(entry, nullptr);
        for (const auto &[key, value] : update)
            entry->snapshot[key] = value;
        entry->object->emitSignal("Finished", entry->snapshot);
    }

private:
    dbus::Connection *m_bus;
    dbus::Object m_manager;
    std::vector<std::string> m_paths;
    std::map<std::string, std::unique_ptr<Task>> m_tasks;
};

} // namespace

// --- The pure mapper ------------------------------------------------------

TEST(FileOperationActivityTest, MapsByteProgressToAProgressActivity)
{
    FileOperationSnapshot snapshot;
    ASSERT_TRUE(fileOperationSnapshotFromMap(copySnapshot(500, 1000), snapshot));
    EXPECT_EQ(snapshot.operationName, "copy");
    EXPECT_EQ(snapshot.sourceCount, 1);
    EXPECT_EQ(snapshot.sourceName, "video.mp4");
    EXPECT_EQ(snapshot.destinationName, "Videos");
    EXPECT_EQ(snapshot.progress.processedBytes, 500u);
    EXPECT_EQ(snapshot.progress.totalBytes, 1000u);
    EXPECT_DOUBLE_EQ(fileOperationProgressPercent(snapshot), 50.0);

    const IslandActivity activity = fileOperationActivity("file-op-1", snapshot);
    EXPECT_EQ(activity.id, "file-op-1");
    EXPECT_EQ(activity.kind, IslandActivity::Kind::Progress);
    EXPECT_EQ(activity.category, IslandActivity::Category::LiveProgress);
    EXPECT_EQ(activity.priority, 22);
    EXPECT_NEAR(activity.progress, 50.0, 0.001);
    EXPECT_FALSE(activity.title.empty());
    EXPECT_NE(activity.title.find("video.mp4"), std::string::npos);
    EXPECT_NE(activity.title.find("Videos"), std::string::npos);
    EXPECT_FALSE(activity.subtitle.empty());
    ASSERT_EQ(activity.actions.size(), 1u);
    EXPECT_EQ(activity.actions[0].id, "cancel");
    EXPECT_FALSE(activity.actions[0].label.empty());
    EXPECT_EQ(activity.icon, "edit-copy");
    EXPECT_FALSE(activity.wantsFrames);
}

TEST(FileOperationActivityTest, ItemOperationsUseItemProgress)
{
    dbus::VariantMap map = copySnapshot(0, 0);
    map["operationName"] = dbus::Variant(std::string("delete"));
    map["sourceCount"] = dbus::Variant(int32_t(10));
    // Bytes are also present, but delete reports items.
    map["progress"] = dbus::Variant(progressMap(false, true, 900, 1000, 3, 10));
    FileOperationSnapshot snapshot;
    ASSERT_TRUE(fileOperationSnapshotFromMap(map, snapshot));
    EXPECT_DOUBLE_EQ(fileOperationProgressPercent(snapshot), 30.0);
    const IslandActivity activity = fileOperationActivity("file-op-2", snapshot);
    EXPECT_NEAR(activity.progress, 30.0, 0.001);
    EXPECT_NE(activity.title.find("10"), std::string::npos);
}

TEST(FileOperationActivityTest, FinishedSuccessIsDoneWithNoAction)
{
    dbus::VariantMap map = copySnapshot(1000, 1000);
    map["finished"] = dbus::Variant(true);
    FileOperationSnapshot snapshot;
    ASSERT_TRUE(fileOperationSnapshotFromMap(map, snapshot));
    EXPECT_DOUBLE_EQ(fileOperationProgressPercent(snapshot), 100.0);
    const IslandActivity activity = fileOperationActivity("file-op-3", snapshot);
    EXPECT_NEAR(activity.progress, 100.0, 0.001);
    EXPECT_TRUE(activity.actions.empty());
    EXPECT_EQ(activity.category, IslandActivity::Category::LiveProgress);
}

TEST(FileOperationActivityTest, ErrorCardRaisesCategoryAndKeepsTheMessage)
{
    dbus::VariantMap map = copySnapshot(100, 1000);
    map["finished"] = dbus::Variant(true);
    map["errorCode"] = dbus::Variant(int32_t(1));
    map["errorString"] = dbus::Variant(std::string("Disk penuh"));
    FileOperationSnapshot snapshot;
    ASSERT_TRUE(fileOperationSnapshotFromMap(map, snapshot));
    EXPECT_EQ(snapshot.errorCode, 1);
    const IslandActivity activity = fileOperationActivity("file-op-4", snapshot);
    EXPECT_EQ(activity.category, IslandActivity::Category::CriticalAlert);
    EXPECT_EQ(activity.priority, 24);
    EXPECT_TRUE(activity.accent.has_value());
    EXPECT_NE(activity.subtitle.find("Disk penuh"), std::string::npos);
    EXPECT_TRUE(activity.actions.empty());
}

TEST(FileOperationActivityTest, ConflictAndCanceledStates)
{
    dbus::VariantMap map = copySnapshot(0, 0);
    map["waitingForConflict"] = dbus::Variant(true);
    FileOperationSnapshot snapshot;
    ASSERT_TRUE(fileOperationSnapshotFromMap(map, snapshot));
    const IslandActivity waiting = fileOperationActivity("file-op-5", snapshot);
    // Still cancelable while waiting for the user's choice.
    ASSERT_EQ(waiting.actions.size(), 1u);
    EXPECT_EQ(waiting.actions[0].id, "cancel");

    map["waitingForConflict"] = dbus::Variant(false);
    map["finished"] = dbus::Variant(true);
    map["canceled"] = dbus::Variant(true);
    ASSERT_TRUE(fileOperationSnapshotFromMap(map, snapshot));
    EXPECT_TRUE(snapshot.canceled);
    const IslandActivity canceled = fileOperationActivity("file-op-5", snapshot);
    EXPECT_TRUE(canceled.actions.empty());
    EXPECT_EQ(canceled.category, IslandActivity::Category::LiveProgress);
}

TEST(FileOperationActivityTest, DerivesActivityIdsFromTaskPaths)
{
    EXPECT_EQ(fileOperationActivityId("/org/bayu/FileOperations/tasks/7"), "file-op-7");
    EXPECT_EQ(fileOperationActivityId("/org/bayu/FileOperations/tasks/abc-1/"), "file-op-abc-1");
    EXPECT_TRUE(fileOperationActivityId("").empty());
    EXPECT_TRUE(fileOperationActivityId("/").empty());
}

// --- The monitor against a fake daemon ------------------------------------

TEST(FileOperationsMonitorTest, AdoptsRunningTasksAndPublishesProgress)
{
    test::DBusTestClient client;
    FakeFileOperations fake(client.connection.get());
    // A task already running when the shell starts: only TaskPaths names it.
    const std::string path = fake.addTask("7", copySnapshot(100, 1000), /*announce=*/false);

    std::vector<IslandActivity> shown;
    std::vector<std::string> hidden;
    FileOperationsMonitor monitor(sessionBus());
    monitor.setUpdateInterval(std::chrono::milliseconds(5));
    monitor.setFinishedLinger(std::chrono::milliseconds(80));
    monitor.showActivity = [&](const IslandActivity &activity) { shown.push_back(activity); };
    monitor.hideActivity = [&](const std::string &id) { hidden.push_back(id); };
    monitor.start();

    ASSERT_TRUE(test::runUntil([&] { return !shown.empty(); }));
    EXPECT_EQ(shown.back().id, "file-op-7");
    EXPECT_NEAR(shown.back().progress, 10.0, 0.001);
    ASSERT_EQ(shown.back().actions.size(), 1u);
    EXPECT_EQ(shown.back().actions[0].id, "cancel");
    test::roundTrip(sessionBus());

    // A Changed update with a new progress map is coalesced and republished.
    fake.change(path, {{"progress", dbus::Variant(progressMap(false, true, 500, 1000, 1, 1))}});
    ASSERT_TRUE(test::runUntil([&] { return shown.back().progress >= 49.0; }));
    EXPECT_NEAR(shown.back().progress, 50.0, 0.001);

    // Cancel goes through the island's action hook to Task1.Cancel, and the
    // card shows "Stopping…" with the button gone.
    EXPECT_TRUE(monitor.handleAction("file-op-7", "cancel"));
    ASSERT_TRUE(test::runUntil([&] { return fake.task(path)->cancelCalls == 1; }));
    ASSERT_TRUE(test::runUntil([&] { return shown.back().actions.empty(); }));

    // The daemon confirms the cancellation: the card hides at once.
    fake.finish(path, {{"finished", dbus::Variant(true)}, {"canceled", dbus::Variant(true)}});
    ASSERT_TRUE(test::runUntil([&] { return hidden.size() == 1; }));
    EXPECT_EQ(hidden[0], "file-op-7");
}

TEST(FileOperationsMonitorTest, FinishedTaskShowsDoneThenHides)
{
    test::DBusTestClient client;
    FakeFileOperations fake(client.connection.get());

    std::vector<IslandActivity> shown;
    std::vector<std::string> hidden;
    FileOperationsMonitor monitor(sessionBus());
    monitor.setUpdateInterval(std::chrono::milliseconds(5));
    monitor.setFinishedLinger(std::chrono::milliseconds(80));
    monitor.showActivity = [&](const IslandActivity &activity) { shown.push_back(activity); };
    monitor.hideActivity = [&](const std::string &id) { hidden.push_back(id); };
    monitor.start();
    test::roundTrip(sessionBus());

    // A newly announced task is adopted through TaskAdded.
    const std::string path = fake.addTask("8", copySnapshot(250, 1000));
    ASSERT_TRUE(test::runUntil([&] { return !shown.empty() && shown.back().id == "file-op-8"; }));
    EXPECT_NEAR(shown.back().progress, 25.0, 0.001);
    test::roundTrip(sessionBus());

    fake.finish(path, {{"finished", dbus::Variant(true)},
                       {"progress", dbus::Variant(progressMap(false, true, 1000, 1000, 1, 1))}});
    ASSERT_TRUE(test::runUntil([&] { return shown.back().progress >= 99.0; }));
    EXPECT_NEAR(shown.back().progress, 100.0, 0.001);
    EXPECT_TRUE(shown.back().actions.empty());

    // The Done card lingers briefly, then hides.
    ASSERT_TRUE(test::runUntil([&] { return hidden.size() == 1; }));
    EXPECT_EQ(hidden[0], "file-op-8");
}

TEST(FileOperationsMonitorTest, ErrorCardStaysUntilDismissed)
{
    test::DBusTestClient client;
    FakeFileOperations fake(client.connection.get());

    std::vector<IslandActivity> shown;
    std::vector<std::string> hidden;
    FileOperationsMonitor monitor(sessionBus());
    monitor.setUpdateInterval(std::chrono::milliseconds(5));
    monitor.setFinishedLinger(std::chrono::milliseconds(40));
    monitor.showActivity = [&](const IslandActivity &activity) { shown.push_back(activity); };
    monitor.hideActivity = [&](const std::string &id) { hidden.push_back(id); };
    monitor.start();
    test::roundTrip(sessionBus());

    const std::string path = fake.addTask("9", copySnapshot(10, 100));
    ASSERT_TRUE(test::runUntil([&] { return !shown.empty() && shown.back().id == "file-op-9"; }));
    test::roundTrip(sessionBus());

    fake.finish(path, {{"finished", dbus::Variant(true)},
                       {"errorCode", dbus::Variant(int32_t(1))},
                       {"errorString", dbus::Variant(std::string("Disk penuh"))}});
    ASSERT_TRUE(test::runUntil([&] {
        return shown.back().category == IslandActivity::Category::CriticalAlert;
    }));
    EXPECT_NE(shown.back().subtitle.find("Disk penuh"), std::string::npos);
    EXPECT_TRUE(shown.back().actions.empty());

    // An error card stays; it is not auto-hidden like the Done card.
    test::runFor(std::chrono::milliseconds(150));
    EXPECT_TRUE(hidden.empty());
}

TEST(FileOperationsMonitorTest, ClosingTheCardStopsTrackingIt)
{
    test::DBusTestClient client;
    FakeFileOperations fake(client.connection.get());

    std::vector<IslandActivity> shown;
    FileOperationsMonitor monitor(sessionBus());
    monitor.setUpdateInterval(std::chrono::milliseconds(5));
    monitor.showActivity = [&](const IslandActivity &activity) { shown.push_back(activity); };
    monitor.start();
    test::roundTrip(sessionBus());

    const std::string path = fake.addTask("10", copySnapshot(10, 100));
    ASSERT_TRUE(test::runUntil([&] { return !shown.empty() && shown.back().id == "file-op-10"; }));
    test::roundTrip(sessionBus());

    // The island hides the card on Close and reports it; the monitor forgets
    // the task so a later progress tick does not bring it back.
    EXPECT_TRUE(monitor.handleAction("file-op-10", "close"));
    const size_t shownCount = shown.size();
    fake.change(path, {{"progress", dbus::Variant(progressMap(false, true, 50, 100, 1, 1))}});
    test::runFor(std::chrono::milliseconds(80));
    EXPECT_EQ(shown.size(), shownCount);
}

TEST(FileOperationsMonitorTest, LongRunningSignificantTaskPeeksOnce)
{
    test::DBusTestClient client;
    FakeFileOperations fake(client.connection.get());
    constexpr uint64_t kBig = uint64_t(200) * 1024 * 1024; // 200 MB
    const std::string path = fake.addTask("11", copySnapshot(0, kBig), /*announce=*/false);

    std::vector<IslandActivity> shown;
    FileOperationsMonitor monitor(sessionBus());
    monitor.setUpdateInterval(std::chrono::milliseconds(5));
    monitor.showActivity = [&](const IslandActivity &activity) { shown.push_back(activity); };
    monitor.start();
    ASSERT_TRUE(test::runUntil([&] { return !shown.empty(); }));
    EXPECT_EQ(shown.back().attention, IslandActivity::Attention::None); // nothing yet

    // The task keeps running well past the peek delay: one Peek, once.
    test::runFor(std::chrono::milliseconds(1600));
    const size_t peeks = std::count_if(shown.begin(), shown.end(), [](const IslandActivity &a) {
        return a.attention == IslandActivity::Attention::Peek;
    });
    EXPECT_EQ(peeks, 1u);
}

TEST(FileOperationsMonitorTest, SmallTaskNeverPeeks)
{
    test::DBusTestClient client;
    FakeFileOperations fake(client.connection.get());
    const std::string path = fake.addTask("12", copySnapshot(0, 512), /*announce=*/false);

    std::vector<IslandActivity> shown;
    FileOperationsMonitor monitor(sessionBus());
    monitor.setUpdateInterval(std::chrono::milliseconds(5));
    monitor.showActivity = [&](const IslandActivity &activity) { shown.push_back(activity); };
    monitor.start();
    ASSERT_TRUE(test::runUntil([&] { return !shown.empty(); }));
    test::runFor(std::chrono::milliseconds(1600));
    const size_t surfaced = std::count_if(shown.begin(), shown.end(), [](const IslandActivity &a) {
        return a.attention != IslandActivity::Attention::None;
    });
    EXPECT_EQ(surfaced, 0u);
}

TEST(FileOperationsMonitorTest, ConflictPeeksImmediatelyAndOnlyOncePerEpisode)
{
    test::DBusTestClient client;
    FakeFileOperations fake(client.connection.get());
    const std::string path = fake.addTask("13", copySnapshot(10, 100), /*announce=*/false);

    std::vector<IslandActivity> shown;
    FileOperationsMonitor monitor(sessionBus());
    monitor.setUpdateInterval(std::chrono::milliseconds(5));
    monitor.showActivity = [&](const IslandActivity &activity) { shown.push_back(activity); };
    monitor.start();
    ASSERT_TRUE(test::runUntil([&] { return !shown.empty(); }));
    test::roundTrip(sessionBus());

    fake.change(path, {{"waitingForConflict", dbus::Variant(true)}});
    ASSERT_TRUE(test::runUntil([&] {
        return !shown.empty() && shown.back().attention == IslandActivity::Attention::Peek;
    }));
    // A further progress tick during the same conflict does not re-peek.
    fake.change(path, {{"progress", dbus::Variant(progressMap(false, true, 20, 100, 1, 1))}});
    test::runFor(std::chrono::milliseconds(100));
    const size_t peeks = std::count_if(shown.begin(), shown.end(), [](const IslandActivity &a) {
        return a.attention == IslandActivity::Attention::Peek;
    });
    EXPECT_EQ(peeks, 1u);
}

TEST(FileOperationsMonitorTest, ErrorPeeksInterruptOnce)
{
    test::DBusTestClient client;
    FakeFileOperations fake(client.connection.get());
    const std::string path = fake.addTask("14", copySnapshot(10, 100), /*announce=*/false);

    std::vector<IslandActivity> shown;
    FileOperationsMonitor monitor(sessionBus());
    monitor.setUpdateInterval(std::chrono::milliseconds(5));
    monitor.showActivity = [&](const IslandActivity &activity) { shown.push_back(activity); };
    monitor.start();
    ASSERT_TRUE(test::runUntil([&] { return !shown.empty(); }));
    test::roundTrip(sessionBus());

    fake.finish(path, {{"finished", dbus::Variant(true)},
                       {"errorCode", dbus::Variant(int32_t(1))},
                       {"errorString", dbus::Variant(std::string("Disk penuh"))}});
    ASSERT_TRUE(test::runUntil([&] {
        return !shown.empty() && shown.back().attention == IslandActivity::Attention::Interrupt;
    }));
    EXPECT_EQ(shown.back().category, IslandActivity::Category::CriticalAlert);
}
