// SPDX-License-Identifier: BSD-2-Clause
#include "HelpMenu.h"

#include "About.h"

#include <QGuiApplication>
#include <QDialog>
#include <QMainWindow>
#include <QMenuBar>

namespace Vitre {

void AddHelpMenu(QMainWindow& window, QString const& program)
{
    auto const translate = [](char const* text) { return QCoreApplication::translate("HelpMenu", text); };
    auto* menu = window.menuBar()->addMenu(translate("&Help"));
    menu->addAction(translate("&About %1").arg(program), &window, [&window, program] {
        // "Windows Media Player" is not part of a name here.
        CreateAboutDialog(&window, QString(program).remove(QLatin1String("Windows ")), window.windowIcon().isNull() ? QGuiApplication::windowIcon() : window.windowIcon())->open();
    });
}

}
