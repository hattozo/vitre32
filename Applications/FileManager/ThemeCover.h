// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <functional>

namespace Vitre {

// While everything gets another look, all screens fade to gray, with "Please Wait" in the
// middle, and `change` happens behind that. As filmed in Windows 7. Does it at once if
// the compositor can't show pictures of the screens.
void ChangeBehindCover(std::function<void()> change);

}
