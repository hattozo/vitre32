// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QImage>
#include <QString>
#include <QStringList>

namespace Vitre {

// Themes of pointers, as X11 has them: directories with a file for each shape.
QStringList PointerThemes();
// The first picture of a pointer. Null if the theme does not have it.
QImage LoadPointer(QString const& theme, QString const& name, int size = 24);

}
