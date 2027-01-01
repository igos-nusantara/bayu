// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace fm::drives {

struct DriveEntry
{
    std::string id;
    std::string name;
    std::string devicePath;
    std::string mountPoint;
    std::string fsType;
    std::string transport;
    std::string iconName;
    std::string udi;
    uint64_t totalBytes = 0;
    uint64_t usedBytes = 0;
    uint64_t freeBytes = 0;
    bool mounted = false;
    bool hasSpace = false;
    bool portable = false;
    bool network = false;
    bool canEject = false;
    bool locked = false;
};

struct MountResult
{
    bool ok = false;
    std::string mountPoint;
    std::string error;
};

// Parses `lsblk -J -b -o NAME,PATH,LABEL,FSTYPE,SIZE,MOUNTPOINTS,TYPE,RM,HOTPLUG,PARTTYPE,TRAN,MODEL,UUID`.
// Includes root (/), internal mounted & unmounted partitions, and portable devices.
// Filters swap, zero-size readers, container nodes with children, and EFI system partitions.
std::vector<DriveEntry> parseLsblkJson(std::string_view jsonText);

// Fills totalBytes/usedBytes/freeBytes/hasSpace via statvfs() for a mount point.
bool fillStatvfs(DriveEntry& entry);

// Runs `lsblk -J -b ...` + statvfs() on a worker thread.
void listLocalDrivesAsync(std::function<void(std::vector<DriveEntry>)> done);

// Mounts or unmounts a block device via `udisksctl` on a worker thread, returning real stderr/stdout errors.
void mountDeviceAsync(const std::string& devicePath, std::function<void(MountResult)> done);
void unmountDeviceAsync(const std::string& devicePath, std::function<void(MountResult)> done);

} // namespace fm::drives
