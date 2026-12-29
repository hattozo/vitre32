#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# What System Configuration does as root, with made-up programs, and safe mode
#   TestConfigureSystem.sh DIRECTORY-WITH-THE-SCRIPTS
set -eu
export LC_ALL=C
scripts=$1
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
failures=0
is() {
    if [ "$2" != "$3" ]; then
        printf '%s:\n  %s\nand not\n  %s\n' "$1" "$2" "$3" >&2
        failures=$((failures + 1))
    fi
}
mkdir "$work/bin"
cp "$scripts/ConfigureSystem" "$work/bin"
for name in SetUpLogin KernelMessages systemctl bootctl; do
    printf '#!/bin/sh\necho "%s $*" >>"%s/calls"\n' "$name" "$work" >"$work/bin/$name"
    chmod +x "$work/bin/$name"
done
run() {
    rm -f "$work/calls"
    PATH=$work/bin:$PATH sh "$work/bin/ConfigureSystem" "$@" 2>/dev/null || echo failed
    cat "$work/calls" 2>/dev/null || true
}
is "all of it" "$(run "disable a.service b@x.service" "enable c.timer" "options vitre32.safe=minimal debug" "timeout 5" "default linux.conf" | tr '\n' ';')" \
    "systemctl disable -- a.service b@x.service;systemctl enable -- c.timer;SetUpLogin kernel-options vitre32.safe=minimal debug;KernelMessages timeout 5;bootctl set-default linux.conf;"
is "no options" "$(run "options ")" "SetUpLogin kernel-options"
for bad in "disable --now.service" "disable /etc/x.service" "disable a" "default ../x" "default -x" "reboot now" "timeout 1 2"; do
    is "$bad" "$(run "$bad")" failed
done
cd "$work"
touch a.service
is "no names of files" "$(run "disable *.service")" "systemctl disable -- *.service"

# Safe mode
root=$work/root
mkdir -p "$root/proc" "$root/usr/lib/systemd/system" "$root/etc/systemd/system/multi-user.target.wants" "$root/etc/systemd/system/timers.target.wants"
: >"$root/usr/lib/systemd/system/multi-user.target"
for unit in NetworkManager sshd vitre32-logon display-manager getty@tty1 sddm; do ln -s /x "$root/etc/systemd/system/multi-user.target.wants/$unit.service"; done
ln -s /x "$root/etc/systemd/system/timers.target.wants/backup.timer"
safe() {
    rm -rf "$work/early"
    mkdir "$work/early"
    echo "root=a $1 quiet" >"$root/proc/cmdline"
    VITRE_TEST_ROOT=$root sh "$scripts/SafeModeGenerator" "$work/normal" "$work/early" "$work/late"
    for file in "$work/early"/*; do
        [ -L "$file" ] || continue
        case ${file##*/} in wpa* | iwd* | systemd-* | *-wait-*) ;; *) printf '%s ' "${file##*/}" ;; esac
    done
}
is "not safe" "$(safe '')" ""
is "unknown" "$(safe vitre32.safe=other)" ""
is "network" "$(safe vitre32.safe=network)" "backup.timer sshd.service "
is "minimal" "$(safe vitre32.safe=minimal)" "NetworkManager.service backup.timer sshd.service "
is "shell" "$(safe vitre32.safe=shell)" "NetworkManager.service backup.timer default.target sshd.service "
is "masked" "$(readlink "$work/early/sshd.service")" /dev/null
is "console" "$(readlink "$work/early/default.target")" /usr/lib/systemd/system/multi-user.target
[ $failures = 0 ] || {
    echo "$failures failures" >&2
    exit 1
}
