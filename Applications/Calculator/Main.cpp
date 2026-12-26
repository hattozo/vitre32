// SPDX-License-Identifier: BSD-2-Clause
#include "CalculatorWindow.h"
#include "SevenWindow.h"

#include <LibVitreCore/XdgPaths.h>

#include <QApplication>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Calculator"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.Calculator"));
    if (Vitre::XdgPaths::IsSince("7") && Vitre::SevenWindow::IsPossible()) {
        Vitre::SevenWindow window;
        window.show();
        return app.exec();
    }
    Vitre::CalculatorWindow window;
    window.show();
    return app.exec();
}
