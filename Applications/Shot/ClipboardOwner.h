// SPDX-License-Identifier: BSD-2-Clause
#pragma once

namespace Serene {

// Offers a PNG file on the clipboard, and deletes the file. Returns once
// something else was copied. Uses no Qt, to stay small.
int OwnClipboard(char const* path);

}
