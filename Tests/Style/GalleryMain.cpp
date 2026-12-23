// SPDX-License-Identifier: BSD-2-Clause
// Shows the gallery, or renders it: Gallery [window.png menu.png]
#include "Gallery.h"

#include <QApplication>
#include <QMenu>
#include <QTimer>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    auto* window = CreateGallery();
    window->show();
    if (argc == 3) {
        QTimer::singleShot(100, window, [&] {
            auto* menu = window->findChild<QMenu*>("FileMenu");
            menu->popup(window->mapToGlobal(QPoint(0, 0)));
            menu->setActiveAction(menu->actions().first());
            bool const ok = window->grab().save(argv[1]) && menu->grab().save(argv[2]);
            menu->close();
            QCoreApplication::exit(ok ? 0 : 1);
        });
    }
    int const result = app.exec();
    delete window;
    return result;
}
