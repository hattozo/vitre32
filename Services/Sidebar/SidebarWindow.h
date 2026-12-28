// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Gadget.h"

#include <QPointer>
#include <QWidget>

namespace Vitre {

class GadgetBar;

// The strip at the right side of the desktop with the gadgets, as in Windows Vista.
// It lies below the windows, unless the user wants it on top.
class SidebarWindow final : public QWidget {
    Q_OBJECT
public:
    static constexpr int Width = 150;

    SidebarWindow();

    void Update(); // what GadgetHost has for it now
    void Insert(int number, int y);

protected:
    void paintEvent(QPaintEvent*) override;
    void PaintClassic(QPainter&);
    void resizeEvent(QResizeEvent*) override;
    void showEvent(QShowEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    enum class Part { None, Add, Previous, Next };
    Part PartAt(QPoint) const;
    static QPoint BarPlace(Gadget const&);
    // While it is dragged, to another place in the row or out of it
    void DragGadget(Gadget&, QPoint by);
    void DropGadget();
    void CheckHovered();
    void Arrange();
    void SaveOrder();
    void SetHovered(Gadget*);
    void Turn(int by);
    void ApplyPlace();

    QList<Gadget*> m_gadgets;
    GadgetBar* m_bar; // beside the gadget that the pointer is over
    QPointer<Gadget> m_hovered;
    QPointer<Gadget> m_dragged;
    int m_page { 0 };
    int m_pages { 1 };
    bool m_isHovered { false };
    Part m_part { Part::None };
    bool m_isPressed { false };
    QPoint m_from;       // where the gadget was as dragging began
    QPoint m_pressedAt;  // and the pointer
    bool m_isInRow { true }; // or already outside of the Sidebar
    int m_draggedNumber { 0 };
};

}
