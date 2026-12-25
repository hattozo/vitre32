// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QPixmap>
#include <QString>

class QPainter;

// The Welcome screen of Windows XP, which both the login screen and a locked
// screen show.
namespace Vitre::Welcome {

// With its pictures and the look of Windows XP, unless the user prefers the
// classic window: [Shell] WelcomeScreen
bool IsWanted();
bool IsAvailable(); // whatever the user prefers

inline constexpr QSize TileSize { 308, 72 };
inline constexpr int Foot = 96; // height of the dark area at the bottom
inline constexpr QRect Field { 73, 46, 161, 18 }; // for the password, in a tile
inline constexpr QRect Go { 243, 42, 26, 26 };

// Of the line between both halves. The people are to its right.
QPoint Middle(QSize screen);
void PaintBackground(QPainter&, QSize screen, QString const& instruction);

// "welcome", while the session starts
void PaintGreeting(QPainter&, QSize screen);

// Nothing but the logo and what the computer is doing
void PaintStatus(QPainter&, QSize screen, QString const& text);

struct Tile {
    QString name;
    QPixmap picture;
    QString message; // below the name
    bool isSelected { false };
    bool isHovered { false };
    bool hasField { true }; // for the password, if it is selected
};
void PaintTile(QPainter&, QPoint corner, Tile const&);
// One of its pictures, whose magenta pixels are transparent
QPixmap Picture(char const* name);

}
