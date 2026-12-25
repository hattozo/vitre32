// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreImport/ProgramDetails.h>

#include <QFileInfo>
#include <QIcon>

namespace Vitre {

// What kind of program a file is, whatever its name says, except that Wine
// needs the usual endings.
enum class ProgramType { None, Windows, Unix, Script };
ProgramType ProgramTypeOf(QFileInfo const&);

std::optional<Import::ProgramDetails> ReadProgramDetails(QFileInfo const&);
// The icon inside of a program for Windows. Null if there is none.
QIcon ReadProgramIcon(QFileInfo const&);

}
