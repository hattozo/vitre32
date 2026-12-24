// SPDX-License-Identifier: BSD-2-Clause
#include "HelpMenu.h"

#include <QCoreApplication>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>

namespace Serene {

void AddHelpMenu(QMainWindow& window, QString const& program)
{
    auto const translate = [](char const* text) { return QCoreApplication::translate("HelpMenu", text); };
    auto* menu = window.menuBar()->addMenu(translate("&Help"));
    menu->addAction(translate("&About %1").arg(program), &window, [&window, program, translate] {
        QMessageBox::about(&window, translate("About %1").arg(program),
            translate("%1\nPart of Serene %2, in the style of SerenityOS.").arg(program, QStringLiteral(SERENE_VERSION)));
    });
}

}
