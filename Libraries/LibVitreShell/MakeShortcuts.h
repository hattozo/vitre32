// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QStringList>

class QWidget;

namespace Vitre {

// Links to files, which look and are called like shortcuts of Windows. Says so if one
// can't be made.
void MakeShortcuts(QStringList const& files, QString const& directory, QWidget* parent = nullptr);

}
