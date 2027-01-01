// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "base/dbus.h"

namespace settings {

// The Dynamic Island's level controls (Settings > Desktop > Dynamic Island):
// which controls the island shows in place of the built-in on-screen display.
// The compositor owns the shell's settings file and answers on org.bayu.Island.
class IslandSettings
{
public:
    IslandSettings();

    bool volumeEnabled() const { return m_volumeEnabled; }
    void setVolumeEnabled(bool enabled);

    bool brightnessEnabled() const { return m_brightnessEnabled; }
    void setBrightnessEnabled(bool enabled);

    bool keyboardBacklightEnabled() const { return m_keyboardBacklightEnabled; }
    void setKeyboardBacklightEnabled(bool enabled);

    bool microphoneEnabled() const { return m_microphoneEnabled; }
    void setMicrophoneEnabled(bool enabled);

private:
    bayu::base::dbus::Proxy m_island;
    bool m_volumeEnabled = false;
    bool m_brightnessEnabled = false;
    bool m_keyboardBacklightEnabled = false;
    bool m_microphoneEnabled = false;
};

} // namespace settings
