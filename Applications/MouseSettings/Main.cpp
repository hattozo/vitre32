// SPDX-License-Identifier: BSD-2-Clause
#include "MouseTabs.h"

#include <LibVitreWayland/OnlyOne.h>

#include <QApplication>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Mouse"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.MouseSettings"));
    OnlyOne onlyOne(QStringLiteral("MouseSettings"));
    if (!onlyOne.Start())
        return 0;
    auto const tr = [](char const* text) { return QCoreApplication::translate("MouseSettings", text); };
    SettingsWindow window(tr("Mouse Properties"));
    window.SetSize(398, 423);
    window.AddTab(new ButtonsTab, tr("Buttons"), QStringLiteral("buttons"));
    window.AddTab(new PointersTab, tr("Pointers"), QStringLiteral("pointers"));
    window.AddTab(new MotionTab, tr("Motion"), QStringLiteral("motion"));
    window.OpenTab(app.arguments().value(1) == QLatin1String("-t") ? app.arguments().value(2) : QString());
    window.show();
    return app.exec();
}
