// SPDX-License-Identifier: BSD-2-Clause
#pragma once

class QMainWindow;
class QString;

namespace Serene {

// The last menu of every program, with its "About" window.
void AddHelpMenu(QMainWindow&, QString const& program);

}
