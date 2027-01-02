// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_DOWNLOADS_DOWNLOAD_ACTIVITY_H_
#define BAYU_SHELL_DOWNLOADS_DOWNLOAD_ACTIVITY_H_

#include <cstdint>
#include <string>

#include "base/dbus_types.h"
#include "shell/island/island_activity.h"

namespace bayu::shell {

// A download's progress, as reported to org.bayu.Downloads (Create, Update,
// Finish). Byte counts drive the percentage and the amount line when
// bytesTotal is known; otherwise the reported percentage or subtitle is
// shown.
struct DownloadSnapshot
{
    std::string name;
    std::string subtitle;
    std::string icon;
    uint64_t bytesDone = 0;
    uint64_t bytesTotal = 0;
    // Percentage 0..100, used when bytesTotal is 0.
    double progress = 0.0;
    bool finished = false;
    bool canceled = false;
    std::string error;
    // Set by the monitor after the user pressed Cancel, before the download
    // reports Finish.
    bool canceling = false;

    bool operator==(const DownloadSnapshot &) const = default;
};

// Parses a download properties map (a{sv}) into the typed form. Missing or
// malformed keys keep their defaults; false only when the map is empty.
bool downloadSnapshotFromMap(const base::dbus::VariantMap &map, DownloadSnapshot &out);

// The island activity id for a download id: "7" -> "download-7".
std::string downloadActivityId(const std::string &id);

// The percentage 0..100: a finished, non-canceled download is 100; with a
// known total the byte ratio; otherwise the reported progress.
double downloadProgressPercent(const DownloadSnapshot &snapshot);

// Builds the island activity for a download: a localized heading, an amount
// or status subtitle, a progress bar, the download palette (cyan, green when
// complete, gray when canceled, red on failure) and, while running, a Cancel
// action with id "cancel". Pure apart from gettext and locale formatting, so
// it can be unit-tested without a bus or a view.
IslandActivity downloadActivity(const std::string &activityId, const DownloadSnapshot &snapshot);

} // namespace bayu::shell

#endif // BAYU_SHELL_DOWNLOADS_DOWNLOAD_ACTIVITY_H_
