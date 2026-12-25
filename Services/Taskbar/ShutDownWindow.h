// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "CoverScreen.h"

#include <LibVitreShell/Power.h>

class QComboBox;

namespace Vitre {

class ShellClient;

// "Shut Down Windows": asks what to do.
class ShutDownWindow final : public CoverWindow {
    Q_OBJECT
public:
    explicit ShutDownWindow(ShellClient&);
    // From the start menu. Does nothing if it is open already.
    static void Open(ShellClient&, bool onlyLogOff = false);
    // With the sound of Windows' end
    static void Do(ShellClient&, Power::Action);

private:
    void Accept();

    ShellClient& m_shell;
    QComboBox* m_choice;
};

}
