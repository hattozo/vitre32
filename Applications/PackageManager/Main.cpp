// SPDX-License-Identifier: BSD-2-Clause
//   PackageManager [--updates | --search [TEXT]]
#include "PackageWindow.h"

#include <QApplication>
#include <QLineEdit>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Package Manager"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.PackageManager"));
    PackageWindow window;
    auto const arguments = app.arguments();
    if (arguments.value(1) == QLatin1String("--updates"))
        window.Open(PackageWindow::Updates);
    if (arguments.value(1) == QLatin1String("--search")) {
        window.Open(PackageWindow::Available);
        window.findChild<QLineEdit*>()->setText(arguments.mid(2).join(QLatin1Char(' ')));
    }
    window.show();
    return app.exec();
}
