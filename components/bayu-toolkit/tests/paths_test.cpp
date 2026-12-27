// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <cstdlib>
#include <optional>
#include <string>

#include "base/paths.h"

using namespace bayu::base;

namespace {

// Sets XDG_DATA_HOME for one test and puts the previous value back.
class DataHomeTest : public testing::Test
{
protected:
    void SetUp() override
    {
        if (const char* value = getenv("XDG_DATA_HOME"))
            m_saved = value;
    }

    void TearDown() override
    {
        if (m_saved)
            setenv("XDG_DATA_HOME", m_saved->c_str(), 1);
        else
            unsetenv("XDG_DATA_HOME");
    }

private:
    std::optional<std::string> m_saved;
};

} // namespace

TEST_F(DataHomeTest, UnsetFallsBackToHome)
{
    unsetenv("XDG_DATA_HOME");
    EXPECT_EQ(paths::dataHome(), paths::home() + "/.local/share");
}

TEST_F(DataHomeTest, EmptyFallsBackToHome)
{
    setenv("XDG_DATA_HOME", "", 1);
    EXPECT_EQ(paths::dataHome(), paths::home() + "/.local/share");
}

TEST_F(DataHomeTest, AbsolutePathIsUsed)
{
    setenv("XDG_DATA_HOME", "/srv/data-home", 1);
    EXPECT_EQ(paths::dataHome(), "/srv/data-home");
}

// The XDG Base Directory spec: a relative path is invalid and ignored.
TEST_F(DataHomeTest, RelativePathIsIgnored)
{
    setenv("XDG_DATA_HOME", "relative/share", 1);
    EXPECT_EQ(paths::dataHome(), paths::home() + "/.local/share");
    setenv("XDG_DATA_HOME", "~/share", 1);
    EXPECT_EQ(paths::dataHome(), paths::home() + "/.local/share");
}

// Read on every call, so a change after the first call is seen.
TEST_F(DataHomeTest, FollowsChangesBetweenCalls)
{
    setenv("XDG_DATA_HOME", "/srv/first", 1);
    EXPECT_EQ(paths::dataHome(), "/srv/first");
    setenv("XDG_DATA_HOME", "/srv/second", 1);
    EXPECT_EQ(paths::dataHome(), "/srv/second");
    unsetenv("XDG_DATA_HOME");
    EXPECT_EQ(paths::dataHome(), paths::home() + "/.local/share");
}

// home() is $HOME when absolute, as GLib and the XDG spec have it, so ~/.icons
// and $XDG_DATA_HOME's default agree with what the session was started with.
TEST(PathsTest, HomeIsTheHomeVariableWhenAbsolute)
{
    const char* value = getenv("HOME");
    if (!value || value[0] != '/')
        GTEST_SKIP() << "HOME is not an absolute path";
    EXPECT_EQ(paths::home(), value);
}
