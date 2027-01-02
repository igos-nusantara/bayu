// SPDX-License-Identifier: GPL-3.0-or-later
// Reports downloads to the shell's Dynamic Island over org.bayu.Downloads.

#pragma once

#include <functional>
#include <map>
#include <string>

#include "base/dbus.h"

namespace store {

// A download on the island: created on the first update, updated while it
// runs and finished when it ends. The island's Cancel action comes back
// through onCancelRequested with the producer's key.
class DownloadReporter
{
public:
    explicit DownloadReporter(bayu::base::dbus::Connection* bus = nullptr);
    ~DownloadReporter();

    DownloadReporter(const DownloadReporter&) = delete;
    DownloadReporter& operator=(const DownloadReporter&) = delete;

    // Properties are merged by the shell (name, subtitle, icon, bytesDone,
    // bytesTotal, progress).
    void update(const std::string& key, const bayu::base::dbus::VariantMap& properties);
    void finish(const std::string& key, bool canceled = false, const std::string& error = {});

    // Called with the producer's key when the user presses Cancel on the card.
    std::function<void(const std::string& key)> onCancelRequested;

private:
    bayu::base::dbus::Connection* m_bus = nullptr;
    bayu::base::dbus::Proxy m_service;
    bayu::base::dbus::Match m_cancel;
    std::map<std::string, std::string> m_ids;
    std::map<std::string, std::string> m_keys;
};

}
