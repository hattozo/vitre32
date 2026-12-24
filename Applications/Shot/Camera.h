// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QImage>

namespace Vitre32 {

// Screen is the one with the mouse pointer.
enum class ShotKind { Desktop, Region, Window, Screen };

struct ShotOptions {
    ShotKind kind { ShotKind::Desktop };
    int delay { 0 };   // in seconds
    int screen { -1 }; // all of them
    bool withCursor { false };
};

// Null if the user cancelled, with an empty error, or if it failed.
QImage TakeShot(ShotOptions const&, QString& error);

// Where screenshots go: screenshot-2026-12-24-18-30-00.png
QString ShotName();
// Keeps the image on the clipboard after this program ended.
bool CopyShot(QImage const&);

}
