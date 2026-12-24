#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Runs a command as the session of a WindowServer without a screen:
#   RunHeadless.sh path/to/WindowServer command [arguments...]
set -eu
server=$1
shift

# Private directories, so that neither the user's settings nor a running
# session can be affected.
directory=$(mktemp -d "${TMPDIR:-/tmp}/SereneHeadless.XXXXXX")
trap 'rm -rf "$directory"' EXIT
chmod 700 "$directory"
mkdir "$directory/config"
XDG_RUNTIME_DIR=$directory XDG_CONFIG_HOME=$directory/config \
WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1 \
    "$server" ${SERENE_TEST_SERVER_OPTIONS:-} --allow-virtual-input -- "$@"
