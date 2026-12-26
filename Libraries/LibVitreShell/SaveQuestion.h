// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QMessageBox>

class QWidget;

namespace Vitre {

// Before something is lost that the user has not saved. In Windows Vista, it is a window
// with "Save", "Don't Save" and "Cancel"; before that, a message box with `before`.
// Yes to save it, No to throw it away, or Cancel
QMessageBox::StandardButton AskToSave(QWidget* parent, QString const& program, QString const& name, QString const& before);

}
