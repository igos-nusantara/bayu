// SPDX-License-Identifier: GPL-3.0-or-later
// DownloadReporter talks to org.bayu.Downloads: Create on the first update,
// Update after it, Finish at the end, and CancelRequested back to the key.

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <functional>
#include <future>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "base/dbus.h"
#include "base/event_loop.h"
#include "download_reporter.h"

namespace {

namespace dbus = bayu::base::dbus;

int failures = 0;

void expect(bool ok, const char* what)
{
    if (!ok) {
        fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

struct Recorded
{
    struct Finish
    {
        std::string id;
        bool canceled = false;
        std::string error;
    };

    std::mutex mutex;
    std::condition_variable changed;
    std::vector<std::pair<std::string, dbus::VariantMap>> creates;
    std::vector<std::pair<std::string, dbus::VariantMap>> updates;
    std::vector<Finish> finishes;

    template<typename Pred>
    bool waitFor(Pred pred)
    {
        std::unique_lock<std::mutex> lock(mutex);
        return changed.wait_for(lock, std::chrono::seconds(2), [&] { return pred(*this); });
    }
};

} // namespace

int main()
{
    Recorded recorded;
    std::promise<bool> ready;
    bayu::base::LoopHandle serviceHandle;
    std::function<void()> emitCancel;
    std::function<void()> quitService;

    std::thread serviceThread([&] {
        bayu::base::EventLoop loop;
        dbus::Connection* bus = dbus::Connection::session(&loop);
        if (!bus) {
            ready.set_value(false);
            return;
        }
        dbus::Object object(bus, "/org/bayu/Downloads", "org.bayu.Downloads");
        object.addMethod("Create", [&](dbus::VariantMap properties) -> std::string {
            std::lock_guard<std::mutex> lock(recorded.mutex);
            const std::string id = "id-" + std::to_string(recorded.creates.size() + 1);
            recorded.creates.emplace_back(id, std::move(properties));
            recorded.changed.notify_all();
            return id;
        });
        object.addMethod("Update", [&](std::string id, dbus::VariantMap properties) {
            std::lock_guard<std::mutex> lock(recorded.mutex);
            recorded.updates.emplace_back(std::move(id), std::move(properties));
            recorded.changed.notify_all();
        });
        object.addMethod("Finish", [&](std::string id, bool canceled, std::string error) {
            std::lock_guard<std::mutex> lock(recorded.mutex);
            recorded.finishes.push_back({std::move(id), canceled, std::move(error)});
            recorded.changed.notify_all();
        });
        object.addSignal("CancelRequested", "s");
        if (!object.publish() || !bus->requestName("org.bayu.Downloads", dbus::Connection::DoNotQueue)) {
            ready.set_value(false);
            return;
        }
        emitCancel = [&object] { object.emitSignal("CancelRequested", std::string("id-1")); };
        quitService = [&loop] { loop.quit(); };
        serviceHandle = loop.handle();
        ready.set_value(true);
        loop.run();
    });

    if (!ready.get_future().get()) {
        serviceThread.join();
        fprintf(stderr, "FAIL: could not own org.bayu.Downloads\n");
        return 1;
    }

    bayu::base::EventLoop loop;
    dbus::Connection* bus = dbus::Connection::session(&loop);
    expect(bus != nullptr, "session bus");
    if (!bus) {
        serviceHandle.post(quitService);
        serviceThread.join();
        return 1;
    }

    {
        store::DownloadReporter reporter(bus);
        std::string cancelKey;
        reporter.onCancelRequested = [&](const std::string& key) { cancelKey = key; };

        reporter.update("job:flathub:gimp",
                         {{"name", dbus::Variant(std::string("GIMP"))}, {"progress", dbus::Variant(10.0)}});
        expect(recorded.waitFor([](const Recorded& r) { return r.creates.size() == 1; }),
               "first update creates the download");
        {
            std::lock_guard<std::mutex> lock(recorded.mutex);
            expect(recorded.creates[0].first == "id-1", "Create returns the id");
            expect(recorded.creates[0].second.at("name").value(std::string()) == "GIMP", "Create sends the properties");
        }

        reporter.update("job:flathub:gimp", {{"progress", dbus::Variant(55.0)}});
        expect(recorded.waitFor([](const Recorded& r) { return r.updates.size() == 1; }),
               "later updates use Update");
        {
            std::lock_guard<std::mutex> lock(recorded.mutex);
            expect(recorded.updates[0].first == "id-1", "Update targets the returned id");
            expect(recorded.updates[0].second.at("progress").value(0.0) == 55.0, "Update sends the properties");
        }

        serviceHandle.post(emitCancel);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (cancelKey.empty() && std::chrono::steady_clock::now() < deadline) {
            loop.startTimer(std::chrono::milliseconds(10), false, [&loop] { loop.quit(); });
            loop.run();
        }
        expect(cancelKey == "job:flathub:gimp", "CancelRequested maps the id back to the producer key");

        reporter.finish("job:flathub:gimp", false, {});
        expect(recorded.waitFor([](const Recorded& r) { return r.finishes.size() == 1; }),
               "finish sends Finish");
        {
            std::lock_guard<std::mutex> lock(recorded.mutex);
            expect(recorded.finishes[0].id == "id-1" && !recorded.finishes[0].canceled
                       && recorded.finishes[0].error.empty(),
                   "Finish carries the id, canceled flag and error");
        }

        reporter.update("job:fdroid:app", {{"name", dbus::Variant(std::string("App"))}});
        expect(recorded.waitFor([](const Recorded& r) { return r.creates.size() == 2; }),
               "another key creates another download");
    }
    expect(recorded.waitFor([](const Recorded& r) { return r.finishes.size() == 2; }),
           "the destructor finishes active downloads");
    {
        std::lock_guard<std::mutex> lock(recorded.mutex);
        expect(recorded.finishes[1].id == "id-2" && recorded.finishes[1].canceled,
               "the destructor reports them canceled");
    }

    serviceHandle.post(quitService);
    serviceThread.join();

    if (failures)
        return 1;
    printf("ok\n");
    return 0;
}
