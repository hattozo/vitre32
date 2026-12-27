// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QStringList>

class QWidget;

// What a policy of the Local Group Policy Editor forbids, see LibVitreCore/Policy.h.
namespace Vitre::Restrictions {

// Whether the policy is on, in which case it tells the user so.
bool Refuses(char const* policy, QWidget* parent = nullptr);
// Whether programs of the desktop may start this one. It tells nobody.
bool Allows(QStringList const& command);
void Tell(QWidget* parent = nullptr);

}
