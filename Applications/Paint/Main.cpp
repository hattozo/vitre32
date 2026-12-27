// SPDX-License-Identifier: BSD-2-Clause
#include "PaintWindow.h"

#include <LibVitreExplorer/DialogFrame.h>
#include <QApplication>
#include <QDir>
#include <QTimer>
#include <QUrl>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    Vitre::UseExplorerDialogs();
    app.setApplicationName(QStringLiteral("Paint"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.Paint"));
    Vitre::PaintWindow window;
    window.show();
    if (auto const argument = app.arguments().value(1); !argument.isEmpty())
        QTimer::singleShot(0, &window, [&window, argument] { window.Open(QUrl::fromUserInput(argument, QDir::currentPath(), QUrl::AssumeLocalFile).toLocalFile()); });
    return app.exec();
}
