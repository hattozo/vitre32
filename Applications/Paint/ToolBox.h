// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "PaintCanvas.h"

#include <QPixmap>
#include <QWidget>

class QButtonGroup;

namespace Vitre {

// The settings of the current tool, as pictures to click on.
class OptionBox final : public QWidget {
    Q_OBJECT
public:
    explicit OptionBox(PaintCanvas&);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    struct Choice {
        QRect area;
        std::function<void()> choose;
        std::function<bool()> isChosen;
        std::function<void(QPainter&, QRect const&, bool chosen)> draw;
    };
    QList<Choice> Choices() const;

    PaintCanvas& m_canvas;
};

class ToolBox final : public QWidget {
    Q_OBJECT
public:
    explicit ToolBox(PaintCanvas&);

Q_SIGNALS:
    void Described(QString const&); // for the status bar, empty when it is over

protected:
    bool eventFilter(QObject*, QEvent*) override;

private:
    QButtonGroup* m_tools;
};

// The 28 colors. The left button chooses the foreground, the right one the
// background, and a double click changes the color itself.
class ColorBox final : public QWidget {
    Q_OBJECT
public:
    explicit ColorBox(PaintCanvas&);
    QSize sizeHint() const override { return IsAbove() ? QSize(270, 47) : QSize(270, 40); }
    void EditColor();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;

private:
    int ColorAt(QPoint) const;
    static QRect Cell(int);
    static bool IsAbove(); // the picture, since Windows Vista

    PaintCanvas& m_canvas;
    QList<QColor> m_colors;
    int m_last { 0 };
};

}
