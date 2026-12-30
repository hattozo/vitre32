#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Runs a command as the session of a WindowServer without a screen:
#   RunHeadless.sh path/to/WindowServer command [arguments...]
# VITRE_TEST_RENDERER=gles2 uses the graphics card, whose image formats differ.
set -eu
server=$1
shift
if [ "${VITRE_TEST_RENDERER:-pixman}" != pixman ] && ! ls /dev/dri/renderD* >/dev/null 2>&1; then
    exit 77 # no graphics card
fi

# Private directories, so that neither the user's settings nor a running
# session can be affected. The index would have all files of the computer.
directory=$(mktemp -d "${TMPDIR:-/tmp}/Vitre32Headless.XXXXXX")
# A program that was just ended may still write there for a moment. That must not turn
# a test that passed into one that failed, nor the other way round.
clean_up() {
    result=$?
    trap - EXIT
    for _ in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25; do
        rm -rf "$directory" 2>/dev/null && exit "$result"
        sleep 0.2
    done
    echo "$directory could not be removed" >&2
    exit "$result"
}
trap clean_up EXIT
chmod 700 "$directory"
mkdir "$directory/config" "$directory/computer"
# The version, for what depends on it from the first moment on
if [ -n "${VITRE_TEST_EDITION:-}" ]; then
    mkdir "$directory/config/Vitre32"
    printf '[Shell]\nEdition=%s\n' "$VITRE_TEST_EDITION" >"$directory/config/Vitre32/Settings.ini"
fi
# A wrong password would lock the account of whoever runs this. Tests put a program of their
# own in front of these if they want one.
mkdir "$directory/refuse"
for program in sudo su doas pkexec; do
    case $(command -v $program || true) in
    "" | /usr/* | /bin/* | /sbin/*)
        printf '#!/bin/sh\necho "%s: not in a test" >&2\nexit 1\n' "$program" >"$directory/refuse/$program"
        chmod +x "$directory/refuse/$program"
        ;;
    esac
done
PATH=$directory/refuse:$PATH
export PATH
# A session of ours has pointers of its own, which are not those that the tests expect.
unset XCURSOR_PATH XCURSOR_THEME XCURSOR_SIZE
VITRE_SKIP_SETUP=${VITRE_SKIP_SETUP-1} VITRE_NO_SOUNDS=${VITRE_NO_SOUNDS-1} VITRE_NO_AUTOSTART=1 VITRE_TEST_POLICIES=${VITRE_TEST_POLICIES:-$directory/computer/Policies.ini} VITRE_NO_INDEX=${VITRE_NO_INDEX-1} XDG_RUNTIME_DIR=$directory XDG_CONFIG_HOME=$directory/config \
WLR_BACKENDS=headless WLR_RENDERER=${VITRE_TEST_RENDERER:-pixman} WLR_HEADLESS_OUTPUTS=${VITRE_TEST_SCREENS:-1} \
    "$server" ${VITRE_TEST_SERVER_OPTIONS:-} --allow-virtual-input -- "$@"
