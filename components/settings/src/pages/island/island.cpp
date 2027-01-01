// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/island/island.h"

#include "base/paths.h"
#include "base/settings.h"

using namespace bayu::base;

namespace settings {

IslandSettings::IslandSettings()
    : m_island(dbus::Connection::session(), "org.bayu.Island", "/Island", "org.bayu.Island")
{
    // The compositor owns ~/.config/bayu/shell.conf and writes these keys
    // through its org.bayu.Island methods; read the current values here.
    const Settings shell(paths::bayuConfig("shell"));
    m_volumeEnabled = shell.boolValue("Shell/IslandVolume", false);
    m_brightnessEnabled = shell.boolValue("Shell/IslandBrightness", false);
    m_keyboardBacklightEnabled = shell.boolValue("Shell/IslandKeyboardBrightness", false);
    m_microphoneEnabled = shell.boolValue("Shell/IslandMicrophone", false);
}

void IslandSettings::setVolumeEnabled(bool enabled)
{
    if (enabled == m_volumeEnabled)
        return;
    m_island.send("SetVolumeEnabled", enabled);
    m_volumeEnabled = enabled;
}

void IslandSettings::setBrightnessEnabled(bool enabled)
{
    if (enabled == m_brightnessEnabled)
        return;
    m_island.send("SetBrightnessEnabled", enabled);
    m_brightnessEnabled = enabled;
}

void IslandSettings::setKeyboardBacklightEnabled(bool enabled)
{
    if (enabled == m_keyboardBacklightEnabled)
        return;
    m_island.send("SetKeyboardBrightnessEnabled", enabled);
    m_keyboardBacklightEnabled = enabled;
}

void IslandSettings::setMicrophoneEnabled(bool enabled)
{
    if (enabled == m_microphoneEnabled)
        return;
    m_island.send("SetMicrophoneEnabled", enabled);
    m_microphoneEnabled = enabled;
}

} // namespace settings
