#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Runs the Serene desktop from the build directory, without installing it.
# On a text console it uses the whole screen; under X11 or Wayland it opens a
# window. Set BUILD to use a build directory other than Build.
set -eu
root=$(cd "$(dirname "$0")" && pwd)
build=${BUILD:-$root/Build}
if [ ! -x "$build/Bin/SessionManager" ]; then
    echo "Run.sh: Serene is not built yet. Run: cmake -B Build -G Ninja && cmake --build Build" >&2
    exit 1
fi
export SERENE_RES_DIR="$root/Base/Res"
export QT_PLUGIN_PATH="$build/QtPlugins${QT_PLUGIN_PATH:+:$QT_PLUGIN_PATH}"
exec "$build/Bin/SessionManager" "$@"
