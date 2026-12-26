// SPDX-License-Identifier: BSD-2-Clause
#include "SoundsTab.h"

#include <LibVitreCore/ForEdition.h>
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
    window.setFixedSize(361, 423);
    window.AddTab(new SoundsTab, QCoreApplication::translate("SoundSettings", "Sounds"), QStringLiteral("sounds"));
    window.show();
    return app.exec();
}
