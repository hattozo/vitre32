// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Gadget.h"

#include <QPointer>
#include <QWidget>

namespace Vitre {

class GadgetBar;
class GadgetGallery;

// The strip at the right side of the desktop with the gadgets, as in Windows Vista.
// It lies below the windows, unless the user wants it on top.
class SidebarWindow final : public QWidget {
    Q_OBJECT
public:
    static constexpr int Width = 150;

    SidebarWindow();

    void Add(QString const& kind);
    void OpenGallery();
    // While it is dragged, to another place in the row
    void DragGadget(Gadget&, int y);
    void DropGadget();
    void CloseGadget(Gadget&);
    void SetBarHovered(bool); // the pointer is on what belongs to the gadget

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
    Gadget* Make(Gadget::Entry const&);
    void Arrange();
    void SaveOrder();
    void SetHovered(Gadget*);
    void Turn(int by);
    void ApplyPlace();
    void FillMenu(QMenu&, Gadget*);

    QList<Gadget*> m_gadgets;
    QHash<Gadget*, QString> m_kinds;
    GadgetBar* m_bar; // beside the gadget that the pointer is over
    QPointer<Gadget> m_hovered;
    QPointer<Gadget> m_dragged;
    QPointer<GadgetGallery> m_gallery;
    int m_page { 0 };
    int m_pages { 1 };
    bool m_isHovered { false };
    bool m_isInFront { false }; // for the moment
    Part m_part { Part::None };
};

}
