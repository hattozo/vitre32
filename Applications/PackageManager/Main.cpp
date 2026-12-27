// SPDX-License-Identifier: BSD-2-Clause
//   PackageManager [--updates | --install FILE | --search [TEXT]]
#include "PackageWindow.h"

#include <LibVitreExplorer/DialogFrame.h>
#include <LibVitreWayland/OnlyOne.h>

#include <QApplication>
#include <QLineEdit>
#include <QTimer>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    UseExplorerDialogs();
    app.setApplicationName(QStringLiteral("Package Manager"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.PackageManager"));
    auto const wanted = app.arguments().mid(1).join(QLatin1Char(' '));
    OnlyOne onlyOne(QStringLiteral("PackageManager"));
    if (!onlyOne.Start(wanted))
        return 0;
    PackageWindow window;
    auto const open = [&window](QString const& what) {
        static QString const s_search = QStringLiteral("--search ");
        if (what == QLatin1String("--updates"))
            window.Open(PackageWindow::Updates);
        static QString const s_install = QStringLiteral("--install ");
        if (what.startsWith(s_install))
            QTimer::singleShot(0, &window, [&window, path = what.mid(s_install.size())] { window.InstallFiles({ path }); });
        if (what.startsWith(s_search)) {
            window.Open(PackageWindow::Available);
            window.findChild<QLineEdit*>()->setText(what.mid(s_search.size()));
        }
    };
    open(wanted);
    QObject::connect(&onlyOne, &OnlyOne::Wanted, &window, open);
    window.show();
    return app.exec();
}
