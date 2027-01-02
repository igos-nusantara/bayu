// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Downloads registered over org.bayu.Downloads and mirrored into the island:
// the pure snapshot mapper, and the monitor and its D-Bus service on a
// private session bus.

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "base/dbus.h"
#include "core/main_loop.h"
#include "dbus_test_client.h"
#include "loop_test_util.h"
#include "shell/downloads/download_activity.h"
#include "shell/downloads/downloads_monitor.h"
#include "shell/island/island_activity.h"

using namespace bayu;
namespace dbus = base::dbus;
using namespace bayu::shell;

namespace {

dbus::Connection *sessionBus()
{
    return dbus::Connection::session(core::mainLoop());
}

dbus::VariantMap downloadMap(const std::string &name, uint64_t done, uint64_t total)
{
    return {
        {"name", dbus::Variant(name)},
        {"bytesDone", dbus::Variant(done)},
        {"bytesTotal", dbus::Variant(total)},
    };
}

} // namespace

// --- The pure mapper ------------------------------------------------------

TEST(DownloadActivityTest, MapsByteProgressToACyanProgressActivity)
{
    DownloadSnapshot snapshot;
    ASSERT_TRUE(downloadSnapshotFromMap({
        {"name", dbus::Variant(std::string("bayu-kernel-6.12.pkg"))},
        {"bytesDone", dbus::Variant(uint64_t(48'000'000))},
        {"bytesTotal", dbus::Variant(uint64_t(120'000'000))},
    }, snapshot));
    EXPECT_EQ(snapshot.name, "bayu-kernel-6.12.pkg");
    EXPECT_EQ(snapshot.bytesDone, 48'000'000u);
    EXPECT_EQ(snapshot.bytesTotal, 120'000'000u);
    EXPECT_DOUBLE_EQ(downloadProgressPercent(snapshot), 40.0);
    EXPECT_EQ(downloadActivityId("7"), "download-7");

    const IslandActivity activity = downloadActivity("download-7", snapshot);
    EXPECT_EQ(activity.id, "download-7");
    EXPECT_EQ(activity.kind, IslandActivity::Kind::Progress);
    EXPECT_EQ(activity.category, IslandActivity::Category::LiveProgress);
    EXPECT_EQ(activity.priority, 22);
    EXPECT_NEAR(activity.progress, 40.0, 0.001);
    EXPECT_EQ(activity.icon, "folder-download");
    EXPECT_EQ(activity.accent, 0x38BDF8u);
    EXPECT_NE(activity.title.find("bayu-kernel-6.12.pkg"), std::string::npos);
    EXPECT_NE(activity.subtitle.find("48"), std::string::npos);
    EXPECT_NE(activity.subtitle.find("120"), std::string::npos);
    ASSERT_EQ(activity.actions.size(), 1u);
    EXPECT_EQ(activity.actions[0].id, "cancel");
    EXPECT_FALSE(activity.actions[0].label.empty());
    EXPECT_FALSE(activity.wantsFrames);
}

TEST(DownloadActivityTest, EmptyOrMalformedMapKeepsDefaults)
{
    DownloadSnapshot snapshot;
    EXPECT_FALSE(downloadSnapshotFromMap({}, snapshot));
    EXPECT_TRUE(downloadSnapshotFromMap({{"name", dbus::Variant(std::string("a.zip"))}}, snapshot));
    EXPECT_EQ(snapshot.name, "a.zip");
    EXPECT_EQ(snapshot.bytesDone, 0u);
    EXPECT_EQ(snapshot.bytesTotal, 0u);
    EXPECT_DOUBLE_EQ(snapshot.progress, 0.0);
}

TEST(DownloadActivityTest, UsesReportedPercentageWhenTotalIsUnknown)
{
    DownloadSnapshot snapshot;
    snapshot.name = "firmware.img";
    snapshot.progress = 65.0;
    EXPECT_DOUBLE_EQ(downloadProgressPercent(snapshot), 65.0);
    const IslandActivity activity = downloadActivity("download-1", snapshot);
    EXPECT_NEAR(activity.progress, 65.0, 0.001);
    EXPECT_EQ(activity.accent, 0x38BDF8u);
    EXPECT_TRUE(activity.subtitle.empty());
}

TEST(DownloadActivityTest, ReportedSubtitleShowsWhenTotalIsUnknown)
{
    DownloadSnapshot snapshot;
    snapshot.name = "firmware.img";
    snapshot.subtitle = "Langkah 2 dari 3";
    const IslandActivity activity = downloadActivity("download-1", snapshot);
    EXPECT_EQ(activity.subtitle, "Langkah 2 dari 3");
}

TEST(DownloadActivityTest, FinishedDownloadIsGreenAtHundredPercentWithNoAction)
{
    DownloadSnapshot snapshot;
    snapshot.name = "bayu-notes-2.4.tar.zst";
    snapshot.bytesDone = 50;
    snapshot.bytesTotal = 100;
    snapshot.finished = true;
    const IslandActivity activity = downloadActivity("download-2", snapshot);
    EXPECT_NEAR(activity.progress, 100.0, 0.001);
    EXPECT_EQ(activity.category, IslandActivity::Category::LiveProgress);
    EXPECT_EQ(activity.accent, 0x2FB457u);
    EXPECT_EQ(activity.title, "Download complete");
    EXPECT_EQ(activity.subtitle, "bayu-notes-2.4.tar.zst");
    EXPECT_TRUE(activity.actions.empty());
}

TEST(DownloadActivityTest, CanceledDownloadIsGrayWithNoAction)
{
    DownloadSnapshot snapshot;
    snapshot.name = "bayu-notes-2.4.tar.zst";
    snapshot.finished = true;
    snapshot.canceled = true;
    // A cancellation reported alongside an error string still reads as canceled.
    snapshot.error = "Canceled";
    const IslandActivity activity = downloadActivity("download-3", snapshot);
    EXPECT_EQ(activity.accent, 0x7A818Cu);
    EXPECT_EQ(activity.title, "Download canceled");
    EXPECT_EQ(activity.subtitle, "bayu-notes-2.4.tar.zst");
    EXPECT_TRUE(activity.actions.empty());
}

TEST(DownloadActivityTest, FailedDownloadIsARedCriticalAlert)
{
    DownloadSnapshot snapshot;
    snapshot.name = "bayu-kernel-6.12.pkg";
    snapshot.finished = true;
    snapshot.error = "Koneksi terputus";
    const IslandActivity activity = downloadActivity("download-4", snapshot);
    EXPECT_EQ(activity.category, IslandActivity::Category::CriticalAlert);
    EXPECT_EQ(activity.priority, 24);
    EXPECT_EQ(activity.accent, 0xEF4444u);
    EXPECT_EQ(activity.title, "Download failed");
    EXPECT_EQ(activity.subtitle, "Koneksi terputus");
    EXPECT_TRUE(activity.actions.empty());
}

TEST(DownloadActivityTest, CancelingHidesTheCancelAction)
{
    DownloadSnapshot snapshot;
    snapshot.name = "bayu-kernel-6.12.pkg";
    snapshot.bytesTotal = 100;
    snapshot.canceling = true;
    const IslandActivity activity = downloadActivity("download-5", snapshot);
    EXPECT_EQ(activity.subtitle, "Canceling...");
    EXPECT_TRUE(activity.actions.empty());
}

TEST(DownloadActivityTest, CustomIconIsUsed)
{
    DownloadSnapshot snapshot;
    snapshot.name = "a.zip";
    snapshot.icon = "folder";
    const IslandActivity activity = downloadActivity("download-6", snapshot);
    EXPECT_EQ(activity.icon, "folder");
}

// --- The monitor and its D-Bus service ------------------------------------

TEST(DownloadsMonitorTest, ServiceRegistersAndReportsProgressThenHidesOnFinish)
{
    test::DBusTestClient client;
    std::vector<IslandActivity> shown;
    std::vector<std::string> hidden;
    DownloadsMonitor monitor(sessionBus());
    monitor.setUpdateInterval(std::chrono::milliseconds(5));
    monitor.setFinishedLinger(std::chrono::milliseconds(80));
    monitor.showActivity = [&](const IslandActivity &activity) { shown.push_back(activity); };
    monitor.hideActivity = [&](const std::string &id) { hidden.push_back(id); };
    ASSERT_TRUE(monitor.registerService());
    test::roundTrip(sessionBus());

    const std::string id = client.call("org.bayu.Downloads", "/org/bayu/Downloads", "org.bayu.Downloads",
                                        "Create", downloadMap("bayu-kernel-6.12.pkg", 0, 1000))
                                    .value<std::string>()
                                    .value_or(std::string());
    ASSERT_EQ(id, "1");
    ASSERT_TRUE(test::runUntil([&] { return !shown.empty(); }));
    EXPECT_EQ(shown.back().id, "download-1");
    EXPECT_NEAR(shown.back().progress, 0.0, 0.001);
    ASSERT_EQ(shown.back().actions.size(), 1u);
    EXPECT_EQ(shown.back().actions[0].id, "cancel");

    client.call("org.bayu.Downloads", "/org/bayu/Downloads", "org.bayu.Downloads", "Update", id,
                downloadMap("bayu-kernel-6.12.pkg", 400, 1000));
    ASSERT_TRUE(test::runUntil([&] { return shown.back().progress >= 39.0; }));
    EXPECT_NEAR(shown.back().progress, 40.0, 0.001);

    // Finishing shows the complete card, then hides it after the linger.
    client.call("org.bayu.Downloads", "/org/bayu/Downloads", "org.bayu.Downloads", "Finish", id, false,
                std::string());
    ASSERT_TRUE(test::runUntil([&] { return shown.back().title == "Download complete"; }));
    EXPECT_NEAR(shown.back().progress, 100.0, 0.001);
    EXPECT_TRUE(shown.back().actions.empty());
    ASSERT_TRUE(test::runUntil([&] { return hidden.size() == 1; }));
    EXPECT_EQ(hidden[0], "download-1");
}

TEST(DownloadsMonitorTest, CancelActionEmitsCancelRequestedAndHidesOnCanceledFinish)
{
    test::DBusTestClient client;
    client.listen("org.bayu.Downloads");
    std::vector<IslandActivity> shown;
    std::vector<std::string> hidden;
    DownloadsMonitor monitor(sessionBus());
    monitor.setUpdateInterval(std::chrono::milliseconds(5));
    monitor.showActivity = [&](const IslandActivity &activity) { shown.push_back(activity); };
    monitor.hideActivity = [&](const std::string &id) { hidden.push_back(id); };
    ASSERT_TRUE(monitor.registerService());
    test::roundTrip(sessionBus());

    const std::string id = client.call("org.bayu.Downloads", "/org/bayu/Downloads", "org.bayu.Downloads",
                                        "Create", downloadMap("bayu-kernel-6.12.pkg", 10, 1000))
                                    .value<std::string>()
                                    .value_or(std::string());
    ASSERT_TRUE(test::runUntil([&] { return !shown.empty(); }));

    EXPECT_TRUE(monitor.handleAction("download-" + id, "cancel"));
    ASSERT_TRUE(test::runUntil([&] { return !client.signalsSeen.empty(); }));
    EXPECT_EQ(client.signalsSeen.front().member(), "CancelRequested");
    std::string requestedId;
    ASSERT_TRUE(client.signalsSeen.front().read(requestedId));
    EXPECT_EQ(requestedId, id);
    ASSERT_TRUE(test::runUntil([&] { return shown.back().actions.empty(); }));

    client.call("org.bayu.Downloads", "/org/bayu/Downloads", "org.bayu.Downloads", "Finish", id, true,
                std::string());
    ASSERT_TRUE(test::runUntil([&] { return hidden.size() == 1; }));
    EXPECT_EQ(hidden[0], "download-" + id);
}

TEST(DownloadsMonitorTest, ErrorCardStaysUntilClosed)
{
    test::DBusTestClient client;
    std::vector<IslandActivity> shown;
    std::vector<std::string> hidden;
    DownloadsMonitor monitor(sessionBus());
    monitor.setUpdateInterval(std::chrono::milliseconds(5));
    monitor.setFinishedLinger(std::chrono::milliseconds(40));
    monitor.showActivity = [&](const IslandActivity &activity) { shown.push_back(activity); };
    monitor.hideActivity = [&](const std::string &id) { hidden.push_back(id); };
    ASSERT_TRUE(monitor.registerService());
    test::roundTrip(sessionBus());

    const std::string id = client.call("org.bayu.Downloads", "/org/bayu/Downloads", "org.bayu.Downloads",
                                        "Create", downloadMap("bayu-kernel-6.12.pkg", 10, 100))
                                    .value<std::string>()
                                    .value_or(std::string());
    ASSERT_TRUE(test::runUntil([&] { return !shown.empty(); }));
    client.call("org.bayu.Downloads", "/org/bayu/Downloads", "org.bayu.Downloads", "Finish", id, false,
                std::string("Disk penuh"));
    ASSERT_TRUE(test::runUntil([&] {
        return shown.back().category == IslandActivity::Category::CriticalAlert;
    }));
    EXPECT_EQ(shown.back().attention, IslandActivity::Attention::Interrupt);
    EXPECT_NE(shown.back().subtitle.find("Disk penuh"), std::string::npos);

    test::runFor(std::chrono::milliseconds(150));
    EXPECT_TRUE(hidden.empty());

    EXPECT_TRUE(monitor.handleAction("download-" + id, "close"));
    ASSERT_TRUE(test::runUntil([&] { return hidden.size() == 1; }));
    EXPECT_EQ(hidden[0], "download-" + id);
}

TEST(DownloadsMonitorTest, ClosingTheCardStopsTrackingIt)
{
    test::DBusTestClient client;
    std::vector<IslandActivity> shown;
    DownloadsMonitor monitor(sessionBus());
    monitor.setUpdateInterval(std::chrono::milliseconds(5));
    monitor.showActivity = [&](const IslandActivity &activity) { shown.push_back(activity); };
    ASSERT_TRUE(monitor.registerService());
    test::roundTrip(sessionBus());

    const std::string id = client.call("org.bayu.Downloads", "/org/bayu/Downloads", "org.bayu.Downloads",
                                        "Create", downloadMap("bayu-kernel-6.12.pkg", 10, 1000))
                                    .value<std::string>()
                                    .value_or(std::string());
    ASSERT_TRUE(test::runUntil([&] { return !shown.empty(); }));

    EXPECT_TRUE(monitor.handleAction("download-" + id, "close"));
    const size_t shownCount = shown.size();
    client.call("org.bayu.Downloads", "/org/bayu/Downloads", "org.bayu.Downloads", "Update", id,
                downloadMap("bayu-kernel-6.12.pkg", 500, 1000));
    test::runFor(std::chrono::milliseconds(80));
    EXPECT_EQ(shown.size(), shownCount);
}

TEST(DownloadsMonitorTest, LargeDownloadPeeksOnceAfterDelay)
{
    test::DBusTestClient client;
    std::vector<IslandActivity> shown;
    DownloadsMonitor monitor(sessionBus());
    monitor.setUpdateInterval(std::chrono::milliseconds(5));
    monitor.showActivity = [&](const IslandActivity &activity) { shown.push_back(activity); };
    ASSERT_TRUE(monitor.registerService());
    test::roundTrip(sessionBus());

    constexpr uint64_t kBig = uint64_t(200) * 1024 * 1024;
    client.call("org.bayu.Downloads", "/org/bayu/Downloads", "org.bayu.Downloads", "Create",
                downloadMap("big.iso", 0, kBig));
    ASSERT_TRUE(test::runUntil([&] { return !shown.empty(); }));
    EXPECT_EQ(shown.back().attention, IslandActivity::Attention::None);

    test::runFor(std::chrono::milliseconds(1600));
    const size_t peeks = std::count_if(shown.begin(), shown.end(), [](const IslandActivity &a) {
        return a.attention == IslandActivity::Attention::Peek;
    });
    EXPECT_EQ(peeks, 1u);
}

TEST(DownloadsMonitorTest, SmallDownloadNeverPeeks)
{
    test::DBusTestClient client;
    std::vector<IslandActivity> shown;
    DownloadsMonitor monitor(sessionBus());
    monitor.setUpdateInterval(std::chrono::milliseconds(5));
    monitor.showActivity = [&](const IslandActivity &activity) { shown.push_back(activity); };
    ASSERT_TRUE(monitor.registerService());
    test::roundTrip(sessionBus());

    client.call("org.bayu.Downloads", "/org/bayu/Downloads", "org.bayu.Downloads", "Create",
                downloadMap("small.zip", 0, 512));
    ASSERT_TRUE(test::runUntil([&] { return !shown.empty(); }));
    test::runFor(std::chrono::milliseconds(1600));
    const size_t surfaced = std::count_if(shown.begin(), shown.end(), [](const IslandActivity &a) {
        return a.attention != IslandActivity::Attention::None;
    });
    EXPECT_EQ(surfaced, 0u);
}

TEST(DownloadsMonitorTest, UnknownActivityActionIsNotHandled)
{
    DownloadsMonitor monitor(sessionBus());
    EXPECT_FALSE(monitor.handleAction("download-99", "cancel"));
}

TEST(DownloadsMonitorTest, InProcessCreateUpdateFinishWorksWithoutClients)
{
    std::vector<IslandActivity> shown;
    std::vector<std::string> hidden;
    DownloadsMonitor monitor(sessionBus());
    monitor.setUpdateInterval(std::chrono::milliseconds(5));
    monitor.setFinishedLinger(std::chrono::milliseconds(40));
    monitor.showActivity = [&](const IslandActivity &activity) { shown.push_back(activity); };
    monitor.hideActivity = [&](const std::string &id) { hidden.push_back(id); };
    ASSERT_TRUE(monitor.registerService());

    // How the compositor's system update download uses the service in-process.
    const std::string id = monitor.create({{"name", dbus::Variant(std::string("System updates"))},
                                          {"progress", dbus::Variant(0.0)}});
    ASSERT_FALSE(id.empty());
    monitor.update(id, {{"progress", dbus::Variant(50.0)}});
    ASSERT_TRUE(test::runUntil([&] { return !shown.empty() && shown.back().progress >= 49.0; }));
    EXPECT_NEAR(shown.back().progress, 50.0, 0.001);
    monitor.finish(id, false, std::string());
    ASSERT_TRUE(test::runUntil([&] { return shown.back().title == "Download complete"; }));
    ASSERT_TRUE(test::runUntil([&] { return hidden.size() == 1; }));
    EXPECT_EQ(hidden[0], "download-" + id);
}
