// SPDX-License-Identifier: BSD-2-Clause
//   WordPad [FILE...]
#include "WordPadWindow.h"

#include <LibVitreExplorer/DialogFrame.h>

#include <QApplication>
#include <QDir>
#include <QUrl>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    UseExplorerDialogs();
    app.setDesktopFileName(QStringLiteral("org.vitre32.WordPad"));
    auto const files = app.arguments().mid(1);
    if (files.isEmpty())
        (new WordPadWindow)->show();
    for (auto const& file : files) {
        auto* window = new WordPadWindow;
        window->Open(QUrl::fromUserInput(file, QDir::currentPath(), QUrl::AssumeLocalFile).toLocalFile());
        window->show();
    }
    return app.exec();
}
