#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Builds packages for Debian and Ubuntu from the current commit. What it needs
# is installed with: sudo apt build-dep ./Ports/Debian
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=$root/Ports/Out
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$out" "$work/vitre32"
git -C "$root" archive HEAD | tar -x -C "$work/vitre32"
cp -r "$here/debian" "$work/vitre32/debian"
cd "$work/vitre32"
# A version for every commit
version="0.1.0+git$(git -C "$root" rev-list --count HEAD).$(git -C "$root" rev-parse --short HEAD)"
sed -i "1s/([^)]*)/($version)/" debian/changelog
dpkg-buildpackage --build=binary --no-sign
cp "$work"/*.deb "$out"
