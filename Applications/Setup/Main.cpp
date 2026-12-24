// SPDX-License-Identifier: BSD-2-Clause
#include "SetupWizard.h"

#include <LibVitreWayland/ShellClient.h>

#include <QApplication>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Setup"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.Setup"));
    Vitre::SetupWizard wizard;
    Vitre::MarkAsDialog(wizard);
    wizard.show();
    return app.exec();
}
