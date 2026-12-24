// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QTreeView>

namespace Vitre32 {

// Files with their details, painted like SerenityOS's tables. Dragging a name
// moves the file, and dragging from anywhere else marks several.
class FileTable final : public QTreeView {
    Q_OBJECT
public:
    explicit FileTable(QWidget* parent = nullptr);

    void FitColumns();

    static constexpr int Padding = 6;
    static constexpr int IconWidth = 16 + 2 * Padding; // before the name

protected:
    void drawRow(QPainter*, QStyleOptionViewItem const&, QModelIndex const&) const override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
};

}
