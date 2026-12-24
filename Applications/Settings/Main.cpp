// SPDX-License-Identifier: BSD-2-Clause
// Shows every program that changes settings, like SerenityOS's Settings.
#include <LibVitre32Shell/IconDelegate.h>
#include <LibVitre32Shell/Launcher.h>

#include <QApplication>
#include <QLabel>
#include <QListWidget>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QStatusBar>

#include <algorithm>

int main(int argc, char** argv)
{
    using namespace Vitre32;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Settings"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.Settings"));

    QMainWindow window;
    window.setWindowTitle(QObject::tr("Settings"));
    window.setWindowIcon(QIcon::fromTheme(QStringLiteral("preferences-system")));
    auto* file = window.menuBar()->addMenu(QObject::tr("&File"));
    file->addAction(QIcon::fromTheme(QStringLiteral("application-exit")), QObject::tr("&Quit"), QKeySequence(Qt::CTRL | Qt::Key_Q), &window, &QWidget::close);
    auto* help = window.menuBar()->addMenu(QObject::tr("&Help"));
    help->addAction(window.windowIcon(), QObject::tr("&About Settings"), &window,
        [&] { QMessageBox::about(&window, QObject::tr("About Settings"), QObject::tr("Settings\n\nPart of Vitre32 %1").arg(QStringLiteral(VITRE32_VERSION))); });

    Launcher launcher;
    std::vector<std::pair<QString, DesktopEntry>> programs;
    for (auto const& entry : launcher.Entries()) {
        // Vitre32's own are hidden from the start menu, as they are here.
        if (!entry.HasCategory("Settings") || (entry.hidden && !entry.id.starts_with("org.vitre32.")))
            continue;
        auto name = QString::fromStdString(entry.name);
        if (name.endsWith(QLatin1String(" Settings")))
            name.chop(9);
        programs.emplace_back(name, entry);
    }
    std::sort(programs.begin(), programs.end(), [](auto const& a, auto const& b) { return a.first.localeAwareCompare(b.first) < 0; });

    auto* view = new QListWidget;
    view->setItemDelegate(new IconDelegate(false, view));
    view->setViewMode(QListView::IconMode);
    view->setMovement(QListView::Static);
    view->setResizeMode(QListView::Adjust);
    view->setGridSize({ IconDelegate::CellSize, IconDelegate::CellSize });
    view->setIconSize({ IconDelegate::IconSize, IconDelegate::IconSize });
    view->setAccessibleName(QObject::tr("Settings"));
    for (auto const& [name, entry] : programs) {
        auto* item = new QListWidgetItem(Launcher::IconFor(&entry), name, view);
        item->setData(Qt::AccessibleDescriptionRole, QString::fromStdString(entry.comment));
    }
    window.setCentralWidget(view);
    auto* description = new QLabel;
    window.statusBar()->addWidget(description, 1);
    QObject::connect(view, &QListWidget::currentItemChanged, &window, [&](QListWidgetItem* item) {
        description->setText(item ? item->data(Qt::AccessibleDescriptionRole).toString() : QString());
    });
    QObject::connect(view, &QListWidget::itemActivated, &window, [&](QListWidgetItem* item) { launcher.Launch(programs[std::size_t(view->row(item))].second); });

    window.resize(420, 265 + window.menuBar()->sizeHint().height());
    window.show();
    return app.exec();
}
