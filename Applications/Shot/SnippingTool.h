// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "RegionSelector.h"

#include <QImage>
#include <QMainWindow>
#include <QPainterPath>
#include <QPointer>

class QLabel;
class QToolButton;

namespace Vitre {

// Lines over a picture: a pen covers what is below, a highlighter only colors it.
class SnipView final : public QWidget {
    Q_OBJECT
public:
    enum class Tool { Pen, Highlighter, Eraser };

    explicit SnipView(QImage);
    void SetTool(Tool);
    void SetPen(QColor color, int width);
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
        QList<QPointF> points;
        QColor color;
        double width;
        bool isMarker;
    };
    static void Draw(QPainter&, Line const&);
    QPointF PlaceOf(QMouseEvent const&) const; // in the picture
    void Erase(QPointF);

    QImage const m_image;
    QList<Line> m_lines;
    bool m_isDrawing { false };
    bool m_isModified { false };
    Tool m_tool { Tool::Pen };
    QColor m_color { Qt::blue };
    int m_width { 2 };
};

// That of Windows Vista: a small window that starts a snip, and then a larger one to
// write on it, save, copy and send it.
class SnippingTool final : public QMainWindow {
    Q_OBJECT
public:
    enum class Kind { FreeForm, Rectangular, Window, FullScreen };

    SnippingTool();
    void Snip(); // of the kind that was chosen last

protected:
    void closeEvent(QCloseEvent*) override;

private:
    void ShowStart();
    void ShowEditor(QImage const&);
    QToolButton* AddNewButton(QToolBar&);
    void AddMenus();
    bool Save();
    void Send();
    bool MayLeave(); // asks about a snip that was not saved
    void EditOptions();
    void CustomizePen();

    Kind m_kind;
    QPointer<SnipView> m_view;
    bool m_isTaking { false };
};

}
