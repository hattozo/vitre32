// SPDX-License-Identifier: BSD-2-Clause
#include "PlayerWindow.h"

#include <QApplication>
#include <QDir>
#include <QUrl>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Windows Media Player"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.MediaPlayer"));
    QStringList files;
    for (auto const& argument : app.arguments().mid(1))
        files << QUrl::fromUserInput(argument, QDir::currentPath(), QUrl::AssumeLocalFile).toLocalFile();
    Vitre::PlayerWindow window;
    if (!files.isEmpty())
        window.Open(files);
    window.ShowWhenReady();
    return app.exec();
}
