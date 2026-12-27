// SPDX-License-Identifier: BSD-2-Clause
// Terminal [-k] [-e command [arguments...]]
//   -e  runs this instead of the shell. A single argument may be a whole
//       command line, as in SerenityOS.
//   --settings  only shows the settings
//   -k  stays open when the command has ended
#include "MainWindow.h"
#include "SettingsTabs.h"

#include <LibVitreShell/Restrictions.h>

#include <QApplication>
#include <QMessageBox>

#include <clocale>
#include <iostream>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Command Prompt"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.Terminal"));

    auto const arguments = app.arguments();
    if (arguments.size() == 2 && arguments[1] == QLatin1String("--settings")) {
        std::unique_ptr<QWidget> const settings(MakeSettingsWindow(nullptr));
        settings->show();
        return app.exec();
    }
    if (Restrictions::Refuses("NoCommandPrompt"))
        return 1;
    QStringList command;
    bool keepOpen = false;
    for (int i = 1; i < arguments.size(); ++i) {
        if (arguments[i] == QLatin1String("-k")) {
            keepOpen = true;
        } else if (arguments[i] == QLatin1String("-e") && i + 1 < arguments.size()) {
            command = arguments.mid(i + 1);
            break;
        } else {
            std::cerr << "usage: Terminal [-k] [-e command [arguments...]]\n";
            return 2;
        }
    }
    if (command.size() == 1 && command[0].contains(QLatin1Char(' ')))
        command = { QStringLiteral("/bin/sh"), QStringLiteral("-c"), command[0] };

    MainWindow window;
    if (auto const error = window.AddTerminal(command, {}, keepOpen); !error.isEmpty()) {
        QMessageBox::critical(nullptr, QStringLiteral("Command Prompt"), error);
        return 1;
    }
    window.show();
    return app.exec();
}
