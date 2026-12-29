#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# What KernelMessages does to the settings of boot loaders, in made-up directories
set -eu
export LC_ALL=C
program=$1
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
failures=0
mkdir "$work/bin" "$work/bare"
for name in sh sed grep cut head tail tr cat cmp mv rm chmod sync mkdir sort; do ln -s "$(command -v $name)" "$work/bare/$name"; done
printf '#!/bin/sh\necho "$0 $*" >>"%s/calls"\n' "$work" >"$work/bin/grub-mkconfig"
chmod +x "$work/bin/grub-mkconfig"

begin() {
    root=$work/root
    rm -rf "$root" "$work/calls"
    mkdir -p "$root/boot/loader/entries" "$root/boot/grub" "$root/etc/default" "$root/etc/kernel" "$root/proc" "$root/sys/firmware/efi/efivars"
    echo "root=/dev/sda1 rw" >"$root/proc/cmdline"
}
loader() { printf '\006\0\0\0%s' "$1" | sed 's/./&\x00/g' >"$root/sys/firmware/efi/efivars/LoaderInfo-4a67b082-0a4c-41cf-b6c7-440b29bb8c4f"; }
run() { PATH=$work/bin:$work/bare "$program" --root "$root" "$@" 2>"$work/errors"; }
is() {
    if [ "$2" != "$3" ]; then
        printf '%s:\n  %s\nand not\n  %s\n' "$1" "$2" "$3" >&2
        failures=$((failures + 1))
    fi
}

# systemd-boot, with an entry as archinstall writes it
begin
loader "systemd-boot 257"
entry=$root/boot/loader/entries/linux.conf
printf '# Created by: archinstall\ntitle   Arch Linux (quiet one)\nlinux   /vmlinuz-linux\ninitrd  /initramfs-linux.img\noptions root=PARTUUID=00-11 rw rootfstype=ext4\n' >"$entry"
cp "$entry" "$root/boot/loader/entries/linux-fallback.conf"
printf 'title Windows\nefi /EFI/Microsoft/Boot/bootmgfw.efi\n' >"$root/boot/loader/entries/other.conf.bak"
cp "$entry" "$work/before"
is "status" "$(run status)" shown
is "hide" "$(run hide)" ""
is "entry" "$(grep ^options "$entry")" "options root=PARTUUID=00-11 rw rootfstype=ext4 quiet"
is "other lines" "$(diff "$entry" "$work/before" | grep -c '^[<>]')" 2
cmp "$work/before" "$root/boot/loader/entries/linux-fallback.conf" || failures=$((failures + 1))
is "status after" "$(run status)" hidden
run hide
is "only once" "$(grep -o quiet "$entry" | wc -l)" 2
run restore
cmp "$work/before" "$entry" || failures=$((failures + 1))
is "nothing left behind" "$(ls "$root/boot/loader/entries" | tr '\n' ' ')" "linux-fallback.conf linux.conf other.conf.bak "

# The user had it already: that isn't ours to take away, unless they say so.
printf 'linux /a\noptions quiet root=a quiet quietly=1 loglevel=3\noptions b\n' >"$entry"
run hide
run restore
is "not ours" "$(run status)" hidden
run show
is "taken away" "$(grep ^options "$entry" | tr '\n' ';')" "options root=a quietly=1 loglevel=3;options b;"
printf 'linux /a' >"$entry"
run hide
is "no options" "$(tr '\n' ';' <"$entry")" "linux /a;options quiet;"

# A unified image, whose options are made into it
begin
loader "systemd-boot 257"
printf 'root=a rw\n' >"$root/etc/kernel/cmdline"
is "unified" "$(run hide)" initramfs
is "cmdline" "$(cat "$root/etc/kernel/cmdline")" "root=a rw quiet"
run show >/dev/null
is "cmdline back" "$(cat "$root/etc/kernel/cmdline")" "root=a rw"

# GRUB, whose settings are read by a shell
grub() {
    begin
    : >"$root/boot/grub/grub.cfg"
    printf 'GRUB_TIMEOUT=5\n#GRUB_CMDLINE_LINUX_DEFAULT="x"\n%s\nGRUB_CMDLINE_LINUX=""\n' "$1" >"$root/etc/default/grub"
    is "GRUB: $1: status" "$(run status)" shown
    run hide
    is "GRUB: $1" "$(sed -n 3p "$root/etc/default/grub")" "$2"
    is "GRUB: $1: value" "$(. "$root/etc/default/grub" && echo "$GRUB_CMDLINE_LINUX_DEFAULT$GRUB_CMDLINE_LINUX")" "$3"
    is "GRUB: $1: menu" "$(sed 's/.* -o //' "$work/calls")" "$root/boot/grub/grub.cfg"
    is "GRUB: $1: hidden" "$(run status)" hidden
    run show
    is "GRUB: $1: back" "$(. "$root/etc/default/grub" && echo "$GRUB_CMDLINE_LINUX_DEFAULT")" "$4"
}
grub 'GRUB_CMDLINE_LINUX_DEFAULT="loglevel=3 splash"' 'GRUB_CMDLINE_LINUX_DEFAULT="loglevel=3 splash quiet"' "loglevel=3 splash quiet" "loglevel=3 splash"
grub 'GRUB_CMDLINE_LINUX_DEFAULT=""' 'GRUB_CMDLINE_LINUX_DEFAULT="quiet"' quiet ""
grub "GRUB_CMDLINE_LINUX_DEFAULT='a b' # quiet, please" "GRUB_CMDLINE_LINUX_DEFAULT='a b quiet' # quiet, please" "a b quiet" "a b"
grub 'GRUB_CMDLINE_LINUX_DEFAULT=splash' 'GRUB_CMDLINE_LINUX_DEFAULT="splash quiet"' "splash quiet" splash
grub 'GRUB_CMDLINE_LINUX_DEFAULT=' 'GRUB_CMDLINE_LINUX_DEFAULT="quiet"' quiet ""

# The options of System Configuration, in every kind of file
begin
loader "systemd-boot 257"
printf 'title Linux\nlinux /a\noptions root=a rw quiet mem=foo nomodesetx xdebug vitre32.boot=01\n' >"$entry"
cp "$entry" "$work/before"
is "options: none" "$(run options)" ""
run set vitre32.safe=minimal nomodeset maxcpus=2 mem=2048M
is "options: entry" "$(grep ^options "$entry")" "options root=a rw quiet mem=foo nomodesetx xdebug vitre32.boot=01 vitre32.safe=minimal nomodeset maxcpus=2 mem=2048M"
is "options: set" "$(run options | tr '\n' ' ')" "maxcpus=2 mem=2048M nomodeset vitre32.safe=minimal "
run set vitre32.safe=network debug
is "options: others" "$(run options | tr '\n' ' ')" "debug vitre32.safe=network "
run set
cmp "$work/before" "$entry" || failures=$((failures + 1))
for bad in init=/bin/sh 'debug init=/bin/sh' maxcpus=0 maxcpus=2x mem=5 vitre32.safe=x quiet root=b 'mem=1M
x'; do
    run set debug "$bad" && failures=$((failures + 1))
    cmp "$work/before" "$entry" || failures=$((failures + 1))
done
is "options: grub" "$(begin; : >"$root/boot/grub/grub.cfg"; printf 'GRUB_TIMEOUT=5\nGRUB_CMDLINE_LINUX_DEFAULT="a quiet" # debug\n' >"$root/etc/default/grub"; run set vitre32.safe=shell systemd.show_status=1; run options | tr '\n' ' '; sed -n 2p "$root/etc/default/grub"; run set; sed -n 2p "$root/etc/default/grub"; grep -c . "$work/calls")" 'systemd.show_status=1 vitre32.safe=shell GRUB_CMDLINE_LINUX_DEFAULT="a quiet vitre32.safe=shell systemd.show_status=1" # debug
GRUB_CMDLINE_LINUX_DEFAULT="a quiet" # debug
2'
begin
loader "systemd-boot 257"
printf 'root=a\n' >"$root/etc/kernel/cmdline"
is "options: unified" "$(run set debug)" initramfs
is "options: unified file" "$(cat "$root/etc/kernel/cmdline")" "root=a debug"

# How long the menu waits
begin
loader "systemd-boot 257"
printf 'default linux.conf\ntimeout 3\nconsole-mode max' >"$root/boot/loader/loader.conf"
is "timeout" "$(run timeout)" 3
run timeout 10
is "timeout: set" "$(tr '\n' ';' <"$root/boot/loader/loader.conf")" "default linux.conf;timeout 10;console-mode max"
run timeout 5x && failures=$((failures + 1))
printf 'default linux.conf' >"$root/boot/loader/loader.conf"
run timeout 0
is "timeout: new" "$(tr '\n' ';' <"$root/boot/loader/loader.conf")" "default linux.conf;timeout 0;"
begin
: >"$root/boot/grub/grub.cfg"
printf 'GRUB_DEFAULT=0\nGRUB_TIMEOUT=5\nGRUB_TIMEOUT_STYLE=menu\n' >"$root/etc/default/grub"
run timeout 8
is "timeout: grub" "$(tr '\n' ';' <"$root/etc/default/grub")" "GRUB_DEFAULT=0;GRUB_TIMEOUT=8;GRUB_TIMEOUT_STYLE=menu;"

# One that is not known is left alone.
begin
loader "Limine 9"
is "unknown" "$(run status)" unknown
if run hide; then is "unknown changed" yes no; fi
grep -q quiet "$work/errors" || failures=$((failures + 1))

[ "$failures" = 0 ] || { echo "$failures failures" >&2; exit 1; }
