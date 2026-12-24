// SPDX-License-Identifier: BSD-2-Clause
// Puts a green icon into the tray, and creates files in the given directory
// when it is used.
#include <QApplication>
#include <QFile>
#include <QMenu>
#include <QPixmap>
#include <QSystemTrayIcon>

int main(int argc, char** argv)
{
    qputenv("QT_QPA_PLATFORMTHEME", "vitre32");
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    auto const create = [directory = app.arguments().value(1)](QString const& name) {
        QFile file(directory + QLatin1Char('/') + name);
        if (!file.open(QIODevice::WriteOnly))
            qWarning("cannot create a file");
    };
    QPixmap picture(16, 16);
    picture.fill(QColor(0, 255, 0));
    QSystemTrayIcon icon { QIcon(picture) };
    QMenu menu;
    menu.addAction(QStringLiteral("A long enough text"), &app, [&] { create(QStringLiteral("tray-chosen")); });
    icon.setContextMenu(&menu);
    QObject::connect(&icon, &QSystemTrayIcon::activated, &app, [&](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger)
            create(QStringLiteral("tray-clicked"));
    });
    icon.show();
    return app.exec();
}
