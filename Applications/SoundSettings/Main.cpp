// SPDX-License-Identifier: BSD-2-Clause
#include "DevicesTab.h"
#include "SoundsTab.h"

#include <LibVitreCore/ForEdition.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreWayland/OnlyOne.h>

#include <QApplication>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Sounds and Multimedia"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.SoundSettings"));
    OnlyOne onlyOne(QStringLiteral("SoundSettings"));
    if (!onlyOne.Start())
        return 0;
    UseLetters(Letters::Small);
    SettingsWindow window(ForEdition(QCoreApplication::translate("SoundSettings", "Sounds and Multimedia Properties"), QCoreApplication::translate("SoundSettings", "Sounds and Audio Devices Properties"), QCoreApplication::translate("SoundSettings", "Sound")));
    AudioDevices devices;
    if (XdgPaths::IsSince("Vista")) {
        window.setFixedSize(398, 423);
        window.AddTab(new DevicesTab(devices, false), QCoreApplication::translate("SoundSettings", "Playback"), QStringLiteral("playback"));
        window.AddTab(new DevicesTab(devices, true), QCoreApplication::translate("SoundSettings", "Recording"), QStringLiteral("recording"));
    } else {
        window.setFixedSize(361, 423);
    }
    window.AddTab(new SoundsTab, QCoreApplication::translate("SoundSettings", "Sounds"), QStringLiteral("sounds"));
    window.OpenTab(app.arguments().value(1) == QLatin1String("-t") ? app.arguments().value(2) : app.arguments().value(1));
    window.show();
    return app.exec();
}
