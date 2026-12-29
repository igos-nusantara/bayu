// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "core/shares.h"

#include <gtest/gtest.h>

using namespace fm::shares;

TEST(Shares, ParsesUsershareInfo)
{
    const std::string output = "[Public]\n"
                               "path=/home/me/Public\n"
                               "comment=Shared files\n"
                               "usershare_acl=Everyone:R,Domain\\me:F,\n"
                               "guest_ok=y\n"
                               "\n"
                               "[Media]\n"
                               "path=/home/me/Media\n"
                               "usershare_acl=Everyone:R,\n"
                               "guest_ok=n\n";
    const std::vector<Share> shares = parseUsershareInfo(output);
    ASSERT_EQ(shares.size(), 2u);
    EXPECT_EQ(shares[0].name, "Public");
    EXPECT_EQ(shares[0].path, "/home/me/Public");
    EXPECT_EQ(shares[0].comment, "Shared files");
    EXPECT_TRUE(shares[0].guest);
    // Everyone has R; the writer is named, so the share is not everyone's to write.
    EXPECT_FALSE(shares[0].writable);
    EXPECT_EQ(shares[1].name, "Media");
    EXPECT_FALSE(shares[1].writable);
    EXPECT_FALSE(shares[1].guest);
}

TEST(Shares, FindsTheShareOfAFolder)
{
    const std::vector<Share> shares = {Share {"Media", "/home/me/Media", {}, true, false}};
    EXPECT_EQ(shareNameForPath(shares, "/home/me/Media"), "Media");
    EXPECT_EQ(shareNameForPath(shares, "/home/me/Media/"), "Media");
    EXPECT_EQ(shareNameForPath(shares, "/home/me/Other"), "");
    EXPECT_EQ(shareNameForPath(shares, ""), "");
}

TEST(Shares, NamesAShareAfterItsFolder)
{
    const std::vector<Share> shares = {Share {"Media", "/srv/Media", {}, false, false}};
    EXPECT_EQ(defaultShareName("/home/me/Media", shares), "Media (2)");
    // What Samba refuses is taken out: no colons, slashes or quotes.
    EXPECT_EQ(sanitizeShareName("my: photos/2026?"), "my photos 2026");
    EXPECT_EQ(defaultShareName("/home/me/Music", shares), "Music");
    EXPECT_EQ(defaultShareName("/", shares), "Share");
}

TEST(Shares, RefusesNamesSambaRefuses)
{
    std::string why;
    EXPECT_TRUE(validShareName("Family Photos", &why)) << why;
    EXPECT_FALSE(validShareName("", &why));
    EXPECT_FALSE(why.empty());
    EXPECT_FALSE(validShareName("a/b", &why));
    EXPECT_FALSE(validShareName(" leading", &why));
    EXPECT_FALSE(validShareName(std::string(65, 'a'), &why));
}
