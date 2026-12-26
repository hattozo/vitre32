// SPDX-License-Identifier: BSD-2-Clause
//   Games minesweeper | solitaire | freecell | spider | hearts | mahjong | purble | chess
#include "Cards.h"
#include "Common.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/MissingParts.h>

#include <QApplication>
#include <QFileInfo>

#include <iostream>

// Those that the import has kept for Wine
static QString Original(char const* file)
{
    auto const path = Vitre::XdgPaths::FindResource(std::string("WineGames/") + file);
    return path ? QString::fromStdString(path->string()) : QString();
}

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    auto const name = app.arguments().value(1);
    struct {
        char const* argument;
        char const* id;
        QMainWindow* (*make)();
        char const* original { nullptr }; // of Windows Vista
    } static constexpr games[] = {
        { "minesweeper", "Minesweeper", MakeMinesweeper, "Minesweeper/MineSweeper.exe" },
        { "solitaire", "Solitaire", MakeSolitaire, "Cards/Solitaire.exe" },
        { "freecell", "FreeCell", MakeFreeCell, "Cards/FreeCell.exe" },
        { "spider", "Spider", MakeSpider, "Cards/SpiderSolitaire.exe" },
        { "hearts", "Hearts", MakeHearts, "Cards/Hearts.exe" },
        { "mahjong", "Mahjong", MakeMahjong, "Mahjong/Mahjong.exe" },
    };
    for (auto const& game : games) {
        if (name != QLatin1String(game.argument))
            continue;
        // Wine runs the originals, if both are there. Ours has their pictures, too.
        if (auto const path = game.original ? Original(game.original) : QString(); !path.isEmpty() && MissingParts::IsInstalled(QStringLiteral("wine")))
            return Launcher().RunProgram(QFileInfo(path)) ? 0 : 1;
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
    // Of these, there are only the originals.
    for (auto const& [argument, file] : { std::pair { "purble", "PurblePlace/PurblePlace.exe" }, { "chess", "Chess/Chess.exe" } }) {
        if (name != QLatin1String(argument))
            continue;
        auto const path = Original(file);
        return !path.isEmpty() && Launcher().RunProgram(QFileInfo(path)) ? 0 : 1;
    }
    std::cerr << "usage: Games minesweeper | solitaire | freecell | spider | hearts | mahjong | purble | chess\n";
    return 2;
}
