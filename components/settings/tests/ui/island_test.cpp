// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <mutex>
#include <optional>
#include <string>

#include "input_test_support.h"
#include "pages/island/island.h"
#include "pagetest.h"
#include "widgets/listrow.h"
#include "window/settingswindow.h"

using namespace bayu::base;
using settings::testing::ServiceThread;
using settings::testing::findView;
using settings::testing::waitFor;

namespace {

// The compositor's org.bayu.Island as a stand-in: the four control switches'
// setters land here.
struct FakeIsland
{
    std::mutex mutex;
    bool volume = false;
    bool brightness = false;
    bool keyboard = false;
    bool microphone = false;
};

} // namespace

namespace {

TEST(IslandPage, HasEveryControl)
{
    PageFixture page("dock", "island");
    EXPECT_EQ(page.count("settings::SwitchRow"), 4);
    auto* volume = findView<settings::SwitchRow>(page.window->window().contentView(), "island:volume");
    auto* brightness = findView<settings::SwitchRow>(page.window->window().contentView(), "island:brightness");
    auto* keyboard = findView<settings::SwitchRow>(page.window->window().contentView(), "island:keyboard-brightness");
    auto* microphone = findView<settings::SwitchRow>(page.window->window().contentView(), "island:microphone");
    EXPECT_NE(volume, nullptr);
    EXPECT_NE(brightness, nullptr);
    EXPECT_NE(keyboard, nullptr);
    EXPECT_NE(microphone, nullptr);
}

struct IslandSettingsTest : ::testing::Test
{
    void SetUp() override
    {
        if (!settings::testing::hasSessionBus())
            GTEST_SKIP() << "no session bus";
        service.emplace("org.bayu.Island", [this](dbus::Connection& bus) {
            auto object = std::make_shared<dbus::Object>(&bus, "/Island", "org.bayu.Island");
            object->addMethod("SetVolumeEnabled", [this](bool enabled) {
                std::lock_guard guard(fake.mutex);
                fake.volume = enabled;
            });
            object->addMethod("SetBrightnessEnabled", [this](bool enabled) {
                std::lock_guard guard(fake.mutex);
                fake.brightness = enabled;
            });
            object->addMethod("SetKeyboardBrightnessEnabled", [this](bool enabled) {
                std::lock_guard guard(fake.mutex);
                fake.keyboard = enabled;
            });
            object->addMethod("SetMicrophoneEnabled", [this](bool enabled) {
                std::lock_guard guard(fake.mutex);
                fake.microphone = enabled;
            });
            object->publish();
            return std::shared_ptr<void>(object);
        });
        ASSERT_TRUE(service->start());
    }

    void TearDown() override
    {
        if (!service)
            return;
        service.reset();
        settings::testing::waitForNameGone("org.bayu.Island");
    }

    FakeIsland fake;
    std::optional<ServiceThread> service;
};

} // namespace

TEST_F(IslandSettingsTest, EachSwitchReachesTheCompositor)
{
    settings::IslandSettings settings;
    settings.setVolumeEnabled(true);
    settings.setBrightnessEnabled(true);
    settings.setKeyboardBacklightEnabled(true);
    settings.setMicrophoneEnabled(true);
    ASSERT_TRUE(waitFor([this] {
        std::lock_guard guard(fake.mutex);
        return fake.volume && fake.brightness && fake.keyboard && fake.microphone;
    }));
    EXPECT_TRUE(settings.volumeEnabled());
    EXPECT_TRUE(settings.brightnessEnabled());
    EXPECT_TRUE(settings.keyboardBacklightEnabled());
    EXPECT_TRUE(settings.microphoneEnabled());
}
