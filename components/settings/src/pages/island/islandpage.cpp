// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <memory>

#include "base/i18n.h"
#include "pages/island/island.h"
#include "widgets/card.h"
#include "widgets/listrow.h"
#include "widgets/sections.h"
#include "window/page.h"
#include "window/pagelist.h"

using bayu::i18n::tr;

namespace settings {

namespace {

class IslandPage : public Page
{
public:
    explicit IslandPage(SettingsWindow &window)
        : Page(window, tr("Dynamic Island"))
    {
        // Per-control switches: each one shows that control in the Dynamic
        // Island and skips the built-in on-screen display for it, so a key
        // press never shows two overlays.
        Section* controls = content()->addChild<Section>(tr("Show in the Dynamic Island"));
        Card* card = controls->addChild<Card>(Card::Style::List);

        SwitchRow* volume = card->addChild<SwitchRow>(tr("Volume"));
        volume->setName("island:volume");
        volume->setChecked(m_settings.volumeEnabled());
        volume->onToggled = [this](bool checked) { m_settings.setVolumeEnabled(checked); };

        SwitchRow* brightness = card->addChild<SwitchRow>(tr("Screen brightness"));
        brightness->setName("island:brightness");
        brightness->setChecked(m_settings.brightnessEnabled());
        brightness->onToggled = [this](bool checked) { m_settings.setBrightnessEnabled(checked); };

        SwitchRow* keyboard = card->addChild<SwitchRow>(tr("Keyboard backlight"));
        keyboard->setName("island:keyboard-brightness");
        keyboard->setChecked(m_settings.keyboardBacklightEnabled());
        keyboard->onToggled = [this](bool checked) { m_settings.setKeyboardBacklightEnabled(checked); };

        SwitchRow* microphone = card->addChild<SwitchRow>(tr("Microphone"));
        microphone->setName("island:microphone");
        microphone->setChecked(m_settings.microphoneEnabled());
        microphone->onToggled = [this](bool checked) { m_settings.setMicrophoneEnabled(checked); };

        content()->addChild<Footnote>(tr(
                "Each control you turn on appears in the Dynamic Island when its key is pressed, instead of the "
                "built-in on-screen display. While the Dynamic Island is turned off, the on-screen display is used."));
    }

private:
    IslandSettings m_settings;
};

} // namespace

static const PageRegistration registration("island", [](SettingsWindow &window) -> std::unique_ptr<Page> {
    return std::make_unique<IslandPage>(window);
});

} // namespace settings
