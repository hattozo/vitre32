#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Which system images are found, and that the recovery can translate what the scripts say.
# Making and restoring images needs real disks: that was tried in a virtual machine.
#   TestImageTools.sh SOURCES
set -eu
export LC_ALL=C
tools=$1/Services/Recovery
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
failures=0
is() {
    if [ "$2" != "$3" ]; then
        printf '%s:\n  %s\nand not\n  %s\n' "$1" "$2" "$3" >&2
        failures=$((failures + 1))
    fi
}
make() { # COMPUTER DATE FORMAT
    mkdir -p "$work/to/Vitre32 Image/$1/$2"
    printf 'image\t%s\t%s\t%s\tMade Up 1\tefi\t1000\n' "$3" "$2" "$1" >"$work/to/Vitre32 Image/$1/$2/Image"
}
make box "2026-12-20 190000" 1
make box "2026-12-27 190000" 1
make other "2026-12-24 120000" 1
mkdir -p "$work/to/Vitre32 Image/box/2026-12-28 190000" # one that was never finished
is "The images, the newest first" "$(sh "$tools/ImageTools" images "$work/to" | grep -c '^found')" 3
is "The newest" "$(sh "$tools/ImageTools" images "$work/to" | head -n 1 | grep -c '2026-12-27')" 1
is "Nothing in an empty directory" "$(mkdir "$work/no"; sh "$tools/ImageTools" images "$work/no")" ""
sh "$tools/ImageTools" remove "$work/to" all >/dev/null 2>&1 && is "remove without a number" worked refused
[ -d "$work/to/Vitre32 Image/box/2026-12-20 190000" ] || is "The images" gone there

# The words before the first variable have to be in the list of phrases.
for script in RecoveryTools ImageTools; do
    grep -oE '(fail|say (status|problem [a-z-]+|error)) "[^"$]{12,}' "$tools/$script" | sed 's/^[^"]*"//' | sort -u >"$work/said"
    while IFS= read -r text; do
        grep -qF -- "$text" "$1/Libraries/LibVitreCore/Phrases.cpp" || is "Phrases.cpp for $script" "" "$text"
    done <"$work/said"
done
exit $((failures > 0))
