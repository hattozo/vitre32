// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QItemSelection>
#include <QTimer>
#include <QStyledItemDelegate>
#include <QTreeView>

#include <optional>

namespace Vitre {

// Files with their details. Dragging a name moves the file, and dragging from anywhere
// else marks several: in Windows Vista with a frame, as in the other views.
class FileTable final : public QTreeView {
    Q_OBJECT
public:
    explicit FileTable(QWidget* parent = nullptr);

    void FitColumns();
    void setRootIndex(QModelIndex const&) override;
    // What draws the cells, for others that look the same
    static QStyledItemDelegate* MakeCells(QObject* parent);

    static constexpr int Padding = 3;
    static constexpr int IconWidth = 16 + 2 * Padding; // before the name

protected:
    void drawRow(QPainter*, QStyleOptionViewItem const&, QModelIndex const&) const override;
    void keyPressEvent(QKeyEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void paintEvent(QPaintEvent*) override;

private:
    // A frame that the user draws, in coordinates of the whole table
    struct Band {
        QPoint from;
        QPoint to;
        bool isVisible { false }; // the pointer has moved far enough
        QItemSelection before;    // stays selected, with Ctrl or Shift
    };
    QPoint Offset() const { return { horizontalOffset(), verticalOffset() }; }
    void DragBand(QPoint at);
    void EndBand();

    std::optional<Band> m_band;
    QTimer m_scroll; // while the pointer is above or below the table
    QTimer m_saveColumns;
    bool m_isFitting { false };
    bool const m_isVista;
    bool m_isTouched { false };
};

}
