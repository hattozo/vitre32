// SPDX-License-Identifier: BSD-2-Clause
#include "SoundsTab.h"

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
    SettingsWindow window(QCoreApplication::translate("SoundSettings", "Sounds and Multimedia Properties"));
    window.setFixedSize(361, 423);
    window.AddTab(new SoundsTab, QCoreApplication::translate("SoundSettings", "Sounds"), QStringLiteral("sounds"));
    window.show();
    return app.exec();
}
