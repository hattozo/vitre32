// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "CoverScreen.h"

#include <QPixmap>

namespace Vitre {

class ShellClient;

// "Turn off computer" and "Log Off Windows" of Windows XP, in its pictures
class TurnOffWindow final : public CoverWindow {
    Q_OBJECT
public:
    enum class Question { TurnOff, LogOff };
    TurnOffWindow(ShellClient&, Question);
    // With those pictures, and the look of Windows XP
    static bool IsAvailable();

protected:
    void paintEvent(QPaintEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    QPixmap const m_background;
    QPixmap const m_flag;
};

}
