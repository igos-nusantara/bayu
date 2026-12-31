// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_FILEOPS_FILE_OPERATION_ACTIVITY_H_
#define BAYU_SHELL_FILEOPS_FILE_OPERATION_ACTIVITY_H_

#include <cstdint>
#include <string>

#include "base/dbus_types.h"
#include "shell/island/island_activity.h"

namespace bayu::shell {

// A file manager operation's progress, parsed from the snapshot that
// org.bayu.FileOperations.Task1 exposes (GetSnapshot, Changed, Finished).
// The daemon's snapshot fields and the files library's TaskProgress map onto
// this one-to-one.
struct FileOperationProgress
{
    bool preparing = true;
    bool totalsKnown = false;
    uint64_t processedBytes = 0;
    uint64_t totalBytes = 0;
    uint64_t processedItems = 0;
    uint64_t totalItems = 0;
    int64_t elapsedMs = 0;
    std::string currentPath;

    bool operator==(const FileOperationProgress &) const = default;
};

struct FileOperationSnapshot
{
    // copy, move, link, delete, mkdir, rename, trash, restore, emptyTrash,
    // size, or compress/extract for an archive job.
    std::string operationName;
    int sourceCount = 0;
    std::string sourceName;
    std::string destinationName;
    FileOperationProgress progress;
    bool finished = false;
    bool canceled = false;
    int errorCode = 0;
    std::string errorString;
    bool waitingForConflict = false;
    bool waitingForPassword = false;
    // Set by the monitor after the user pressed Cancel, before the daemon
    // confirms the task stopped.
    bool canceling = false;

    bool operator==(const FileOperationSnapshot &) const = default;
};

// Parses a task snapshot map (a{sv}) into the typed form. Missing or
// malformed keys keep their defaults; false only when the map is empty.
bool fileOperationSnapshotFromMap(const base::dbus::VariantMap &map, FileOperationSnapshot &out);

// The island activity id for a task object path:
// /org/bayu/FileOperations/tasks/7 -> "file-op-7".
std::string fileOperationActivityId(const std::string &taskPath);

// The percentage 0..100. Byte progress is used for operations that move
// data; item operations (delete, emptyTrash, rename, link) and tasks without
// known totals fall back to items or stay at 0. A finished success is 100.
double fileOperationProgressPercent(const FileOperationSnapshot &snapshot);

// Builds the island activity for a task: a localized heading, a status /
// current-file / amount subtitle, the progress bar and (until finished) a
// Cancel action with id "cancel". Pure apart from gettext and locale
// formatting, so it can be unit-tested without a bus or a view.
IslandActivity fileOperationActivity(const std::string &activityId, const FileOperationSnapshot &snapshot);

} // namespace bayu::shell

#endif // BAYU_SHELL_FILEOPS_FILE_OPERATION_ACTIVITY_H_
