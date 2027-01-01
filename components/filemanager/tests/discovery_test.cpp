// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "core/discovery.h"

#include <gtest/gtest.h>

using namespace fm::discovery;

TEST(Discovery, ParsesAvahiBrowse)
{
    const std::string output =
            "+;eth0;IPv4;My\\032NAS;_smb._tcp;local\n"
            "=;eth0;IPv4;My\\032NAS;_smb._tcp;local;mynas.local;192.168.1.5;445;\"\"\n"
            "=;eth0;IPv4;Files;_sftp-ssh._tcp;local;box.local;192.168.1.6;2222;\"\"\n"
            "=;eth0;IPv4;Files;_sftp-ssh._tcp;local;box.local;fe80::1;2222;\"\"\n"
            "=;eth0;IPv4;Public;_ftp._tcp;local;ftp.local;192.168.1.7;21;\"\"\n"
            "=;eth0;IPv4;Ignored;_http._tcp;local;web.local;192.168.1.8;80;\"\"\n";

    const std::vector<Service> found = parseAvahiBrowse(output);
    ASSERT_EQ(found.size(), 3u);
    EXPECT_EQ(found[0].name, "My NAS");
    EXPECT_EQ(found[0].scheme, "smb");
    EXPECT_EQ(found[0].address, "smb://mynas.local/");
    EXPECT_EQ(found[1].scheme, "sftp");
    EXPECT_EQ(found[1].address, "sftp://box.local:2222/");
    EXPECT_EQ(found[2].scheme, "ftp");
    EXPECT_EQ(found[2].address, "ftp://ftp.local/");
}

TEST(Discovery, ParsesSmbtree)
{
    const std::string output =
            "WORKGROUP\n"
            "\t\\\\NAS\tMy NAS\n"
            "\t\t\\\\NAS\\Media\tVideos and music\n"
            "\t\t\\\\NAS\\IPC$\tIPC Service\n"
            "\t\t\\\\NAS\\Media\tDuplicate\n";

    const std::vector<Service> found = parseSmbtree(output);
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].name, "NAS / Media");
    EXPECT_EQ(found[0].scheme, "smb");
    EXPECT_EQ(found[0].address, "smb://NAS/Media");
}
