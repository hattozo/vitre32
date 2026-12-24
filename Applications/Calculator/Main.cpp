// SPDX-License-Identifier: BSD-2-Clause
#include "CalculatorWindow.h"

#include <QApplication>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Calculator"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.Calculator"));
    Vitre32::CalculatorWindow window;
    window.show();
    return app.exec();
}
