#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# What Startup Repair and System Restore find and change, in a made-up system without any
# disk. All of it was also tried with real disks in a virtual machine.
#   TestRecoveryTools.sh RECOVERYTOOLS
set -eu
export LC_ALL=C
tools=$1
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
failures=0
is() {
    if [ "$2" != "$3" ]; then
        printf '%s:\n  %s\nand not\n  %s\n' "$1" "$2" "$3" >&2
        failures=$((failures + 1))
    fi
}
mkdir -p "$work/bin" "$work/top/proc" "$work/run"
sys=$work/top/system
cat >"$work/bin/blkid" <<'EOF'
#!/bin/sh
case "$*" in
"-t UUID=1111 -o device") echo /dev/one ;;
"-o value -s TYPE /dev/one") cat "$KIND" ;;
"-o value -s UUID /dev/one") echo 1111 ;;
"-t UUID=AB-CD -o device") echo /dev/boot ;;
"-o device") ;;
*) exit 2 ;;
esac
EOF
echo ext4 >"$work/kind"
export KIND="$work/kind"
for name in e2fsck mkinitcpio pacman mount umount btrfs; do
    printf '#!/bin/sh\necho "%s $*" >>"%s/calls"\n' "$name" "$work" >"$work/bin/$name"
done
echo 'exit $(cat "$KIND.damage" 2>/dev/null || echo 0)' >>"$work/bin/e2fsck"
chmod +x "$work/bin"/*
echo "root=UUID=1111 rw" >"$work/top/proc/cmdline"
: >"$work/top/proc/mounts"
run() {
    : >"$work/calls"
    PATH=$work/bin:$PATH VITRE_TEST_ROOT=$work/top VITRE_TEST_SYSTEM=$sys VITRE_TEST_WORK=$work/run VITRE_TEST_EARLY=1 VITRE_TEST_KERNEL=6.1 sh "$tools" "$@" 2>&1
}
problems() { run check | sed -n 's/^problem\t\([^\t]*\).*/\1/p' | tr '\n' ' '; }
fresh() {
    rm -rf "$sys"
    mkdir -p "$sys/etc/systemd/system" "$sys/usr/lib/modules/6.1/kernel" "$sys/usr/lib/systemd/system" "$sys/usr/bin" "$sys/boot/loader/entries" "$sys/etc/mkinitcpio.d" "$sys/var/lib/pacman" "$sys/var/log" "$sys/var/cache/pacman/pkg"
    echo 'PRETTY_NAME="Made Up 1"' >"$sys/etc/os-release"
    printf '# a comment\nUUID=1111 / ext4 rw 0 1\nUUID=AB-CD\t/boot\tvfat rw 0 2\nUUID=9999 /far ntfs3 nofail 0 0\n' >"$sys/etc/fstab"
    for name in passwd group shadow; do echo root:x:0: | tee "$sys/etc/$name" >"$sys/etc/$name-"; done
    echo new >"$sys/usr/lib/modules/6.1/vmlinuz"
    echo linux >"$sys/usr/lib/modules/6.1/pkgbase"
    cp "$sys/usr/lib/modules/6.1/vmlinuz" "$sys/boot/vmlinuz-linux"
    echo image >"$sys/boot/initramfs-linux.img"
    : >"$sys/etc/mkinitcpio.d/linux.preset"
    printf 'title A\nlinux /vmlinuz-linux\ninitrd /initramfs-linux.img\noptions root=UUID=1111\n' >"$sys/boot/loader/entries/a.conf"
    ln -s "$work/bin/mkinitcpio" "$sys/usr/bin/mkinitcpio"
    : >"$sys/usr/lib/systemd/system/graphical.target"
    : >"$sys/usr/lib/systemd/system/multi-user.target"
    ln -s /usr/lib/systemd/system/graphical.target "$sys/etc/systemd/system/default.target"
}

fresh
is "a healthy one" "$(problems)" ""
is "its name" "$(run system)" "$(printf 'system\tMade Up 1\t/dev/one')"
before=$(cd "$sys" && find . -type f -exec cksum {} + | sort)
run check >/dev/null
is "looking changes nothing" "$(cd "$sys" && find . -type f -exec cksum {} + | sort)" "$before"

# /etc/fstab
printf 'UUID=2222 /data ext4 rw,relatime 0 2 # the large one\nnonsense\n/dev/sdz9 /other ext4 defaults\ntmpfs /tmp tmpfs\n//server/x /net cifs x\n' >>"$sys/etc/fstab"
is "fstab" "$(problems)" "fstab-optional-5 fstab-off-6 fstab-optional-7 "
run repair fstab-optional-5 fstab-off-6 fstab-optional-7 >/dev/null || is "repair of fstab" failed ""
is "fstab, repaired" "$(sed -n 5,9p "$sys/etc/fstab")" "$(printf 'UUID=2222 /data ext4 rw,relatime,nofail,x-systemd.device-timeout=5s 0 2 # the large one\n# nonsense\n/dev/sdz9 /other ext4 defaults,nofail,x-systemd.device-timeout=5s\ntmpfs /tmp tmpfs\n//server/x /net cifs x')"
is "the old one" "$(sed -n 6p "$sys/etc/fstab.before-repair")" nonsense
is "afterwards" "$(problems)" ""

# The disk itself
echo 4 >"$work/kind.damage"
is "damaged" "$(problems)" "fs "
is "only looked at" "$(grep -v -- -fn "$work/calls" | grep e2fsck || true)" ""
is "cannot be repaired" "$(run repair fs | grep -c ^failed)" 1
echo 1 >"$work/kind.damage"
is "repaired" "$(run repair fs | grep -c ^repaired)" 1
is "how" "$(grep e2fsck "$work/calls")" "e2fsck -fy /dev/one"
echo 0 >"$work/kind.damage"
echo "root=UUID=7777 rw" >"$work/top/proc/cmdline"
is "not found" "$(problems)" "no-disk "
echo "root=UUID=1111 rw" >"$work/top/proc/cmdline"

# Users, the kernel, services, an update
fresh
: >"$sys/etc/passwd"
rm "$sys/etc/shadow"
: >"$sys/boot/vmlinuz-linux"
ln -sfn /usr/lib/systemd/system/gone.target "$sys/etc/systemd/system/default.target"
ln -s /usr/lib/systemd/system/gone.service "$sys/etc/systemd/system/display-manager.service"
: >"$sys/var/lib/pacman/db.lck"
is "many" "$(problems)" "users-passwd users-shadow kernel boot-entries target login pacman-lock "
run repair users-passwd users-shadow kernel login pacman-lock >"$work/output" || is "repair of many" failed ""
is "each is told" "$(grep -c ^repaired "$work/output")" 5
is "users" "$(cat "$sys/etc/passwd") $(stat -c %a "$sys/etc/shadow")" "root:x:0: 600"
is "kernel" "$(cat "$sys/boot/vmlinuz-linux")" new
is "initramfs" "$(grep -c "mkinitcpio -P" "$work/calls")" 2
is "all is well" "$(problems)" ""
mv "$sys/usr/lib/modules/6.1" "$sys/usr/lib/modules/6.2"
is "another kernel" "$(problems)" "kernel "
is "unknown repairs" "$(run repair "x; touch $work/bad" | grep -c ^failed)" 1
[ ! -e "$work/bad" ] || is "commands" ran ""

# Going back before an update
fresh
cat >"$sys/var/log/pacman.log" <<'EOF'
[2026-12-01T10:00:00+0000] [ALPM] transaction started
[2026-12-01T10:00:01+0000] [ALPM] upgraded old (1-1 -> 2-1)
[2026-12-01T10:00:02+0000] [ALPM] transaction completed
[2026-12-02T10:00:00+0000] [ALPM] transaction started
[2026-12-02T10:00:01+0000] [ALPM] upgraded aaa (1:1.0-1 -> 1:1.1-1)
[2026-12-02T10:00:01+0000] [ALPM] upgraded linux (6.1-1 -> 6.2-1)
[2026-12-02T10:00:01+0000] [ALPM] installed more (1-1)
[2026-12-02T10:00:02+0000] [ALPM] transaction completed
[2026-12-03T10:00:00+0000] [PACMAN] Running 'pacman -Syu'
[2026-12-03T10:00:00+0000] [ALPM] transaction started
[2026-12-03T10:00:01+0000] [ALPM] upgraded aaa (1:1.1-1 -> 1:1.2-1)
[2026-12-03T10:00:01+0000] [ALPM] upgraded $(touch bad) (1-1 -> 1-2)
[2026-12-03T10:00:01+0000] [ALPM] removed gone (3-1)
[2026-12-03T10:00:02+0000] [ALPM] transaction completed
EOF
for file in aaa-1:1.0-1-x86_64 aaa-1:1.1-1-x86_64 linux-6.1-1-x86_64 gone-3-1-any; do echo x >"$sys/var/cache/pacman/pkg/$file.pkg.tar.zst"; done
echo x >"$sys/var/cache/pacman/pkg/aaa-1:1.0-1-x86_64.pkg.tar.zst.sig"
is "points" "$(run points)" "$(printf 'point\tupdate:1\t2026-12-03 10:00\tUpdate of 2 packages (aaa, gone)\tUpdate\npoint\tupdate:2\t2026-12-02 10:00\tUpdate of 2 packages (linux, aaa)\tUpdate')"
run restore update:2 >"$work/output" || is "restore" failed ""
is "packages" "$(grep pacman "$work/calls")" "pacman -U --noconfirm --nodeps --nodeps /var/cache/pacman/pkg/aaa-1:1.0-1-x86_64.pkg.tar.zst /var/cache/pacman/pkg/gone-3-1-any.pkg.tar.zst /var/cache/pacman/pkg/linux-6.1-1-x86_64.pkg.tar.zst"
for bad in update:3 update:9 update: "update:1;x" snapshot:/etc snapshot:../x snapshot:none other; do
    run restore "$bad" >/dev/null && is "restore $bad" worked "" || true
    is "$bad runs nothing" "$(grep -E "pacman|snapshot" "$work/calls" || true)" ""
done

# Snapshots, with a Btrfs that is only made of directories
echo btrfs >"$work/kind"
echo "root=UUID=1111 rootflags=subvol=/@ rw" >"$work/top/proc/cmdline"
cat >"$work/bin/btrfs" <<EOF
#!/bin/sh
echo "btrfs \$*" >>"$work/calls"
case "\$1 \$2" in
"subvolume snapshot") cp -a "\$3" "\$4" ;;
"subvolume list") echo "ID 300 gen 1 top level 5 path \${4##*/}/.snapshots" ;;
esac
EOF
top=$work/run/top
for place in @ @/.snapshots/7/snapshot timeshift-btrfs/snapshots/2026-12-20_08-30-01/@; do
    mkdir -p "$top/$place/usr" "$top/$place/etc"
    echo "$place" >"$top/$place/etc/which"
    printf 'UUID=1111 / btrfs rw,subvolid=256,subvol=/@ 0 0\nUUID=1111 /home btrfs subvolid=257,subvol=/@home 0 0\n' >"$top/$place/etc/fstab"
done
printf '<snapshot><num>7</num><date>2026-12-21 09:00:00</date><description>before pacman</description></snapshot>' >"$top/@/.snapshots/7/info.xml"
is "snapshots" "$(run points | grep snapshot:)" "$(printf 'point\tsnapshot:@/.snapshots/7/info.xml\t2026-12-21 09:00\tbefore pacman\tSnapshot\npoint\tsnapshot:timeshift-btrfs/snapshots/2026-12-20_08-30-01/@\t2026-12-20 08:30\tSnapshot of Timeshift\tSnapshot')"
run restore snapshot:@/.snapshots/7/info.xml >"$work/output" || is "going back" "$(cat "$work/output")" ""
is "it is the system now" "$(cat "$top/@/etc/which")" "@/.snapshots/7/snapshot"
is "the one from before" "$(cat "$top"/@.before-restore-*/etc/which)" "@"
is "its numbers" "$(cat "$top/@/etc/fstab")" "$(printf 'UUID=1111 / btrfs rw,subvol=/@ 0 0\nUUID=1111 /home btrfs subvolid=257,subvol=/@home 0 0')"
is "the snapshots stay" "$(ls "$top/@/.snapshots")" 7

[ $failures = 0 ] || {
    echo "$failures failures" >&2
    exit 1
}
