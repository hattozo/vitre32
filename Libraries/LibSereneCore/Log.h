// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <string_view>

namespace Serene {

enum class LogLevel { Debug, Info, Warning, Error };

// Writes "component: level: message" to stderr. Debug lines appear only when
// SERENE_DEBUG is set in the environment.
void Log(LogLevel, std::string_view component, std::string_view message);

}
