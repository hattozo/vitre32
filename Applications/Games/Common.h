// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/ConfigFile.h>

#include <QImage>
#include <QMainWindow>
#include <QRect>

class QAction;
class QMenu;

namespace Vitre {

// What the games remember: Games.ini, beside the settings, so that it does not
// make every program read those again.
ConfigFile LoadGames();
void SaveGames(char const* section, std::initializer_list<std::pair<char const*, std::string>> values);

// The units in which the original dialogs are laid out, for their font.
inline QRect Dlu(int x, int y, int width, int height) { return QRect(QPoint(x * 3 / 2, y * 13 / 8), QPoint((x + width) * 3 / 2 - 1, (y + height) * 13 / 8 - 1)); }
inline QSize DluSize(int width, int height) { return { width * 3 / 2, height * 13 / 8 }; }

QAction* AddAction(QMenu&, QString const& text, QKeySequence const& shortcut, QObject* receiver, std::function<void()> const& action);

// A picture of a game since Windows Vista, with holes if it has some. Null before.
QImage GameSheet(char const* name);
// The sounds that the games have since then, which are on unless the user turns them
// off. Silent without them.
bool HasGameSounds();
void GameSound(char const* name);
// The item in the menu for that, for the games that had none before. Nothing without
// sounds
void AddSoundAction(QMenu&, char const* section);
void LoadGameSounds(char const* section);

// Each opens its window.
QMainWindow* MakeMinesweeper();
QMainWindow* MakeSolitaire();
QMainWindow* MakeFreeCell();
QMainWindow* MakeSpider();
QMainWindow* MakeHearts();
QMainWindow* MakeMahjong(); // null without the pictures

}
