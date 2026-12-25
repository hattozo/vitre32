// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QListView>

namespace Vitre {

class IconDelegate;

// Files as large icons. Only the icon and its label belong to a file. Between
// them, the mouse can begin to mark several.
class IconView : public QListView {
    Q_OBJECT
public:
    explicit IconView(bool onDesktop, QWidget* parent = nullptr);

    QModelIndex indexAt(QPoint const&) const override;

protected:
    IconDelegate& Delegate() const;
    void setSelection(QRect const&, QItemSelectionModel::SelectionFlags) override;

private:
    bool Touches(QModelIndex const&, QRect const&) const;
};

}
