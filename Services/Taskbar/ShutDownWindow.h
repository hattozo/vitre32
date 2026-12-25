// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "CoverScreen.h"

class QComboBox;

namespace Vitre {

class ShellClient;

// "Shut Down Windows": asks what to do.
class ShutDownWindow final : public CoverWindow {
    Q_OBJECT
public:
    explicit ShutDownWindow(ShellClient&);
    // From the start menu. Does nothing if it is open already.
    static void Open(ShellClient&);

private:
    void Accept();

    ShellClient& m_shell;
    QComboBox* m_choice;
};

}
