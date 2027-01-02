// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/downloads/downloads_monitor.h"

#include <algorithm>
#include <cstdint>
#include <utility>

#include "base/logging.h"

namespace bayu::shell {

namespace dbus = base::dbus;

namespace {

// A download has to be at least this big before the island peeks open for
// it; smaller downloads finish too quickly to be worth a pop-up.
constexpr uint64_t kPeekTotalBytes = 10 * 1024 * 1024; // 10 MB
// ... and it has to still be running this long after it first appeared.
constexpr auto kPeekDelay = std::chrono::milliseconds(1200);

constexpr const char *kServiceName = "org.bayu.Downloads";
constexpr const char *kServicePath = "/org/bayu/Downloads";
constexpr const char *kServiceInterface = "org.bayu.Downloads";

const base::LogCategory cfDownloads("bayu.shell.downloads");

} // namespace

DownloadsMonitor::DownloadsMonitor(dbus::Connection *bus)
    : m_bus(bus)
{
    m_tick.setSingleShot(false);
    m_tick.setInterval(m_updateInterval);
    m_tick.onTimeout = [this] { tick(); };
}

DownloadsMonitor::~DownloadsMonitor()
{
    if (m_object && m_bus)
        m_bus->releaseName(kServiceName);
    m_object.reset();
}

bool DownloadsMonitor::registerService()
{
    if (m_object)
        return true;
    if (!m_bus)
        return false;
    auto object = std::make_unique<dbus::Object>(m_bus, kServicePath, kServiceInterface);
    object->addMethod("Create", [this](dbus::VariantMap properties) { return create(properties); },
                       dbus::ArgumentNames {{"properties"}, {"id"}});
    object->addMethod("Update", [this](std::string id, dbus::VariantMap properties) { update(id, properties); },
                       dbus::ArgumentNames {{"id", "properties"}, {}});
    object->addMethod("Finish", [this](std::string id, bool canceled, std::string error) {
        finish(id, canceled, error);
    },
                       dbus::ArgumentNames {{"id", "canceled", "error"}, {}});
    object->addSignal("CancelRequested", "s", {"id"});
    if (!object->publish() || !m_bus->requestName(kServiceName, dbus::Connection::DoNotQueue)) {
        CF_WARNING(cfDownloads) << "Cannot own org.bayu.Downloads";
        return false;
    }
    m_object = std::move(object);
    return true;
}

void DownloadsMonitor::setUpdateInterval(std::chrono::milliseconds interval)
{
    m_updateInterval = std::max(interval, std::chrono::milliseconds(1));
    m_tick.setInterval(m_updateInterval);
}

std::string DownloadsMonitor::create(const dbus::VariantMap &properties)
{
    const std::string id = std::to_string(m_nextId++);
    DownloadEntry entry;
    entry.id = id;
    entry.activityId = downloadActivityId(id);
    entry.properties = properties;
    entry.firstSeen = std::chrono::steady_clock::now();
    auto [it, inserted] = m_downloads.emplace(id, std::move(entry));
    if (!inserted)
        return {};
    m_activityToId[it->second.activityId] = id;
    publishNow(it->second);
    // Keep the tick alive so a large download is noticed even if the producer
    // never sends another update.
    ensureTick();
    return id;
}

void DownloadsMonitor::update(const std::string &id, const dbus::VariantMap &properties)
{
    const auto it = m_downloads.find(id);
    if (it == m_downloads.end() || it->second.finished || it->second.dismissed)
        return;
    for (const auto &[key, value] : properties)
        it->second.properties[key] = value;
    // Progress updates can arrive many times a second; coalesce them onto the
    // tick timer so the island is rebuilt at most at that cadence.
    it->second.dirty = true;
    ensureTick();
}

void DownloadsMonitor::finish(const std::string &id, bool canceled, const std::string &error)
{
    const auto it = m_downloads.find(id);
    if (it == m_downloads.end() || it->second.finished)
        return;
    DownloadEntry &entry = it->second;
    entry.finished = true;
    entry.canceled = canceled;
    entry.error = error;
    entry.dirty = false;
    entry.canceling = false;
    if (entry.dismissed || (canceled && error.empty())) {
        // The user dismissed it, or asked for the cancel: the card goes at
        // once.
        eraseEntry(id);
        return;
    }
    publishNow(entry);
    if (!error.empty()) {
        // The error card stays until the user closes it.
        return;
    }
    // Success: keep the "Download complete" card briefly, then hide it.
    entry.hideAt = std::chrono::steady_clock::now() + m_finishedLinger;
    ensureTick();
}

void DownloadsMonitor::eraseEntry(const std::string &id)
{
    const auto it = m_downloads.find(id);
    if (it == m_downloads.end())
        return;
    const std::string activityId = it->second.activityId;
    m_activityToId.erase(activityId);
    m_downloads.erase(it);
    if (hideActivity)
        hideActivity(activityId);
}

void DownloadsMonitor::publishNow(DownloadEntry &entry)
{
    DownloadSnapshot snapshot;
    downloadSnapshotFromMap(entry.properties, snapshot);
    snapshot.finished = entry.finished;
    snapshot.canceled = entry.canceled;
    snapshot.error = entry.error;
    snapshot.canceling = entry.canceling;
    entry.dirty = false;
    IslandActivity activity = downloadActivity(entry.activityId, snapshot);
    if (!snapshot.error.empty()) {
        // First error for this download: surface it, just once.
        if (!entry.errorPeeked) {
            entry.errorPeeked = true;
            activity.attention = IslandActivity::Attention::Interrupt;
        }
    }
    if (entry.peekPending) {
        entry.peekPending = false;
        activity.attention = IslandActivity::Attention::Peek;
    }
    if (showActivity)
        showActivity(std::move(activity));
}

void DownloadsMonitor::armLongRunningPeek(DownloadEntry &entry, std::chrono::steady_clock::time_point now)
{
    if (entry.peeked || entry.finished || entry.dismissed || entry.canceling)
        return;
    if (now - entry.firstSeen < kPeekDelay)
        return;
    // One evaluation per download, whether or not it ends up peeking: small
    // and instant downloads never pop the island open.
    entry.peeked = true;
    DownloadSnapshot snapshot;
    if (!downloadSnapshotFromMap(entry.properties, snapshot))
        return;
    if (snapshot.bytesTotal >= kPeekTotalBytes) {
        entry.peekPending = true;
        entry.dirty = true;
    }
}

void DownloadsMonitor::tick()
{
    const auto now = std::chrono::steady_clock::now();
    for (auto it = m_downloads.begin(); it != m_downloads.end();) {
        DownloadEntry &entry = it->second;
        if (entry.finished) {
            if (entry.hideAt != std::chrono::steady_clock::time_point{} && now >= entry.hideAt) {
                const std::string activityId = entry.activityId;
                m_activityToId.erase(activityId);
                it = m_downloads.erase(it);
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
    const bool keepTicking = std::any_of(m_downloads.begin(), m_downloads.end(), [](const auto &item) {
        const DownloadEntry &entry = item.second;
        if (entry.dirty)
            return true;
        if (entry.finished)
            return entry.hideAt != std::chrono::steady_clock::time_point{};
        // Running downloads keep the timer alive until the long-running peek
        // has been evaluated at least once.
        return !entry.peeked && !entry.canceling && !entry.dismissed;
    });
    if (!keepTicking)
        m_tick.stop();
}

void DownloadsMonitor::ensureTick()
{
    if (!m_tick.isActive())
        m_tick.start();
}

bool DownloadsMonitor::handleAction(const std::string &activityId, const std::string &actionId)
{
    const auto mapped = m_activityToId.find(activityId);
    if (mapped == m_activityToId.end())
        return false;
    const auto it = m_downloads.find(mapped->second);
    if (it == m_downloads.end())
        return false;
    DownloadEntry &entry = it->second;
    if (actionId == "close") {
        // The user dismissed the card: remember it so later progress does not
        // bring it straight back.
        entry.dismissed = true;
        entry.dirty = false;
        if (hideActivity)
            hideActivity(activityId);
        if (entry.finished) {
            m_activityToId.erase(mapped);
            m_downloads.erase(it);
        }
        return true;
    }
    if (actionId != "cancel" || entry.finished)
        return false;
    const std::string id = entry.id;
    entry.canceling = true;
    entry.dirty = true;
    if (onCancelRequested)
        onCancelRequested(id);
    if (m_object)
        m_object->emitSignal("CancelRequested", id);
    ensureTick();
    return true;
}

} // namespace bayu::shell
