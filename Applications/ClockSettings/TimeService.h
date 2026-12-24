// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QString>
#include <QVariantList>

class QWidget;

namespace Vitre {

// Asks the system to change its clock, over the interface that systemd defined
// and others implement too. It may ask for a password. Shows what went wrong
// and returns false if it did not work.
bool AskTimeService(QWidget* parent, QString const& method, QVariantList const& arguments);

}
