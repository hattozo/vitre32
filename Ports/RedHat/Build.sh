#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Builds a package for Fedora from the current commit. What it needs is
# installed with: sudo dnf builddep Ports/RedHat/vitre32.spec
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=$root/Ports/Out
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$out" "$work/SOURCES"
git -C "$root" archive --prefix=vitre32/ -o "$work/SOURCES/vitre32.tar.gz" HEAD
rpmbuild -bb --define "_topdir $work" \
    --define "vitre_release $(git -C "$root" rev-list --count HEAD).g$(git -C "$root" rev-parse --short HEAD)" "$here/vitre32.spec"
find "$work/RPMS" -name '*.rpm' ! -name '*-debug*' -exec cp {} "$out" \;
