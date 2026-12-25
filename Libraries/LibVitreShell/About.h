// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QIcon>
#include <QString>

class QDialog;
class QWidget;

namespace Vitre {

// The window that winver.exe and all programs of Windows show. Without a
// program, it is about the desktop itself. It deletes itself when it closes.
QDialog* CreateAboutDialog(QWidget* parent, QString const& program = {}, QIcon const& icon = {});

}
