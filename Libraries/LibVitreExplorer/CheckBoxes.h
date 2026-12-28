// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QRect>

class QAbstractItemView;
class QModelIndex;
class QPainter;
class QStyleOptionViewItem;

namespace Vitre {

// Since Windows Vista, files can have check boxes, to select several with a pen
// ([FileManager] CheckBoxes, by default with a tablet). Each is only seen while the file
// is selected or the pointer is there.
namespace CheckBoxes {

static constexpr int Size = 13;
static constexpr int Space = 18; // beside the icon, where there is no room for it on top

bool AreOn();
// Lets a view change the selection with them.
void Add(QAbstractItemView&);
void Paint(QPainter&, QRect const&, QStyleOptionViewItem const&, bool isSelected);
bool IsPointerIn(QStyleOptionViewItem const&, QRect const& row);

}

}
