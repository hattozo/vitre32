#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Builds a package for Arch Linux from the current commit.
#   Build.sh [options of makepkg]
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=$root/Ports/Out
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$out"
cp "$here/PKGBUILD" "$here/vitre32.install" "$work"
cd "$work"
VITRE_SOURCE="file://$root" PKGDEST="$out" makepkg --force "$@"
