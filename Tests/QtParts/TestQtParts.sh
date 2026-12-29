#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#   TestQtParts.sh PROGRAMS RunHeadless.sh SOURCES PROTOCOLS
set -u
programs=$1
headless=$2
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
bad=0
check() {
    if [ "$2" = "$3" ]; then
        echo "ok    $1"
    else
        echo "FAIL  $1: '$2' instead of '$3'"
        bad=1
    fi
}
look() { "$programs/SessionManager" --look-at-qt 2>/dev/null | cut -d ' ' -f 2; }

check "those of this build fit" "$(look)" ready
check "a newer Qt needs others" "$(VITRE_TEST_QT_VERSION=99.1.0 look)" missing

export VITRE_TEST_QT_PARTS="$work/parts" VITRE_SESSION_MANAGER="$programs/SessionManager" VITRE_QT_PARTS_SOURCES="$work/sources"
mkdir "$work/sources"
cp "$3"/*.cpp "$3"/*.h "$4"/* "$work/sources"
check "none are there" "$(look)" missing
"$programs/RebuildQtParts" --check
check "it says so" $? 1
# A program must run even so, with the look of Qt.
"$headless" "$programs/WindowServer" timeout 3 "$programs/QtUpdate" >"$work/log" 2>&1
check "programs run without them" $? 124
check "and say why they look so" "$(grep -o "To build it: vitre32 rebuild-qt" "$work/log" | sort -u)" "To build it: vitre32 rebuild-qt"
if ! "$programs/RebuildQtParts" >"$work/log" 2>&1; then
    cat "$work/log"
    grep -qE 'is installed|not installed' "$work/log" && [ $bad = 0 ] && exit 77
    exit 1
fi
check "they were built" "$(look)" ready
check "only for all of it" "$(find "$work/parts" -mindepth 1 -maxdepth 1 | wc -l)" 1
"$headless" "$programs/WindowServer" "$programs/TestDesktop" "$programs/Desktop" >"$work/log" 2>&1
check "panels work with them" $? 0
[ $bad = 0 ] || cat "$work/log"
# Never half of them
printf '#error\n' >>"$work/sources/PlatformTheme.cpp"
"$programs/RebuildQtParts" --force >"$work/log" 2>&1
check "what can't be built says so" $? 1
check "and leaves the others" "$(look)" ready
check "and nothing half done" "$(find "$work/parts" -mindepth 1 -maxdepth 1 | wc -l)" 1
exit $bad
