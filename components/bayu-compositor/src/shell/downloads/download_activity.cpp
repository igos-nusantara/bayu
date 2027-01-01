// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/downloads/download_activity.h"

#include <algorithm>
#include <cctype>

#include "base/i18n.h"
#include "base/locale.h"

namespace bayu::shell {

namespace dbus = base::dbus;
using bayu::i18n::format;
using bayu::i18n::tr;

namespace {

std::string stringOf(const dbus::VariantMap &map, const char *key)
{
    const auto it = map.find(key);
    return it == map.end() ? std::string() : it->second.value<std::string>();
}

uint64_t unsignedOf(const dbus::VariantMap &map, const char *key)
{
    const auto it = map.find(key);
    if (it == map.end())
        return 0;
    if (const auto value = it->second.get<int64_t>())
        return uint64_t(std::max<int64_t>(0, *value));
    if (const auto value = it->second.get<uint64_t>())
        return *value;
    if (const auto value = it->second.get<int32_t>())
        return uint64_t(std::max<int32_t>(0, *value));
    if (const auto value = it->second.get<uint32_t>())
        return *value;
    return 0;
}

double doubleOf(const dbus::VariantMap &map, const char *key)
{
    const auto it = map.find(key);
    if (it == map.end())
        return 0.0;
    if (const auto value = it->second.get<double>())
        return *value;
    if (const auto value = it->second.get<int64_t>())
        return double(*value);
    if (const auto value = it->second.get<uint64_t>())
        return double(*value);
    if (const auto value = it->second.get<int32_t>())
        return double(*value);
    if (const auto value = it->second.get<uint32_t>())
        return double(*value);
    return 0.0;
}

constexpr uint32_t kAccentDownload = 0x38BDF8u; // cyan: Downloads (mockup token)
constexpr uint32_t kAccentComplete = 0x2FB457u; // green: Completed
constexpr uint32_t kAccentCanceled = 0x7A818Cu; // gray: neutral
constexpr uint32_t kAccentError = 0xEF4444u;    // red: Error (mockup token)

} // namespace

bool downloadSnapshotFromMap(const dbus::VariantMap &map, DownloadSnapshot &out)
{
    out = DownloadSnapshot{};
    if (map.empty())
        return false;
    out.name = stringOf(map, "name");
    out.subtitle = stringOf(map, "subtitle");
    out.icon = stringOf(map, "icon");
    out.bytesDone = unsignedOf(map, "bytesDone");
    out.bytesTotal = unsignedOf(map, "bytesTotal");
    out.progress = doubleOf(map, "progress");
    return true;
}

std::string downloadActivityId(const std::string &id)
{
    if (id.empty())
        return {};
    std::string result = "download-";
    for (const char c : id) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_')
            result.push_back(c);
        else
            result.push_back('-');
    }
    return result;
}

double downloadProgressPercent(const DownloadSnapshot &snapshot)
{
    if (snapshot.finished && !snapshot.canceled)
        return 100.0;
    if (snapshot.bytesTotal > 0)
        return std::clamp(double(snapshot.bytesDone) / double(snapshot.bytesTotal) * 100.0, 0.0, 100.0);
    return std::clamp(snapshot.progress, 0.0, 100.0);
}

IslandActivity downloadActivity(const std::string &activityId, const DownloadSnapshot &snapshot)
{
    IslandActivity activity;
    activity.id = activityId;
    activity.kind = IslandActivity::Kind::Progress;
    const bool error = !snapshot.error.empty();
    activity.category = error ? IslandActivity::Category::CriticalAlert
                               : IslandActivity::Category::LiveProgress;
    // Between privacy (25) and the local timer (20); an error rises to 24 so
    // it sits just under privacy but above every routine progress task.
    activity.priority = error ? 24 : 22;
    activity.icon = snapshot.icon.empty() ? std::string("folder-download") : snapshot.icon;
    activity.progress = IslandActivity::clampPercent(downloadProgressPercent(snapshot));

    const std::string displayName = snapshot.name.empty() ? std::string(tr("download")) : snapshot.name;
    if (snapshot.finished && snapshot.canceled) {
        activity.title = tr("Download canceled");
        activity.subtitle = snapshot.subtitle.empty() ? snapshot.name : snapshot.subtitle;
        activity.accent = kAccentCanceled;
    } else if (!snapshot.error.empty()) {
        activity.title = tr("Download failed");
        activity.subtitle = snapshot.error;
        activity.accent = kAccentError;
    } else if (snapshot.finished) {
        activity.title = tr("Download complete");
        activity.subtitle = snapshot.subtitle.empty() ? snapshot.name : snapshot.subtitle;
        activity.accent = kAccentComplete;
    } else {
        activity.title = format(tr("Downloading {name}"), {{"name", displayName}});
        activity.accent = kAccentDownload;
        if (snapshot.canceling) {
            activity.subtitle = tr("Canceling...");
        } else if (snapshot.bytesTotal > 0) {
            const auto &locale = base::Locale::system();
            const std::string processedText = locale.formattedDataSize(
                    int64_t(std::min(snapshot.bytesDone, snapshot.bytesTotal)), 1,
                    base::Locale::DataSizeFormat::Si);
            const std::string totalText = locale.formattedDataSize(int64_t(snapshot.bytesTotal), 1,
                                                                   base::Locale::DataSizeFormat::Si);
            activity.subtitle = format(tr("{processed} of {total}"),
                                        {{"processed", processedText}, {"total", totalText}});
        } else {
            activity.subtitle = snapshot.subtitle;
        }
    }

    if (!snapshot.finished && !error && !snapshot.canceling)
        activity.actions = {{std::string(tr("Cancel")), "", "cancel"}};
    return activity;
}

} // namespace bayu::shell
