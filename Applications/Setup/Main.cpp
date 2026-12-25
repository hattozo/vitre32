// SPDX-License-Identifier: BSD-2-Clause
#include "SetupWizard.h"

#include <LibVitreWayland/ShellClient.h>

#include <QApplication>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Setup"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.Setup"));
    using Vitre::SetupWizard;
    SetupWizard wizard(app.arguments().contains(QLatin1String("--login-screen")) ? SetupWizard::Purpose::LoginScreen : SetupWizard::Purpose::Desktop);
    Vitre::MarkAsDialog(wizard);
    wizard.show();
    return app.exec();
}
