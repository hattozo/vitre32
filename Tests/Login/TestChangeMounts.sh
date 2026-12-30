#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# What ChangeMounts does to a made-up fstab, without mounting anything
set -eu
export LC_ALL=C
program=$1
# Not in /tmp, where ChangeMounts mounts nothing
work=$(mktemp -d "$(pwd -P)/mounts.XXXXXX")
trap 'rm -rf "$work"' EXIT
failures=0
mkdir "$work/bin"
cat >"$work/bin/blkid" <<'X'
#!/bin/sh
eval "last=\${$#}"; key=$5
case $last:$key in
/dev/vitre-a:UUID) echo 1111-AAAA ;; /dev/vitre-a:TYPE) echo "${KIND:-ext4}" ;; /dev/vitre-a:LABEL) echo "My Files" ;;
/dev/vitre-b:UUID) echo 2222 ;; /dev/vitre-b:TYPE) echo crypto_LUKS ;;
/dev/vitre-c:UUID) echo 3333 ;; /dev/vitre-c:TYPE) echo ext4 ;;
esac
X
printf '#!/bin/sh\necho "$(basename "$0") $*" >>"%s/calls"\n[ ! -e "%s/fail-$(basename "$0")" ] || { echo "no such luck" >&2; exit 32; }\n' "$work" "$work" >"$work/bin/mount"
cp "$work/bin/mount" "$work/bin/umount"
cp "$work/bin/mount" "$work/bin/chown"
printf '#!/bin/sh\ncase "$*" in *--verify*) exit 0 ;; esac\ncat "%s/now" 2>/dev/null\n' "$work" >"$work/bin/findmnt"
printf '#!/bin/sh\nexit 1\n' >"$work/bin/mountpoint"
printf '#!/bin/sh\n[ "$2" = ntfs3 ] || [ "$1" = ntfs3 ]\n' >"$work/bin/modinfo"
chmod +x "$work/bin/"*
export VITRE_TEST_FSTAB=$work/fstab
me=$(id -un)

begin() {
    rm -rf "$work/calls" "$work/now" "$work"/fail-* "$work/place" "$work"/fstab*
    printf '# The usual\nUUID=9999 / ext4 rw 0 1\nUUID=3333 /home ext4 rw 0 2\n%s' "${1:-}" >"$work/fstab"
    cp "$work/fstab" "$work/before"
}
run() { PATH=$work/bin:$PATH "$program" "$@" >"$work/said" 2>"$work/errors"; }
is() {
    if [ "$2" != "$3" ]; then
        printf '%s:\n  %s\nand not\n  %s\n' "$1" "$2" "$3" >&2
        failures=$((failures + 1))
    fi
}
same() { is "$1" "$(cat "$work/fstab")" "$(cat "$work/before")"; is "$1: nothing left behind" "$(ls "$work" | grep -c 'fstab\.[A-Za-z0-9]\{6\}$')" 0; }
refuses() {
    name=$1
    shift
    if run "$@"; then is "$name" done refused; fi
    [ -s "$work/errors" ] || is "$name" "no reason" "a reason"
    same "$name"
}

begin
run add /dev/vitre-a "$work/place/my files" "$me" || is "add" "$(cat "$work/errors")" ""
is "the line" "$(tail -n 1 "$work/fstab")" "UUID=1111-AAAA $work/place/my\\040files ext4 defaults,nofail,x-systemd.device-timeout=5s 0 2"
is "the lines before" "$(head -n 3 "$work/fstab")" "$(cat "$work/before")"
is "the copy" "$(cat "$work/fstab.before-vitre32")" "$(cat "$work/before")"
is "mounted" "$(grep -c "^mount -- $work/place/my files$" "$work/calls")" 1
cp "$work/fstab" "$work/before"
refuses "twice" add /dev/vitre-a "$work/other" "$me"
run remove /dev/vitre-a || is "remove" "$(cat "$work/errors")" ""
is "as it was" "$(cat "$work/fstab")" "$(printf '# The usual\nUUID=9999 / ext4 rw 0 1\nUUID=3333 /home ext4 rw 0 2')"

# A file system without owners, and a last line without an end
begin "LABEL=Other /mnt/other xfs rw 0 0"
KIND=ntfs run add /dev/vitre-a "$work/place" "$me" || is "ntfs" "$(cat "$work/errors")" ""
is "ntfs" "$(tail -n 1 "$work/fstab")" "UUID=1111-AAAA $work/place ntfs3 uid=$(id -u),gid=$(id -g),umask=022,nofail,x-systemd.device-timeout=5s 0 0"
is "the last line" "$(sed -n 4p "$work/fstab")" "LABEL=Other /mnt/other xfs rw 0 0"

# If it can't be mounted, everything is as before.
begin
touch "$work/fail-mount"
refuses "can't be mounted" add /dev/vitre-a "$work/place" "$me"
[ ! -e "$work/place" ] || is "the folder" there gone

# In use elsewhere: from the next start on
begin
echo /run/media/me/MyFiles >"$work/now"
touch "$work/fail-umount"
run add /dev/vitre-a "$work/place" "$me" || is "in use" "$(cat "$work/errors")" ""
is "says so" "$(grep -c "next start" "$work/said")" 1
is "not mounted twice" "$(grep -c "^mount" "$work/calls" || true)" 0

begin
mkdir "$work/place"
touch "$work/place/file"
refuses "not empty" add /dev/vitre-a "$work/place" "$me"
for place in / /usr/lib/x /etc /home /boot/efi relative /mnt/../etc /mnt/ "/mnt/a
UUID=1 / ext4 rw 0 1"; do
    refuses "the folder $place" add /dev/vitre-a "$place" "$me"
done
refuses "encrypted" add /dev/vitre-b "$work/new" "$me"
refuses "the drive of the system" remove /dev/vitre-c
refuses "none of ours" remove /dev/vitre-a
refuses "nobody" add /dev/vitre-a "$work/new" "no such user"

# What somebody else has written stays as a comment.
begin 'LABEL="My\040Files" /mnt/files ext4 rw 0 0
# The end
'
run remove /dev/vitre-a || is "by its name" "$(cat "$work/errors")" ""
is "by its name" "$(sed -n '4,$p' "$work/fstab")" '# Turned off by Vitre32: LABEL="My\040Files" /mnt/files ext4 rw 0 0
# The end'
begin
ln -s "$work/before" "$work/link"
if VITRE_TEST_FSTAB=$work/link run add /dev/vitre-a "$work/new" "$me"; then is "a link" done refused; fi
exit "$failures"
