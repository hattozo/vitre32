// SPDX-License-Identifier: BSD-2-Clause
// Like SerenityOS's shot on the command line, and with a window of its own:
//   Shot [-c] [-d seconds] [-s index] [-a | -r | -w] [-p] [output]
//   Shot --window-only            opens the window
//   Shot --snip                   the Snipping Tool of Windows Vista
//   Shot --show desktop|screen|region|window     takes one at once, then opens it
#include "Camera.h"
#include "ClipboardOwner.h"
#include "ShotWindow.h"
#include "SnippingTool.h"

#include <LibVitreExplorer/DialogFrame.h>
#include <QApplication>
#include <QCommandLineParser>
#include <QTimer>

#include <cstring>
#include <iostream>

int main(int argc, char** argv)
{
    using namespace Vitre;
    if (argc == 3 && std::strcmp(argv[1], "--own-clipboard") == 0)
        return OwnClipboard(argv[2]);

    QApplication app(argc, argv);
    UseExplorerDialogs();
    if (argc == 2 && std::strcmp(argv[1], "--snip") == 0) {
        app.setApplicationName(QStringLiteral("Snipping Tool"));
        app.setDesktopFileName(QStringLiteral("org.vitre32.SnippingTool"));
        app.setQuitOnLastWindowClosed(false);
        SnippingTool tool;
        tool.AskAboutQuickLaunch();
        tool.Snip();
        return app.exec();
    }
    app.setApplicationName(QStringLiteral("Screenshot"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.Shot"));
    QCommandLineParser parser;
    parser.addHelpOption();
    QCommandLineOption const clipboard({ QStringLiteral("c"), QStringLiteral("clipboard") }, QStringLiteral("Output to clipboard"));
    QCommandLineOption const delay({ QStringLiteral("d"), QStringLiteral("delay") }, QStringLiteral("Seconds to wait before taking a screenshot"), QStringLiteral("seconds"));
    QCommandLineOption const screen({ QStringLiteral("s"), QStringLiteral("screen") }, QStringLiteral("The index of the screen (default: -1 for all screens)"), QStringLiteral("index"), QStringLiteral("-1"));
    QCommandLineOption const region({ QStringLiteral("r"), QStringLiteral("region") }, QStringLiteral("Select a region to capture"));
    QCommandLineOption const active({ QStringLiteral("a"), QStringLiteral("active-screen") }, QStringLiteral("Only the screen with the mouse pointer"));
    QCommandLineOption const window({ QStringLiteral("w"), QStringLiteral("window") }, QStringLiteral("Capture the active window"));
    QCommandLineOption const pointer({ QStringLiteral("p"), QStringLiteral("pointer") }, QStringLiteral("Include the mouse pointer"));
    QCommandLineOption const show(QStringLiteral("show"), QStringLiteral("Take one of the desktop, the active screen, a region or a window, and show it"), QStringLiteral("what"));
    QCommandLineOption const windowOnly(QStringLiteral("window-only"), QStringLiteral("Open the window without taking one"));
    parser.addOptions({ clipboard, delay, screen, active, region, window, pointer, show, windowOnly });
    parser.addPositionalArgument(QStringLiteral("output"), QStringLiteral("Output filename"), QStringLiteral("[output]"));
    parser.process(app);

    if (parser.isSet(show) || parser.isSet(windowOnly)) {
        ShotWindow shot;
        if (parser.isSet(windowOnly)) {
            shot.show();
        } else {
            auto const what = parser.value(show);
            QTimer::singleShot(0, &shot, [&shot, what] {
                shot.Take(what == QLatin1String("region") ? ShotKind::Region : what == QLatin1String("window") ? ShotKind::Window : what == QLatin1String("screen") ? ShotKind::Screen : ShotKind::Desktop);
            });
        }
        // It hides while it takes one, which must not end the program.
        app.setQuitOnLastWindowClosed(false);
        return app.exec();
    }

    ShotOptions options;
    options.kind = parser.isSet(region) ? ShotKind::Region : parser.isSet(window) ? ShotKind::Window : parser.isSet(active) ? ShotKind::Screen : ShotKind::Desktop;
    options.delay = std::max(0, parser.value(delay).toInt());
    options.screen = parser.value(screen).toInt();
    options.withCursor = parser.isSet(pointer);
    app.setQuitOnLastWindowClosed(false);
    int status = 0;
    QTimer::singleShot(0, &app, [&] {
        QString error;
        auto const image = TakeShot(options, error);
        if (image.isNull()) {
            if (!error.isEmpty())
                std::cerr << "Shot: " << error.toStdString() << '\n';
            status = error.isEmpty() ? 0 : 1;
        } else if (parser.isSet(clipboard)) {
            status = CopyShot(image) ? 0 : 1;
        } else {
            auto const path = parser.positionalArguments().value(0, ShotName());
            if (image.save(path)) {
                std::cout << path.toStdString() << std::endl;
            } else {
                std::cerr << "Shot: " << path.toStdString() << " could not be written\n";
                status = 1;
            }
        }
        app.quit();
    });
    app.exec();
    return status;
}
