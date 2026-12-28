// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Gadget.h"

class QLineEdit;

namespace Vitre {

// "Gadget Gallery": what can be put on the desktop or into the Sidebar. All of it is drawn
// and measured as in the original.
class GadgetGallery final : public QWidget {
    Q_OBJECT
public:
    GadgetGallery();

Q_SIGNALS:
    void Chosen(QString const& kind);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    enum class Part { None, Previous, Next, Details, Cell };
    struct Spot {
        Part part { Part::None };
        int cell { -1 }; // of this page
        bool operator==(Spot const&) const = default;
    };
    QRect AreaOf(Spot) const;
    Spot SpotAt(QPoint) const;
    int Top() const; // of the cells
    int FooterTop() const;
    int PerPage() const;
    int Pages() const;
    void Filter();
    void Turn(int by);
    void Fit();
    void Choose();

    QLineEdit* m_search;
    QList<Gadget::Kind const*> m_shown;
    int m_page { 0 };
    int m_chosen { 0 }; // of all that are shown
    bool m_hasDetails { false };
    bool m_isPressed { false };
    Spot m_hot;
};

}
