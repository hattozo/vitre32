// SPDX-License-Identifier: BSD-2-Clause
#include "ViewerWindow.h"

#include <QApplication>
#include <QDir>
#include <QUrl>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Picture Viewer"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.ImageViewer"));
    auto files = app.arguments().mid(1);
    bool const isSlideShow = files.removeAll(QStringLiteral("--slide-show")) > 0;
    if (files.isEmpty())
        files << QString();
    for (auto const& file : files) {
        auto* window = new Vitre::ViewerWindow;
        window->show();
        if (!file.isEmpty())
            window->Open(QUrl::fromUserInput(file, QDir::currentPath(), QUrl::AssumeLocalFile).toLocalFile());
        if (isSlideShow)
            window->StartSlideShow();
    }
    return app.exec();
}
