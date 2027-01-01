// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "core/drives.h"

#include <gtest/gtest.h>

using namespace fm::drives;

TEST(Drives, ParsesRootInternalUnmountedAndPortable)
{
    const std::string sample = R"json({
        "blockdevices": [
            {
                "name": "sda", "path": "/dev/sda", "size": 0,
                "type": "disk", "rm": true, "tran": "usb", "mountpoints": [null]
            },
            {
                "name": "zram0", "path": "/dev/zram0", "fstype": "swap", "size": 8000000000,
                "type": "disk", "rm": false, "mountpoints": ["[SWAP]"]
            },
            {
                "name": "nvme0n1", "path": "/dev/nvme0n1", "size": 256060514304,
                "type": "disk", "rm": false, "tran": "nvme", "model": "NVMe SSD",
                "children": [
                    {
                        "name": "nvme0n1p1", "path": "/dev/nvme0n1p1", "fstype": "vfat",
                        "size": 629145600, "parttype": "c12a7328-f81f-11d2-ba4b-00a0c93ec93b",
                        "type": "part", "mountpoints": ["/boot/efi"]
                    },
                    {
                        "name": "nvme0n1p2", "path": "/dev/nvme0n1p2", "fstype": "xfs",
                        "size": 2147483648, "type": "part", "mountpoints": ["/boot"]
                    },
                    {
                        "name": "nvme0n1p3", "path": "/dev/nvme0n1p3", "fstype": "LVM2_member",
                        "size": 253282484224, "type": "part", "mountpoints": [null],
                        "children": [
                            {
                                "name": "vg-root", "path": "/dev/mapper/vg-root", "fstype": "xfs",
                                "size": 75161927680, "type": "lvm", "mountpoints": ["/"]
                            },
                            {
                                "name": "vg-home", "path": "/dev/mapper/vg-home", "fstype": "xfs",
                                "size": 169798008832, "type": "lvm", "mountpoints": ["/home"]
                            },
                            {
                                "name": "vg-data", "path": "/dev/mapper/vg-data", "label": "Data",
                                "fstype": "ext4", "size": 50000000000, "type": "lvm", "mountpoints": [null]
                            },
                            {
                                "name": "vg-swap", "path": "/dev/mapper/vg-swap", "fstype": "swap",
                                "size": 8321499136, "type": "lvm", "mountpoints": ["[SWAP]"]
                            }
                        ]
                    }
                ]
            },
            {
                "name": "sdb", "path": "/dev/sdb", "size": 32000000000,
                "type": "disk", "rm": true, "tran": "usb", "mountpoints": [null],
                "children": [
                    {
                        "name": "sdb1", "path": "/dev/sdb1", "label": "USBKU", "fstype": "exfat",
                        "size": 31990000000, "type": "part", "rm": true, "mountpoints": ["/run/media/me/USBKU"]
                    }
                ]
            }
        ]
    })json";

    const auto list = parseLsblkJson(sample);
    ASSERT_EQ(list.size(), 5u);

    // Root (/) comes first.
    EXPECT_EQ(list[0].mountPoint, "/");
    EXPECT_TRUE(list[0].mounted);
    EXPECT_FALSE(list[0].portable);
    EXPECT_EQ(list[0].fsType, "xfs");

    // Mounted internal partitions before unmounted.
    EXPECT_EQ(list[1].mountPoint, "/boot");
    EXPECT_EQ(list[2].mountPoint, "/home");

    // Unmounted internal ext4 partition kept with total size & fstype.
    EXPECT_EQ(list[3].devicePath, "/dev/mapper/vg-data");
    EXPECT_EQ(list[3].name, "Data");
    EXPECT_FALSE(list[3].mounted);
    EXPECT_EQ(list[3].fsType, "ext4");
    EXPECT_EQ(list[3].totalBytes, 50000000000ULL);

    // Portable USB drive.
    EXPECT_EQ(list[4].name, "USBKU");
    EXPECT_TRUE(list[4].portable);
    EXPECT_TRUE(list[4].canEject);
    EXPECT_EQ(list[4].fsType, "exfat");
}
