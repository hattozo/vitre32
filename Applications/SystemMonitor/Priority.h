// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QString>

#include <array>
#include <optional>

#include <sys/types.h>

class QWidget;

namespace Vitre::Priority {

// The classes of Windows, from the first one to be served to the last. Unix has numbers
// for that, "nice" values.
enum class Class { Realtime, High, AboveNormal, Normal, BelowNormal, Low };
inline constexpr std::array All { Class::Realtime, Class::High, Class::AboveNormal, Class::Normal, Class::BelowNormal, Class::Low };

int NiceOf(Class);
Class ClassOf(int nice); // the nearest one
QString NameOf(Class);
std::optional<Class> Of(pid_t); // nothing if it has ended

// Asks for the password if it has to. False if it did not work, or the user did not want it.
bool Set(pid_t, QString const& program, Class, QWidget* parent);

// Task Manager itself comes before the programs that keep the computer busy.
void RaiseMyself();

}
