#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Runs a command as the session of a WindowServer without a screen:
#   RunHeadless.sh path/to/WindowServer command [arguments...]
# VITRE32_TEST_RENDERER=gles2 uses the graphics card, whose image formats differ.
set -eu
server=$1
shift
if [ "${VITRE32_TEST_RENDERER:-pixman}" != pixman ] && ! ls /dev/dri/renderD* >/dev/null 2>&1; then
    exit 77 # no graphics card
fi

# Private directories, so that neither the user's settings nor a running
# session can be affected.
directory=$(mktemp -d "${TMPDIR:-/tmp}/Vitre32Headless.XXXXXX")
trap 'rm -rf "$directory"' EXIT
chmod 700 "$directory"
mkdir "$directory/config"
XDG_RUNTIME_DIR=$directory XDG_CONFIG_HOME=$directory/config \
WLR_BACKENDS=headless WLR_RENDERER=${VITRE32_TEST_RENDERER:-pixman} WLR_HEADLESS_OUTPUTS=${VITRE32_TEST_SCREENS:-1} \
    "$server" ${VITRE32_TEST_SERVER_OPTIONS:-} --allow-virtual-input -- "$@"
