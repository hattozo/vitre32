// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Gadget.h"

namespace Vitre {

class GadgetBar;

// A gadget on the desktop, with the bar beside it. It lies below all windows, unless the
// user wants it on top.
class DesktopGadget final : public QWidget {
    Q_OBJECT
public:
    explicit DesktopGadget(Gadget::Entry const&);

    Gadget& Content() const { return *m_gadget; }
    // Where the window has to be for the gadget to be at a place
    static QPoint Around(QPoint place);
    void MoveTo(QPoint place);
    void Apply(); // the layer
    bool IsOnTop() const { return m_gadget->Option("OnTop") == QLatin1String("true"); }

protected:
    bool eventFilter(QObject*, QEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void leaveEvent(QEvent*) override;
    void showEvent(QShowEvent*) override;

private:
    void Fit();
    void SetHovered(bool);
    void SetOpacity();
    void Drag(QPoint by);
    void Drop();

    Gadget* m_gadget;
    GadgetBar* m_bar;
    QPoint m_place;
    QPoint m_from; // as dragging began
    QPoint m_pressed;
    bool m_isPressed { false };
    bool m_isDragging { false };
    bool m_isHovered { false };
    bool m_movesWithKeys { false };
};

}
