// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreVT/Terminal.h>

#include <QFont>

namespace Vitre {

// From the settings file, with the defaults of Windows' console and SerenityOS:
//
//   [Terminal]
//   Bell=Visible              or Beep, None
//   ConfirmClose=true
//   Font=Csilla               instead of the console's own from the ISO, or the
//                             fixed-width font of [Fonts]
//   FontSize=10
//   CursorShape=Underline     or Block, Bar
//   CursorBlink=true
//   HistorySize=1024
//   ShowScrollBar=true
//   Command=                  instead of the user's shell
struct TerminalSettings {
    enum class Bell { Visible, Beep, None } bell { Bell::Visible };
    bool confirmClose { true };
    bool customFont { false };
    QFont font;
    VT::CursorShape cursorShape { VT::CursorShape::Underline };
    bool cursorBlink { true };
    int historySize { 1024 };
    bool showScrollBar { true };
    QString command;

    static TerminalSettings Load();
    static QFont DefaultFont();
};

}
