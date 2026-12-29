// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QImage>
#include <QList>
#include <QPainterPath>
#include <QWidget>

namespace Vitre {

struct SnipPen {
    QColor color { Qt::blue };
    int width { 2 };
    bool isChisel { false }; // or round
};

// The snip in the middle of a large white page, and what is drawn on it: a pen covers what is
// below, a highlighter only colors it. Lines can go beyond the snip, which grows with them.
class SnipView final : public QWidget {
    Q_OBJECT
public:
    enum class Tool { Pen, Highlighter, Eraser };
    static constexpr int Margin = 400; // on all sides

    // With an ink, the line that chose it stays around it.
    SnipView(QImage, QPolygonF const& outline, QColor ink);
    void SetTool(Tool);
    void SetPen(SnipPen const&);
    QImage Result() const; // with the lines
    bool IsModified() const { return m_isModified; }
    void SetModified(bool modified) { m_isModified = modified; }

Q_SIGNALS:
    void Changed();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;

private:
    struct Line {
        QList<QPointF> points; // on the page
        QColor color;
        QSizeF tip;
        bool isRound;
        bool isMarker;
        QPainterPath shape; // of one that isn't round
    };
    static void Extend(Line&, QPointF);
    static void Draw(QPainter&, Line const&);
    static QRectF BoundsOf(Line const&);
    void Erase(QPointF);
    void UpdatePointer();

    QImage const m_image;
    QList<Line> m_lines;
    bool m_isDrawing { false };
    bool m_isModified { false };
    Tool m_tool { Tool::Pen };
    SnipPen m_pen;
};

}
