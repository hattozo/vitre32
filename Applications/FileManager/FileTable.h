// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QTreeView>

namespace Vitre {

// Files with their details, Dragging a name
// moves the file, and dragging from anywhere else marks several.
class FileTable final : public QTreeView {
    Q_OBJECT
public:
    explicit FileTable(QWidget* parent = nullptr);

    void FitColumns();

    static constexpr int Padding = 3;
    static constexpr int IconWidth = 16 + 2 * Padding; // before the name

protected:
    void drawRow(QPainter*, QStyleOptionViewItem const&, QModelIndex const&) const override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;

private:
    bool const m_isVista;
};

}
