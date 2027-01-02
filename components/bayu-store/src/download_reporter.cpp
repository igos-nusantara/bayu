// SPDX-License-Identifier: GPL-3.0-or-later

#include "download_reporter.h"

#include <optional>

namespace store {

DownloadReporter::DownloadReporter(bayu::base::dbus::Connection* bus)
    : m_bus(bus ? bus : bayu::base::dbus::Connection::session())
    , m_service(m_bus, "org.bayu.Downloads", "/org/bayu/Downloads", "org.bayu.Downloads")
{
    m_cancel = m_service.onSignal("CancelRequested", [this](const bayu::base::dbus::Message& message) {
        std::string id;
        if (!message.read(id))
            return;
        const auto it = m_keys.find(id);
        if (it != m_keys.end() && onCancelRequested)
            onCancelRequested(it->second);
    });
}

DownloadReporter::~DownloadReporter()
{
    while (!m_ids.empty())
        finish(m_ids.begin()->first, true);
}

void DownloadReporter::update(const std::string& key, const bayu::base::dbus::VariantMap& properties)
{
    const auto it = m_ids.find(key);
    if (it == m_ids.end()) {
        const bayu::base::dbus::Reply reply = m_service.call("Create", properties);
        const std::optional<std::string> id = reply.value<std::string>();
        if (!id || id->empty())
            return;
        m_ids[key] = *id;
        m_keys[*id] = key;
        return;
    }
    m_service.send("Update", it->second, properties);
}

void DownloadReporter::finish(const std::string& key, bool canceled, const std::string& error)
{
    const auto it = m_ids.find(key);
    if (it == m_ids.end())
        return;
    m_service.send("Finish", it->second, canceled, error);
    m_keys.erase(it->second);
    m_ids.erase(it);
}

}
