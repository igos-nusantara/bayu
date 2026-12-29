// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "core/drives.h"
#include "core/fileitem.h"

#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/json.h"
#include "base/process.h"
#include "base/strings.h"
#include "base/thread_pool.h"

#include <sys/statvfs.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <set>

using bayu::i18n::tr;

namespace fm::drives {

namespace {

// GPT type GUID for EFI System Partition.
constexpr const char* kEfiSystemPartType = "c12a7328-f81f-11d2-ba4b-00a0c93ec93b";

bool isEfiPartition(const std::string& partType, const std::string& mountPoint, uint64_t sizeBytes)
{
    std::string lower = partType;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower == kEfiSystemPartType)
        return true;
    if (mountPoint == "/boot/efi" || mountPoint == "/efi")
        return true;
    // Small unlabelled FAT boot partition under 1 GiB mounted at /boot.
    if (mountPoint == "/boot" && sizeBytes < 1024ULL * 1024ULL * 1024ULL)
        return true;
    return false;
}

bool isContainerFsType(const std::string& fsType)
{
    return fsType == "LVM2_member" || fsType == "crypto_LUKS" || fsType == "linux_raid_member"
            || fsType == "swap" || fsType == "zswap" || fsType == "iso9660_empty";
}

std::string firstMountPoint(const bayu::base::json::Value& node)
{
    const auto& mps = node["mountpoints"];
    if (mps.isArray()) {
        for (size_t i = 0; i < mps.size(); ++i) {
            if (mps[i].isString()) {
                const std::string mp = mps[i].toString();
                if (!mp.empty() && mp != "[SWAP]")
                    return mp;
            }
        }
    }
    const auto& single = node["mountpoint"];
    if (single.isString()) {
        const std::string mp = single.toString();
        if (!mp.empty() && mp != "[SWAP]")
            return mp;
    }
    return {};
}

std::string prettyName(const std::string& label, const std::string& name, const std::string& mountPoint,
                       const std::string& model, uint64_t sizeBytes)
{
    if (mountPoint == "/")
        return label.empty() ? std::string(tr("Sistem (/)")) : label;
    if (!label.empty())
        return label;
    if (mountPoint == "/home")
        return tr("Home");
    if (mountPoint == "/boot")
        return tr("Boot");
    if (!mountPoint.empty()) {
        const size_t slash = mountPoint.rfind('/');
        if (slash != std::string::npos && slash + 1 < mountPoint.size())
            return mountPoint.substr(slash + 1);
    }
    if (!model.empty())
        return model;
    if (!name.empty())
        return name;
    return formatSize(sizeBytes);
}

std::string iconForEntry(const std::string& mountPoint, bool portable, const std::string& transport)
{
    if (mountPoint == "/")
        return "drive-harddisk-system";
    if (portable || transport == "usb")
        return "drive-removable-media-usb";
    if (transport == "mmc")
        return "media-flash-sd-mmc";
    return "drive-harddisk";
}

void collectNode(const bayu::base::json::Value& node, const std::string& parentTran,
                 const std::string& parentModel, bool parentPortable,
                 std::vector<DriveEntry>& out, std::set<std::string>& seenPaths)
{
    if (!node.isObject())
        return;

    const std::string name = node["name"].toString();
    const std::string path = node["path"].toString().empty() && !name.empty()
            ? "/dev/" + name
            : node["path"].toString();
    const std::string label = node["label"].toString();
    const std::string fsType = node["fstype"].toString();
    const std::string partType = node["parttype"].toString();
    const std::string type = node["type"].toString();
    const std::string tran = node["tran"].toString().empty() ? parentTran : node["tran"].toString();
    const std::string model = node["model"].toString().empty() ? parentModel : node["model"].toString();
    const bool rm = node["rm"].toBool(false);
    const bool hotplug = node["hotplug"].toBool(false);
    const bool portable = parentPortable || rm || hotplug || tran == "usb" || tran == "mmc";
    const uint64_t sizeBytes = static_cast<uint64_t>(std::max<double>(0.0, node["size"].toDouble(0.0)));
    const std::string mountPoint = firstMountPoint(node);

    const auto& children = node["children"];
    const bool hasChildren = children.isArray() && children.size() > 0;

    if (hasChildren) {
        for (size_t i = 0; i < children.size(); ++i)
            collectNode(children[i], tran, model, portable, out, seenPaths);
        return;
    }

    // Leaf node filtering: ignore empty readers, swap, loop squashfs snaps, EFI ESP, and metadata-less nodes.
    if (sizeBytes == 0 || type == "loop" || fsType == "swap" || fsType == "zswap" || fsType == "squashfs")
        return;
    if (fsType.empty() && mountPoint.empty())
        return;
    if (isContainerFsType(fsType) && mountPoint.empty())
        return;
    if (isEfiPartition(partType, mountPoint, sizeBytes))
        return;
    if (!path.empty() && !seenPaths.insert(path).second)
        return;

    DriveEntry entry;
    entry.id = path;
    entry.devicePath = path;
    entry.mountPoint = mountPoint;
    entry.fsType = fsType;
    entry.transport = tran;
    entry.totalBytes = sizeBytes;
    entry.mounted = !mountPoint.empty();
    entry.portable = portable;
    entry.canEject = portable;
    entry.locked = (fsType == "crypto_LUKS");
    entry.name = prettyName(label, name, mountPoint, model, sizeBytes);
    entry.iconName = iconForEntry(mountPoint, portable, tran);
    out.push_back(std::move(entry));
}

struct CmdOutput
{
    int exitCode = -1;
    std::string stdoutText;
    std::string stderrText;
};

CmdOutput runCommand(const std::string& program, const std::vector<std::string>& args, int timeoutSec)
{
    CmdOutput result;
    bayu::base::EventLoop loop;
    bayu::base::Process proc(&loop);
    int exitCode = -1;
    bool crashed = false;
    proc.onFinished = [&exitCode, &crashed](int code, bool signal) {
        exitCode = code;
        crashed = signal;
    };
    if (!proc.start(program, args)) {
        result.stderrText = "Failed to start " + program;
        return result;
    }
    if (!proc.waitForFinished(std::chrono::seconds(timeoutSec))) {
        proc.kill();
        result.stderrText = program + " timed out";
        return result;
    }
    result.exitCode = crashed ? -1 : exitCode;
    result.stdoutText = proc.standardOutput();
    result.stderrText = proc.standardError();
    return result;
}

std::string parseUdisksMountPoint(const std::string& stdoutText)
{
    // Typical output: "Mounted /dev/sdb1 at /run/media/user/USB"
    const std::string marker = " at ";
    const size_t pos = stdoutText.find(marker);
    if (pos == std::string::npos)
        return {};
    std::string mp = std::string(bayu::base::strings::trimmed(stdoutText.substr(pos + marker.size())));
    while (!mp.empty() && (mp.back() == '.' || mp.back() == '\r' || mp.back() == '\n'))
        mp.pop_back();
    return mp;
}

} // namespace

std::vector<DriveEntry> parseLsblkJson(std::string_view jsonText)
{
    std::vector<DriveEntry> result;
    const auto parsed = bayu::base::json::Value::parse(jsonText);
    if (!parsed || !parsed->isObject())
        return result;
    const auto& devices = (*parsed)["blockdevices"];
    if (!devices.isArray())
        return result;

    std::set<std::string> seenPaths;
    for (size_t i = 0; i < devices.size(); ++i)
        collectNode(devices[i], {}, {}, false, result, seenPaths);

    // Put Root (/) first, then mounted internal drives, then unmounted internal drives.
    std::stable_sort(result.begin(), result.end(), [](const DriveEntry& a, const DriveEntry& b) {
        if (a.portable != b.portable)
            return !a.portable;
        const bool aRoot = (a.mountPoint == "/");
        const bool bRoot = (b.mountPoint == "/");
        if (aRoot != bRoot)
            return aRoot;
        if (a.mounted != b.mounted)
            return a.mounted;
        return a.name < b.name;
    });
    return result;
}

bool fillStatvfs(DriveEntry& entry)
{
    if (!entry.mounted || entry.mountPoint.empty())
        return false;
    struct statvfs info {};
    if (::statvfs(entry.mountPoint.c_str(), &info) != 0 || info.f_blocks == 0)
        return false;
    entry.totalBytes = static_cast<uint64_t>(info.f_blocks) * static_cast<uint64_t>(info.f_frsize);
    entry.freeBytes = static_cast<uint64_t>(info.f_bavail) * static_cast<uint64_t>(info.f_frsize);
    entry.usedBytes = entry.totalBytes > entry.freeBytes ? entry.totalBytes - entry.freeBytes : 0;
    entry.hasSpace = true;
    return true;
}

void listLocalDrivesAsync(std::function<void(std::vector<DriveEntry>)> done)
{
    bayu::base::runInThread(
            [] {
                const CmdOutput out = runCommand(
                        "lsblk",
                        {"-J", "-b", "-o",
                         "NAME,PATH,LABEL,FSTYPE,SIZE,MOUNTPOINTS,TYPE,RM,HOTPLUG,PARTTYPE,TRAN,MODEL,UUID"},
                        10);
                if (out.exitCode != 0) {
                    std::fprintf(stderr, "bayu-filemanager: lsblk failed (%d): %s\n", out.exitCode,
                                 out.stderrText.c_str());
                    return std::vector<DriveEntry> {};
                }
                std::vector<DriveEntry> entries = parseLsblkJson(out.stdoutText);
                for (DriveEntry& entry : entries) {
                    if (entry.mounted)
                        fillStatvfs(entry);
                }
                return entries;
            },
            std::move(done))
            .detach();
}

void mountDeviceAsync(const std::string& devicePath, std::function<void(MountResult)> done)
{
    bayu::base::runInThread(
            [devicePath] {
                const CmdOutput out = runCommand("udisksctl", {"mount", "-b", devicePath, "--no-user-interaction"}, 30);
                MountResult res;
                if (out.exitCode == 0) {
                    res.ok = true;
                    res.mountPoint = parseUdisksMountPoint(out.stdoutText);
                    return res;
                }
                res.ok = false;
                res.error = std::string(bayu::base::strings::trimmed(
                        !out.stderrText.empty() ? out.stderrText : out.stdoutText));
                if (res.error.empty())
                    res.error = tr("Mount failed with no error output.");
                std::fprintf(stderr, "bayu-filemanager: mount %s failed (%d): %s\n", devicePath.c_str(),
                             out.exitCode, res.error.c_str());
                return res;
            },
            std::move(done))
            .detach();
}

void unmountDeviceAsync(const std::string& devicePath, std::function<void(MountResult)> done)
{
    bayu::base::runInThread(
            [devicePath] {
                const CmdOutput out =
                        runCommand("udisksctl", {"unmount", "-b", devicePath, "--no-user-interaction"}, 30);
                MountResult res;
                if (out.exitCode == 0) {
                    res.ok = true;
                    return res;
                }
                res.ok = false;
                res.error = std::string(bayu::base::strings::trimmed(
                        !out.stderrText.empty() ? out.stderrText : out.stdoutText));
                if (res.error.empty())
                    res.error = tr("Unmount failed with no error output.");
                std::fprintf(stderr, "bayu-filemanager: unmount %s failed (%d): %s\n", devicePath.c_str(),
                             out.exitCode, res.error.c_str());
                return res;
            },
            std::move(done))
            .detach();
}

} // namespace fm::drives
