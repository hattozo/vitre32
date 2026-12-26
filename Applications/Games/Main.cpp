// SPDX-License-Identifier: BSD-2-Clause
//   Games minesweeper | solitaire | freecell | spider | hearts | mahjong | purble | chess
#include "Cards.h"
#include "Common.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Launcher.h>

#include <QApplication>
#include <QFileInfo>

#include <iostream>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    auto const name = app.arguments().value(1);
    struct {
        char const* argument;
        char const* id;
        QMainWindow* (*make)();
    } static constexpr games[] = {
        { "minesweeper", "Minesweeper", MakeMinesweeper },
        { "solitaire", "Solitaire", MakeSolitaire },
        { "freecell", "FreeCell", MakeFreeCell },
        { "spider", "Spider", MakeSpider },
        { "hearts", "Hearts", MakeHearts },
        { "mahjong", "Mahjong", MakeMahjong },
    };
    for (auto const& game : games) {
        if (name != QLatin1String(game.argument))
            continue;
        app.setApplicationName(QLatin1String(game.id));
        app.setDesktopFileName(QStringLiteral("org.vitre32.") + QLatin1String(game.id));
        CardPictures::LoadAppearance();
        LoadGameSounds(game.id);
        std::unique_ptr<QMainWindow> const window(game.make());
        if (!window)
            return 1;
        window->show();
        return app.exec();
    }
    // These are the originals, which Wine runs.
    for (auto const& [argument, file] : { std::pair { "purble", "PurblePlace/PurblePlace.exe" }, { "chess", "Chess/Chess.exe" } }) {
        if (name != QLatin1String(argument))
            continue;
        auto const path = XdgPaths::FindResource(std::string("WineGames/") + file);
        return path && Launcher().RunProgram(QFileInfo(QString::fromStdString(path->string()))) ? 0 : 1;
    }
    std::cerr << "usage: Games minesweeper | solitaire | freecell | spider | hearts | mahjong | purble | chess\n";
    return 2;
}
