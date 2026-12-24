// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitre32VT/Terminal.h>

#include <QFont>

namespace Vitre32 {

// From the settings file, with SerenityOS's defaults:
//
//   [Terminal]
//   Bell=Visible              or Beep, None
//   ConfirmClose=true
//   Font=Csilla               instead of the fixed-width font of [Fonts]
//   FontSize=10
//   CursorShape=Block         or Underline, Bar
//   CursorBlink=true
//   HistorySize=1024
//   ShowScrollBar=true
//   Command=                  instead of the user's shell
struct TerminalSettings {
    enum class Bell { Visible, Beep, None } bell { Bell::Visible };
    bool confirmClose { true };
    bool customFont { false };
    QFont font;
    VT::CursorShape cursorShape { VT::CursorShape::Block };
    bool cursorBlink { true };
    int historySize { 1024 };
    bool showScrollBar { true };
    QString command;

    static TerminalSettings Load();
};

}
