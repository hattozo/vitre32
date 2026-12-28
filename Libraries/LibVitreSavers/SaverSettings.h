// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Saver.h"

class QWidget;

namespace Vitre {

// The window for what can be set. False if the user went back on it.
bool ChangeSaverOptions(QWidget* parent, QString const& id, QString const& name, ConfigFile& settings);

}
