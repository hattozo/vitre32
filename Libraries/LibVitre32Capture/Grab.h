// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Capture.h"

#include <QImage>

namespace Vitre32 {

// One picture of a screen or window. Null if that is not possible. Runs the
// event loop until it has arrived.
QImage Grab(CaptureDisplay&, bool isWindow, QString const& id, bool withCursor);

}
