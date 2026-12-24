// SPDX-License-Identifier: BSD-2-Clause
#include "PlayerWindow.h"

#include <QApplication>
#include <QDir>
#include <QUrl>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Sound Player"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.SoundPlayer"));
    QStringList files;
    for (auto const& argument : app.arguments().mid(1))
        files << QUrl::fromUserInput(argument, QDir::currentPath(), QUrl::AssumeLocalFile).toLocalFile();
    Vitre32::PlayerWindow window;
    window.show();
    if (!files.isEmpty())
        window.Open(files);
    return app.exec();
}
