// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Gadget.h"

#include <QPointer>
#include <QVariantAnimation>

namespace Vitre {

// What appears beside a gadget: to close it, in Windows 7 to change its size, for its
// options, and to drag it.
class GadgetBar final : public QWidget {
    Q_OBJECT
public:
    // The one in the Sidebar is narrower.
    enum class Where { Sidebar, Desktop };
    GadgetBar(Where, QWidget* parent);

    void ShowFor(Gadget&, QPoint place);
    void Disappear();
    Gadget* Current() const { return m_gadget; }
    bool IsDragging() const { return m_isDragging; }
    static int WidthOf(Where);

Q_SIGNALS:
    void CloseWanted(Vitre::Gadget&);
    void OptionsWanted(Vitre::Gadget&);
    void SizeWanted(Vitre::Gadget&);
    // Since it began. The compositor counts the pointer from where the window was then.
    void Dragged(Vitre::Gadget&, QPoint by);
    void Dropped(Vitre::Gadget&);
    void Left();

protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    enum class Part { None, Close, Size, Options, Grip };
    struct Piece {
        Part part;
        QPixmap picture;
        int height;
        bool hasStates;
    };
    QList<Piece> Pieces() const;
    Part PartAt(QPoint) const;

    Where m_where;
    QPointer<Gadget> m_gadget;
    Part m_part { Part::None };
    Part m_pressed { Part::None };
    QPoint m_from;
    bool m_isDragging { false };
    QVariantAnimation m_fade;
};

}
