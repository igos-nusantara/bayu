// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <unistd.h>

#include "ui/icon.h"
#include "ui/theme.h"

using namespace bayu::ui;
namespace fs = std::filesystem;

namespace {

// A temporary XDG_DATA_HOME and XDG_DATA_DIRS with a hicolor theme and a
// theme of the test's own, as current, which inherits nothing.
class ThemeIconLookupTest : public testing::Test
{
protected:
    void SetUp() override
    {
        char pattern[] = "/tmp/bayu-icon-loader-XXXXXX";
        ASSERT_NE(mkdtemp(pattern), nullptr);
        m_root = pattern;
        m_home = m_root + "/home";
        m_system = m_root + "/usr/share";
        m_flatpak = m_root + "/var/lib/flatpak/exports/share";
        fs::create_directories(m_home);
        fs::create_directories(m_system);
        saveVariable("XDG_DATA_HOME", m_savedHome, m_hadHome);
        saveVariable("XDG_DATA_DIRS", m_savedDirs, m_hadDirs);
        setenv("XDG_DATA_HOME", m_home.c_str(), 1);
        setDataDirs({m_system, m_flatpak});

        writeIndex(m_system + "/icons/hicolor", "Hicolor", "");
        m_theme = "BayuIconTest" + std::to_string(getpid());
        writeIndex(m_system + "/icons/" + m_theme, m_theme, "");

        m_savedTheme = Theme::current();
        Theme theme = Theme::current();
        theme.iconTheme = m_theme;
        Theme::setCurrent(theme);
        setThemeIconMissRetry(std::chrono::milliseconds(0));
        reloadThemeIcons();
    }

    void TearDown() override
    {
        Theme::setCurrent(m_savedTheme);
        restoreVariable("XDG_DATA_HOME", m_savedHome, m_hadHome);
        restoreVariable("XDG_DATA_DIRS", m_savedDirs, m_hadDirs);
        setThemeIconMissRetry(std::chrono::seconds(5));
        reloadThemeIcons();
        std::error_code error;
        fs::remove_all(m_root, error);
    }

    static void saveVariable(const char* name, std::string& value, bool& had)
    {
        const char* current = getenv(name);
        had = current;
        value = current ? current : "";
    }

    static void restoreVariable(const char* name, const std::string& value, bool had)
    {
        if (had)
            setenv(name, value.c_str(), 1);
        else
            unsetenv(name);
    }

    static void setDataDirs(const std::vector<std::string>& directories)
    {
        std::string value;
        for (const std::string& directory : directories)
            value += (value.empty() ? "" : ":") + directory;
        setenv("XDG_DATA_DIRS", value.c_str(), 1);
    }

    static void writeIndex(const std::string& root, const std::string& name, const std::string& inherits)
    {
        fs::create_directories(root);
        std::ofstream index(root + "/index.theme");
        index << "[Icon Theme]\nName=" << name << "\n";
        if (!inherits.empty())
            index << "Inherits=" << inherits << "\n";
        index << "Directories=48x48/apps\n\n[48x48/apps]\nSize=48\nContext=Applications\nType=Fixed\n";
    }

    // An empty file is enough: the lookup only finds it.
    static std::string writeIcon(const std::string& share, const std::string& theme, const std::string& name)
    {
        const std::string directory = share + "/icons/" + theme + "/48x48/apps";
        fs::create_directories(directory);
        const std::string path = directory + "/" + name + ".png";
        std::ofstream(path) << "";
        return path;
    }

    std::string iconName(const char* suffix) const { return "org.bayu.IconTest" + std::to_string(getpid()) + suffix; }

    std::string m_root;
    std::string m_home;
    std::string m_system;
    std::string m_flatpak;
    std::string m_theme;

private:
    Theme m_savedTheme;
    std::string m_savedHome;
    std::string m_savedDirs;
    bool m_hadHome = false;
    bool m_hadDirs = false;
};

TEST_F(ThemeIconLookupTest, FindsFlatpakIconsInEveryDataDirectory)
{
    // hicolor's index.theme is in /usr/share alone, as with Flatpak's exports.
    const std::string name = iconName("Flatpak");
    const std::string path = writeIcon(m_flatpak, "hicolor", name);
    EXPECT_EQ(themeIconPath(name, 48, 1), path);
}

TEST_F(ThemeIconLookupTest, FindsIconsInTheUserFlatpakExports)
{
    const std::string user = m_home + "/flatpak/exports/share";
    setDataDirs({m_system, user, m_flatpak});
    reloadThemeIcons();
    const std::string name = iconName("User");
    const std::string path = writeIcon(user, "hicolor", name);
    EXPECT_EQ(themeIconPath(name, 48, 1), path);
}

TEST_F(ThemeIconLookupTest, FallsBackToHicolorWhenTheThemeLacksTheIcon)
{
    const std::string name = iconName("Hicolor");
    const std::string path = writeIcon(m_system, "hicolor", name);
    EXPECT_EQ(themeIconPath(name, 48, 1), path);
}

TEST_F(ThemeIconLookupTest, PrefersTheCurrentThemeOverHicolor)
{
    const std::string name = iconName("Themed");
    writeIcon(m_flatpak, "hicolor", name);
    const std::string themed = writeIcon(m_system, m_theme, name);
    EXPECT_EQ(themeIconPath(name, 48, 1), themed);
}

TEST_F(ThemeIconLookupTest, DataHomeComesBeforeDataDirectoriesInTheirOrder)
{
    const std::string name = iconName("Order");
    writeIcon(m_flatpak, "hicolor", name);
    const std::string system = writeIcon(m_system, "hicolor", name);
    EXPECT_EQ(themeIconPath(name, 48, 1), system);

    reloadThemeIcons();
    const std::string home = writeIcon(m_home, "hicolor", name);
    EXPECT_EQ(themeIconPath(name, 48, 1), home);
}

TEST_F(ThemeIconLookupTest, FindsAnIconInstalledAfterAMiss)
{
    const std::string name = iconName("Later");
    fs::create_directories(m_flatpak + "/icons/hicolor/48x48/apps");
    EXPECT_EQ(themeIconPath(name, 48, 1), "");
    const std::string path = writeIcon(m_flatpak, "hicolor", name);
    EXPECT_EQ(themeIconPath(name, 48, 1), path);
}

TEST_F(ThemeIconLookupTest, FindsAnIconOfADataDirectoryCreatedAfterAMiss)
{
    // No Flatpak application yet: its exports do not exist when themes load.
    const std::string name = iconName("FirstApp");
    EXPECT_FALSE(fs::exists(m_flatpak));
    EXPECT_EQ(themeIconPath(name, 48, 1), "");
    const std::string path = writeIcon(m_flatpak, "hicolor", name);
    EXPECT_EQ(themeIconPath(name, 48, 1), path);
}

TEST_F(ThemeIconLookupTest, KeepsAMissForTheRetryInterval)
{
    setThemeIconMissRetry(std::chrono::hours(1));
    const std::string name = iconName("Kept");
    EXPECT_EQ(themeIconPath(name, 48, 1), "");
    const std::string path = writeIcon(m_flatpak, "hicolor", name);
    EXPECT_EQ(themeIconPath(name, 48, 1), "");

    setThemeIconMissRetry(std::chrono::milliseconds(0));
    EXPECT_EQ(themeIconPath(name, 48, 1), path);
}

TEST_F(ThemeIconLookupTest, ForgetsAFileThatWasRemoved)
{
    const std::string name = iconName("Removed");
    const std::string path = writeIcon(m_flatpak, "hicolor", name);
    EXPECT_EQ(themeIconPath(name, 48, 1), path);
    fs::remove(path);
    EXPECT_EQ(themeIconPath(name, 48, 1), "");
}

} // namespace
