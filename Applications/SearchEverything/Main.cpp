// SPDX-License-Identifier: BSD-2-Clause
//   SearchEverything [TEXT]
#include "SearchWindow.h"

#include <LibVitreWayland/OnlyOne.h>

#include <QApplication>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Search Everything"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.SearchEverything"));
    auto const text = app.arguments().value(1);
    OnlyOne onlyOne(QStringLiteral("SearchEverything"));
    if (!onlyOne.Start(text))
        return 0;
    EverythingWindow window(text);
    QObject::connect(&onlyOne, &OnlyOne::Wanted, &window, &EverythingWindow::SearchFor);
    window.show();
    return app.exec();
}
