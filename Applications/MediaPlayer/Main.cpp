// SPDX-License-Identifier: BSD-2-Clause
#include "PlayerWindow.h"

#include <LibVitreMedia/AudioDisc.h>

#include <QApplication>
#include <QDir>
#include <QUrl>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Windows Media Player"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.MediaPlayer"));
    QStringList files;
    auto arguments = app.arguments().mid(1);
    qint64 position = 0;
    if (arguments.size() > 1 && arguments.first() == QLatin1String("--at")) {
        position = arguments[1].toLongLong();
        arguments = arguments.mid(2);
    }
    for (auto const& argument : std::as_const(arguments))
        files << (Vitre::AudioDisc::IsDisc(argument) ? argument : QUrl::fromUserInput(argument, QDir::currentPath(), QUrl::AssumeLocalFile).toLocalFile());
    Vitre::PlayerWindow window;
    window.GoTo(position);
    if (!files.isEmpty())
        window.Open(files);
    window.ShowWhenReady();
    return app.exec();
}
