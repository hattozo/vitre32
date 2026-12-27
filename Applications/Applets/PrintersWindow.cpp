// SPDX-License-Identifier: BSD-2-Clause
// "Printers" of Windows 2000 and XP. Since Windows Vista it is a page of the Control Panel.
#include "Widgets.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/Printers.h>

#include <QCoreApplication>
#include <QMainWindow>
#include <QMenuBar>
#include <QScrollArea>
#include <QStatusBar>
#include <QToolBar>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::PrintersWindow", text); }

void ShowPrinters()
{
    auto* window = new QMainWindow;
    window->setAttribute(Qt::WA_DeleteOnClose);
    auto const title = XdgPaths::Edition() == "2000" ? Tr("Printers") : Tr("Printers and Faxes");
    window->setWindowTitle(title);
    window->setWindowIcon(QIcon::fromTheme(QStringLiteral("printer")));
    auto* scroll = new QScrollArea;
    auto* view = new Printers::View;
    view->setBackgroundRole(QPalette::Base);
    view->setAutoFillBackground(true);
    scroll->setWidget(view);
    scroll->setWidgetResizable(true);
    window->setCentralWidget(scroll);
    auto* file = window->menuBar()->addMenu(Tr("&File"));
    auto* add = file->addAction(QIcon::fromTheme(QStringLiteral("printer")), Tr("&Add Printer"), window, [window] { Printers::Add(window); });
    file->addSeparator();
    file->addAction(Tr("&Close"), window, &QWidget::close);
    auto* look = window->menuBar()->addMenu(Tr("&View"));
    auto* refresh = look->addAction(QIcon::fromTheme(QStringLiteral("view-refresh")), Tr("&Refresh"), QKeySequence(Qt::Key_F5), view, &Printers::View::Refresh);
    AddHelpMenu(*window, title);
    auto* bar = window->addToolBar(Tr("Tools"));
    bar->setMovable(false);
    bar->setIconSize({ 16, 16 });
    bar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    bar->addActions({ add, refresh });
    window->setContextMenuPolicy(Qt::NoContextMenu);
    auto const count = [window, view] {
        view->setMinimumHeight(view->HeightFor(540));
        window->statusBar()->showMessage(Tr("%1 object(s)").arg(view->ItemCount()));
    };
    QObject::connect(view, &Printers::View::Changed, window, count);
    count();
    window->resize(560, 420);
    window->show();
}

}
