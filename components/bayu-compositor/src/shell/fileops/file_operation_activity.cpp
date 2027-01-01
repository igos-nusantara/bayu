// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/fileops/file_operation_activity.h"

#include <algorithm>
#include <cctype>
#include <string_view>

#include "base/i18n.h"
#include "base/locale.h"

namespace bayu::shell {

namespace dbus = base::dbus;
using bayu::i18n::format;
using bayu::i18n::tr;
using bayu::i18n::trn;

namespace {

std::string stringOf(const dbus::VariantMap &map, const char *key)
{
    const auto it = map.find(key);
    return it == map.end() ? std::string() : it->second.value<std::string>();
}

bool boolOf(const dbus::VariantMap &map, const char *key, bool fallback = false)
{
    const auto it = map.find(key);
    return it == map.end() ? fallback : it->second.value<bool>(fallback);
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

int64_t signedOf(const dbus::VariantMap &map, const char *key)
{
    const auto it = map.find(key);
    if (it == map.end())
        return 0;
    if (const auto value = it->second.get<int64_t>())
        return *value;
    if (const auto value = it->second.get<int32_t>())
        return *value;
    if (const auto value = it->second.get<uint64_t>())
        return int64_t(*value);
    if (const auto value = it->second.get<uint32_t>())
        return int64_t(*value);
    return 0;
}

std::string baseName(const std::string &path)
{
    const size_t slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

// Whether an operation reports progress in bytes (copying/moving data) or in
// items (deleting, renaming, linking). Mirrors the file manager's own task
// dialog so both surfaces agree.
bool usesBytes(const FileOperationSnapshot &snapshot)
{
    static constexpr std::string_view kItemOperations[] = {"delete", "emptyTrash", "rename", "link"};
    const bool item = std::find(std::begin(kItemOperations), std::end(kItemOperations),
                                std::string_view(snapshot.operationName))
            != std::end(kItemOperations);
    return snapshot.progress.totalBytes > 0 && !item;
}

// The task's heading, matching the file manager's progress dialog wording.
std::string heading(const FileOperationSnapshot &snapshot)
{
    const uint64_t count = uint64_t(std::max(0, snapshot.sourceCount));
    const bool one = snapshot.sourceCount == 1;
    const std::string &op = snapshot.operationName;
    const auto &name = snapshot.sourceName;
    const auto &destination = snapshot.destinationName;
    if (op == "copy") {
        return one ? format(tr("Copying “{name}” to “{destination}”"),
                            {{"name", name}, {"destination", destination}})
                   : format(trn("Copying {n} item to “{destination}”",
                                "Copying {n} items to “{destination}”", count),
                            {{"destination", destination}});
    }
    if (op == "move") {
        return one ? format(tr("Moving “{name}” to “{destination}”"),
                            {{"name", name}, {"destination", destination}})
                   : format(trn("Moving {n} item to “{destination}”",
                                "Moving {n} items to “{destination}”", count),
                            {{"destination", destination}});
    }
    if (op == "trash") {
        return one ? format(tr("Moving “{name}” to Trash"), {{"name", name}})
                   : trn("Moving {n} item to Trash", "Moving {n} items to Trash", count);
    }
    if (op == "restore")
        return one ? format(tr("Restoring “{name}”"), {{"name", name}})
                   : trn("Restoring {n} item", "Restoring {n} items", count);
    if (op == "delete")
        return one ? format(tr("Deleting “{name}”"), {{"name", name}})
                   : trn("Deleting {n} item", "Deleting {n} items", count);
    if (op == "emptyTrash")
        return tr("Emptying Trash");
    if (op == "rename")
        return format(tr("Renaming “{name}” to “{destination}”"), {{"name", name}, {"destination", destination}});
    if (op == "mkdir")
        return format(tr("Creating “{name}”"), {{"name", destination}});
    if (op == "link")
        return format(tr("Creating links in “{destination}”"), {{"destination", destination}});
    if (op == "compress")
        return format(tr("Compressing to “{destination}”"), {{"destination", destination}});
    if (op == "extract")
        return format(tr("Extracting to “{destination}”"), {{"destination", destination}});
    if (op == "size")
        return format(tr("Calculating size of “{name}”"), {{"name", name}});
    return tr("Preparing…");
}

// The status / current-file / amount line under the heading.
std::string subtitle(const FileOperationSnapshot &snapshot)
{
    if (snapshot.canceling)
        return tr("Stopping…");
    if (snapshot.errorCode != 0)
        return snapshot.errorString.empty() ? std::string(tr("Failed")) : snapshot.errorString;
    if (snapshot.canceled)
        return tr("Canceled");
    if (snapshot.waitingForConflict)
        return tr("Waiting for your choice");
    if (snapshot.waitingForPassword)
        return tr("Waiting for password");
    if (snapshot.finished)
        return tr("Done");
    if (snapshot.progress.preparing)
        return tr("Preparing…");

    const bool bytes = usesBytes(snapshot);
    const uint64_t processed = bytes ? std::min(snapshot.progress.processedBytes, snapshot.progress.totalBytes)
                                     : std::min(snapshot.progress.processedItems, snapshot.progress.totalItems);
    const uint64_t total = bytes ? snapshot.progress.totalBytes : snapshot.progress.totalItems;
    if (snapshot.progress.totalsKnown && total > 0 && processed >= total)
        return tr("Finishing…");

    const std::string current = baseName(snapshot.progress.currentPath);
    const std::string workingName = current.empty() ? snapshot.sourceName : current;
    if (!snapshot.progress.totalsKnown || total == 0) {
        return workingName.empty() ? std::string(tr("Working…"))
                                   : format(tr("Working on “{name}”…"), {{"name", workingName}});
    }

    if (bytes) {
        const auto &locale = base::Locale::system();
        const std::string processedText = locale.formattedDataSize(int64_t(processed), 1,
                                                                   base::Locale::DataSizeFormat::Si);
        const std::string totalText = locale.formattedDataSize(int64_t(total), 1,
                                                               base::Locale::DataSizeFormat::Si);
        return format(tr("{processed} of {total}"), {{"processed", processedText}, {"total", totalText}});
    }
    return format(trn("{processed} of {n} item", "{processed} of {n} items", total),
                  {{"processed", std::to_string(processed)}});
}

std::string operationIcon(const std::string &operation)
{
    if (operation == "copy")
        return "edit-copy";
    if (operation == "move")
        return "edit-cut";
    if (operation == "link")
        return "insert-link";
    if (operation == "delete")
        return "edit-delete";
    if (operation == "mkdir")
        return "folder-new";
    if (operation == "rename")
        return "edit-rename";
    if (operation == "trash" || operation == "emptyTrash")
        return "user-trash";
    if (operation == "restore")
        return "view-refresh";
    if (operation == "compress" || operation == "extract")
        return "package-x-generic";
    if (operation == "size")
        return "document-properties";
    return "folder";
}

} // namespace

bool fileOperationSnapshotFromMap(const dbus::VariantMap &map, FileOperationSnapshot &out)
{
    out = FileOperationSnapshot{};
    if (map.empty())
        return false;
    out.operationName = stringOf(map, "operationName");
    out.sourceCount = int(std::min<int64_t>(signedOf(map, "sourceCount"), 1'000'000));
    out.sourceName = stringOf(map, "sourceName");
    out.destinationName = stringOf(map, "destinationName");
    out.finished = boolOf(map, "finished");
    out.canceled = boolOf(map, "canceled");
    out.errorCode = int(signedOf(map, "errorCode"));
    out.errorString = stringOf(map, "errorString");
    out.waitingForConflict = boolOf(map, "waitingForConflict");
    out.waitingForPassword = boolOf(map, "waitingForPassword");

    const auto progressIt = map.find("progress");
    if (progressIt != map.end()) {
        const dbus::VariantMap progress = progressIt->second.value<dbus::VariantMap>();
        if (!progress.empty()) {
            out.progress.preparing = boolOf(progress, "preparing", false);
            out.progress.totalsKnown = boolOf(progress, "totalsKnown");
            out.progress.processedBytes = unsignedOf(progress, "processedBytes");
            out.progress.totalBytes = unsignedOf(progress, "totalBytes");
            out.progress.processedItems = unsignedOf(progress, "processedItems");
            out.progress.totalItems = unsignedOf(progress, "totalItems");
            out.progress.elapsedMs = signedOf(progress, "elapsedMs");
            out.progress.currentPath = stringOf(progress, "currentPath");
        }
    }
    return true;
}

std::string fileOperationActivityId(const std::string &taskPath)
{
    std::string trimmed = taskPath;
    while (!trimmed.empty() && trimmed.back() == '/')
        trimmed.pop_back();
    if (trimmed.empty())
        return {};
    const size_t slash = trimmed.rfind('/');
    const std::string tail = slash == std::string::npos ? trimmed : trimmed.substr(slash + 1);
    if (tail.empty())
        return {};
    std::string id = "file-op-";
    for (const char c : tail) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_')
            id.push_back(c);
        else
            id.push_back('-');
    }
    return id;
}

double fileOperationProgressPercent(const FileOperationSnapshot &snapshot)
{
    if (snapshot.finished && !snapshot.canceled && snapshot.errorCode == 0)
        return 100.0;
    const bool bytes = usesBytes(snapshot);
    const double done = double(bytes ? snapshot.progress.processedBytes : snapshot.progress.processedItems);
    const double total = double(bytes ? snapshot.progress.totalBytes : snapshot.progress.totalItems);
    if (total <= 0.0)
        return 0.0;
    return std::clamp(done / total * 100.0, 0.0, 100.0);
}

IslandActivity fileOperationActivity(const std::string &activityId, const FileOperationSnapshot &snapshot)
{
    IslandActivity activity;
    activity.id = activityId;
    activity.kind = IslandActivity::Kind::Progress;
    const bool error = snapshot.errorCode != 0;
    activity.category = error ? IslandActivity::Category::CriticalAlert
                              : IslandActivity::Category::LiveProgress;
    // Between privacy (25) and the local timer (20); an error rises to 24 so
    // it sits just under privacy but above every routine progress task.
    activity.priority = error ? 24 : 22;
    activity.title = heading(snapshot);
    activity.subtitle = subtitle(snapshot);
    activity.progress = IslandActivity::clampPercent(fileOperationProgressPercent(snapshot));
    activity.icon = operationIcon(snapshot.operationName);
    if (error)
        activity.accent = 0xEF4444u; // the semantic error red (mockup token)
    if (!snapshot.finished && !snapshot.canceling)
        activity.actions = {{std::string(tr("Cancel")), "", "cancel"}};
    return activity;
}

} // namespace bayu::shell
