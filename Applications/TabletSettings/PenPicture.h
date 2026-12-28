// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QWidget>

namespace Vitre {

// A pen that stands on its tip, in the taste of each version. It is drawn, as the pictures
// of the drivers belong to their makers.
class PenPicture final : public QWidget {
    Q_OBJECT
public:
    enum class Shows { Pen, Eraser };
    PenPicture(Shows, QWidget* parent);

    // Where the buttons are, in its own coordinates, for the lines that lead to them
    QPoint UpperButton() const;
    QPoint LowerButton() const;

protected:
    void paintEvent(QPaintEvent*) override;

private:
    Shows m_shows;
};

// A small picture of a tablet
QPixmap TabletPicture(int size);

}
