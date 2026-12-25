// SPDX-License-Identifier: BSD-2-Clause
#include "DeviceWindow.h"

#include <LibVitreWayland/OnlyOne.h>

#include <QApplication>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Device Manager"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.DeviceManager"));
    OnlyOne onlyOne(QStringLiteral("DeviceManager"));
    if (!onlyOne.Start({}))
        return 0;
    DeviceWindow window;
    window.show();
    return app.exec();
}
