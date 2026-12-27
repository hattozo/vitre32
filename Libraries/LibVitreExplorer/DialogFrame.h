// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "VistaBars.h"

namespace Vitre {

// From then on, the file dialog looks as in Windows Vista and 7, if that is the version.
// For whoever shows the dialogs of all programs.
void UseExplorerDialogs();

// The links at the left. `here` is the folder or the place that is open.
QList<LinksPane::Link> PlaceLinks(QString const& here, std::optional<Library> const& library, bool isDialog);

}
