// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/ProcessList.h>

#include <QString>

namespace Vitre {

// The file of the program that a process runs, or nothing: parts of the kernel
// have none. For programs in Wine it is the .exe and not Wine.
QString ProgramPath(ProcessInfo const&);
// "C:\Program Files\x.exe" in a prefix of Wine, which doesn't care about case
QString WinePath(QString const& prefix, QString const& path);

}
