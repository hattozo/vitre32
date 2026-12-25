// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "GlassPopup.h"

#include <QPointer>
#include <QTimer>

namespace Vitre {

// The small live picture of a window, which Windows Vista shows once the pointer
// rests on a button of the taskbar. Several windows look like a stack.
class Thumbnail final : public GlassPopup {
    Q_OBJECT
public:
    explicit Thumbnail(QWidget& taskbar);

    static bool ArePossible();
    // `place` is that of the button on the screen. It is above that, or at the
    // right side if `beside`. Not at once, unless there is one already.
    void ShowFor(QList<ShellWindow*> const&, QRect const& place, bool beside = false);
    void Leave();

protected:
    void paintEvent(QPaintEvent*) override;

private:
    void Appear();
    void Place(QSize window);

    QWidget& m_taskbar;
    QTimer m_delay;
    QPointer<ShellWindow> m_window;
    int m_count { 0 };
    QRect m_place;
    bool m_isBeside { false };
};

}
