// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Drawing.h"

#include <QTimer>
#include <QWidget>

#include <functional>
#include <optional>

class QTextEdit;

namespace Vitre {

enum class Tool { FreeSelect, Select, Eraser, Fill, Pick, Magnifier, Pencil, Brush, Airbrush, Text, Line, Curve, Rectangle, Polygon, Ellipse, RoundedRectangle, Shape };

// What the box below the tools sets
struct ToolOptions {
    int eraser { 8 };
    Drawing::Brush brush { Drawing::Brush::Round };
    int brushSize { 4 };
    int pencil { 1 };
    int brushKind { 0 }; // of the nine in Windows 7
    int shape { 0 };     // for Tool::Shape
    int spray { 4 }; // radius
    int line { 1 };
    Drawing::Fill fill { Drawing::Fill::Outline };
    bool opaque { true };
};

// The picture and everything that the mouse does to it.
class PaintCanvas final : public QWidget {
    Q_OBJECT
public:
    static constexpr int Border = 3; // above and to the left
    explicit PaintCanvas(QWidget* parent = nullptr);

    // The picture with a selection that floats above it
    QImage Picture() const;
    void SetPicture(QImage const&); // forgets what could be undone
    // For whole pictures, as one step to undo
    void Change(QString const& name, std::function<QImage(QImage const&)> const&);
    // The selection if there is one, else all of it
    void ChangeSelected(std::function<QImage(QImage const&)> const&);

    void SetTool(Tool);
    Tool CurrentTool() const { return m_tool; }
    ToolOptions& Options() { return m_options; }
    // How thick the current tool draws
    int ToolSize() const;
    void SetToolSize(int);
    void OptionsChanged(); // also moves what is being drawn to them

    QColor Foreground() const { return m_foreground; }
    QColor Background() const { return m_background; }
    void SetColors(QColor foreground, QColor background);
    void SetZoom(int);
    int Zoom() const { return m_zoom; }
    void SetGrid(bool);
    void SetBare() { m_isBare = true; } // what is around it shines through the edge

    bool HasSelection() const { return !m_selection.isNull(); }
    QImage Selection() const; // transparent where it is not rectangular
    void SelectAll();
    void DeleteSelection();
    void Crop(); // to the selection
    void Paste(QImage const&);
    // Ends what is half done: a selection, a text, a curve or a polygon.
    void Finish();
    void Cancel();

    bool CanUndo() const { return !m_undo.isEmpty() || HasSelection(); }
    bool CanRedo() const { return !m_redo.isEmpty(); }
    void Undo();
    void Redo();
    bool IsModified() const { return m_modified; }
    void SetModified(bool);
    void SetTextFont(QFont const&);

    QSize sizeHint() const override;

Q_SIGNALS:
    void Changed();
    void ColorPicked(QColor, bool foreground);
    void ToolChanged(Tool);
    void PointerMoved(std::optional<QPoint>);
    void SizeShown(std::optional<QSize>); // of what is being drawn
    void ZoomChanged();
    void SizeChanged();
    void TextStarted(bool);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    static constexpr int s_border = Border;
    void PaintWith(QPoint from, QPoint to, QColor);
    static constexpr int s_handle = 3;
    enum class Drag { None, Draw, Select, Move, StretchSelection, Resize };

    QPoint ToPicture(QPoint) const;
    QRect ToWidget(QRect const&) const;
    int HandleAt(QPoint, QRect const&, bool all) const;
    void Remember();
    void DrawShape(QImage&, QPoint to) const;
    void FinishText();
    void Lift(); // takes the selection out of the picture
    void Drop();
    QPoint Constrained(QPoint) const;
    void UpdateCursor(QPoint);
    QCursor PointerOf(Tool) const;
    void Refit();

    QImage m_picture;
    QImage m_preview; // the same with what is being drawn
    QList<QImage> m_undo;
    QList<QImage> m_redo;
    bool m_modified { false };

    Tool m_tool { Tool::Pencil };
    Tool m_before { Tool::Pencil }; // to go back to from the magnifier or the dropper
    ToolOptions m_options;
    QColor m_foreground { Qt::black };
    QColor m_background { Qt::white };
    int m_zoom { 1 };
    bool m_grid { false };
    bool m_isBare { false };

    Drag m_drag { Drag::None };
    bool m_right { false }; // the right button draws with the other color
    QPoint m_start;
    QPoint m_last;
    int m_handle { -1 };
    QSize m_newSize;
    QTimer m_spray;

    QPolygon m_points;       // of a polygon, a curve or a free selection
    int m_bends { 0 };       // of a curve, so far
    QRect m_selection;       // where it is now
    QImage m_floating;       // what was taken out; null while it is only marked
    QImage m_mask;           // of a free selection
    QRect m_textBox;
    QTextEdit* m_text { nullptr };
    QFont m_font;
    QTimer m_ants;
    int m_phase { 0 };
};

}
