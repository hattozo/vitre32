// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QImage>

namespace Vitre {

// Screen is the one with the mouse pointer.
enum class ShotKind { Desktop, Region, Window, Screen };

struct ShotOptions {
    ShotKind kind { ShotKind::Desktop };
    int delay { 0 };   // in seconds
    int screen { -1 }; // all of them
    bool withCursor { false };
    // A region is chosen as in the Snipping Tool, with a red line and maybe a veil.
    bool isSnip { false };
    bool isFreeForm { false };
    bool hasVeil { true };
};

// Null if the user cancelled, with an empty error, or if it failed.
QImage TakeShot(ShotOptions const&, QString& error);

// Where screenshots go: screenshot-2026-12-24-18-30-00.png
QString ShotName();
// Keeps the image on the clipboard after this program ended.
bool CopyShot(QImage const&);

}
