// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_OSD_OSD_H_
#define BAYU_SHELL_OSD_OSD_H_

#include <functional>
#include <memory>
#include <string>

#include "base/signal.h"
#include "base/timer.h"
#include "shell/shell.h"

namespace bayu::base::dbus {
class Object;
}

namespace bayu::shell {

class LevelTrack;
class ShellWindow;

// What the on-screen display shows the levels of and sets: the default sink
// and source, the backlight and the keyboard backlight. Setters answer
// asynchronously; changed() follows what the services report.
class OsdLevels
{
public:
    virtual ~OsdLevels() = default;

    // Volumes on PipeWire's cubic scale, 1 being normal.
    virtual bool hasSink() const = 0;
    virtual double volume() const = 0;
    virtual bool muted() const = 0;
    virtual void setVolume(double volume) = 0;
    virtual void setMuted(bool muted) = 0;

    virtual bool hasMicrophone() const = 0;
    virtual double microphoneVolume() const = 0;
    virtual bool microphoneMuted() const = 0;
    virtual void setMicrophoneMuted(bool muted) = 0;

    // Percent.
    virtual bool brightnessEnabled() const = 0;
    virtual int brightness() const = 0;
    virtual void setBrightness(int value) = 0;

    // Zero without a keyboard backlight.
    virtual int keyboardMaximum() const = 0;
    virtual int keyboardBrightness() const = 0;
    virtual void setKeyboardBrightness(int value) = 0;

    base::Signal<> changed;
    // The keyboard backlight's own hotkey changed it.
    base::Signal<> keyboardChangedByFirmware;
};

// The session's: PipeWire, org.bayu.Services.Brightness and UPower.
std::unique_ptr<OsdLevels> createSessionOsdLevels(base::dbus::Connection *sessionBus);

// The on-screen display: the level a volume,
// microphone or brightness key set, a glass panel with the control centre's
// track, top centre below the status bar, gone 1.5 s after the last key.
// Serves org.bayu.Osd at /Osd, which the compositor's media keys call.
class Osd : public Component
{
public:
    enum class Kind {
        Volume,
        Microphone,
        Brightness,
        KeyboardBrightness,
    };

    // The level the OSD shows right now, for a presenter that draws it
    // elsewhere (the Dynamic Island's level HUD).
    struct LevelState
    {
        Kind kind = Kind::Volume;
        // Normalized 0..1, honouring a just-requested value.
        double position = 0;
        bool muted = false;
        // The SVG file for the level, as the OSD's LevelTrack draws it.
        std::string iconFile;
    };

    static constexpr int kWidth = 280;
    static constexpr int kTrackHeight = 22;
    static constexpr int kPadding = 16;
    static constexpr int kHeight = kTrackHeight + 2 * kPadding;
    // PanelStyle.popupMargin: the gap below the status bar.
    static constexpr int kTopMargin = 6;
    // FishUI's bigRadius * 1.5.
    static constexpr double kRadius = 18;
    static constexpr std::chrono::milliseconds kHideDelay {1500};
    // How long a requested value stands for the reported one.
    static constexpr std::chrono::milliseconds kSettle {500};

    Osd(Shell *shell, std::unique_ptr<OsdLevels> levels);
    ~Osd() override;

    bool registerService();

    void volumeUp();
    void volumeDown();
    void toggleMute();
    void toggleMicrophoneMute();
    void brightnessUp();
    void brightnessDown();
    void keyboardBrightnessUp();
    void keyboardBrightnessDown();

    // The normalized level shown now (0..1), its icon and mute state.
    LevelState levelState() const;
    // Whether the level has a backend now (a sink, a backlight, a mic).
    bool available(Kind kind) const;
    // An absolute level from another presenter's slider, fraction 0..1.
    // Updates the same pending state as the level keys; the microphone has
    // no level (its key only toggles the mute), so it is ignored.
    void setLevel(Kind kind, double fraction);
    // The levels themselves, for a presenter that follows their changes.
    OsdLevels *levels() { return m_levels.get(); }
    const OsdLevels *levels() const { return m_levels.get(); }

    Kind kind() const { return m_kind; }
    ShellWindow *window() const { return m_window.get(); }
    LevelTrack *track() const { return m_track; }
    bool isShown() const;
    // Where the OSD goes on the primary output's work area.
    base::Rect geometry() const;

    // Optional presenter: when it returns true for a level, the OSD window
    // stays hidden and the presenter (the Dynamic Island's level HUD) shows
    // it instead. Set by the shell once both components exist.
    std::function<bool(Kind)> presenter;

private:
    void present(Kind kind);
    void hide();
    void place();
    void update();
    void applyGlass();
    void settle();
    double position() const;
    std::string iconFile() const;

    double volume() const;
    bool muted() const;
    bool microphoneMuted() const;
    double brightness() const;
    int keyboardBrightness() const;
    void stepBrightness(int steps);
    void stepKeyboardBrightness(int steps);

    Shell *m_shell;
    std::unique_ptr<OsdLevels> m_levels;
    std::unique_ptr<ShellWindow> m_window;
    LevelTrack *m_track = nullptr;
    Kind m_kind = Kind::Volume;
    // Requested and not reported yet; negative for none.
    double m_pendingVolume = -1;
    int m_pendingMuted = -1;
    int m_pendingMicrophoneMuted = -1;
    double m_pendingBrightness = -1;
    int m_pendingKeyboardBrightness = -1;
    base::Timer m_hideTimer;
    base::Timer m_settleTimer;
    std::unique_ptr<base::dbus::Object> m_service;
    std::vector<base::Subscription> m_subscriptions;
};

} // namespace bayu::shell

#endif // BAYU_SHELL_OSD_OSD_H_
