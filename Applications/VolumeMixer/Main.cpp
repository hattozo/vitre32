// SPDX-License-Identifier: BSD-2-Clause
#include "MixerWindow.h"

#include <LibVitreWayland/OnlyOne.h>

#include <QApplication>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Volume Mixer"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.VolumeMixer"));
    Vitre::OnlyOne onlyOne(QStringLiteral("VolumeMixer"));
    if (!onlyOne.Start())
        return 0;
    Vitre::MixerWindow window;
    window.show();
    return app.exec();
}
