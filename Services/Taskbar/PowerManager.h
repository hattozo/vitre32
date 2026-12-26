// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Battery.h>
#include <LibVitreShell/Brightness.h>
#include <LibVitreShell/PowerOptions.h>
#include <LibVitreWayland/ShellClient.h>

#include <QDBusUnixFileDescriptor>
#include <QObject>
#include <QTimer>

namespace Vitre {

// What a laptop needs: the buttons of its case and the lid, a battery that gets
// empty, the brightness, and other settings while it is not plugged in. The
// compositor itself turns the screens off.
class PowerManager final : public QObject {
    Q_OBJECT
public:
    explicit PowerManager(ShellClient&);

private:
    void Pressed(ShellClient::Shortcut);
    void Do(PowerOptions::Do);
    void PowerChanged();
    void Alarm(QString const& title, QString const& text);
    void ChangeBrightness(int step);
    Brightness& Lights();
    void SetProfile(std::string const&);
    void KeepButtons();

    ShellClient& m_shell;
    Battery m_battery;
    QTimer m_countdown;     // until the battery is considered empty
    int m_warnedAt { 101 }; // percent
    bool m_wasInUse { false };
    bool m_isFirst { true };
    QDBusUnixFileDescriptor m_buttons; // while it is open, logind leaves them to us
    Brightness* m_lights { nullptr };
    uint m_shown { 0 }; // the notification with the brightness
};

}
