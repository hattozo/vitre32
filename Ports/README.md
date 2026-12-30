# Packages
Each script here builds a package for its system from the current checkout.

| System | Build | Result |
|---|---|---|
| Arch Linux | `Ports/Arch/Build.sh` | `Ports/Out/*.pkg.tar.zst` |
| Debian 14, sid, Ubuntu 26.10 | `Ports/Debian/Build.sh` | `Ports/Out/*.deb` |
| Fedora 44 and newer | `Ports/RedHat/Build.sh` | `Ports/Out/*.rpm` |

Only what is committed gets into a package. Older versions of these systems have no wlroots 0.20.

Vitre32 uses parts of Qt that change with every version, so it has to be built again after Qt was updated.

`.github/workflows/Packages.yml` runs the same scripts on GitHub, and the tests on Arch Linux. `BSD.yml` tries FreeBSD, and only when it is started by hand.

## The login screen
It is part of the package, but nothing changes until you turn it on. The setup wizard asks for it, and `vitre32 login-screen on` does the same and remembers what was there before. `vitre32 login-screen off` goes back, and `vitre32 login-screen status` tells which one is in use.

It is a program of its own, `LogonManager` (`vitre32-logon.service`), which checks passwords with PAM. If the login screen can't be shown, a text console takes its place. The boot screen (`vitre32 boot-screen on`) works with mkinitcpio, dracut and initramfs-tools, but was only tried with the first. The same holds for Windows Recovery (`vitre32 recovery on`).

"Switch User" works as soon as this login screen is turned on. It opens a second one on another console.

Between the login screen and the desktop, a small service (`vitre32-keep-screen`) keeps the text console off the screen, as some screens go black for seconds when they show it. The consoles on Ctrl+Alt+F2 to F7 work as usual.

The wallet of KDE and the keyring of GNOME open with your password, if it is also theirs. For the wallet, that needs the package `kwallet-pam` (`libpam-kwallet5` on Debian, `pam-kwallet` on Fedora). That is part of `/etc/pam.d/vitre32-logon`, which `vitre32 login-screen on` writes. To change that file yourself, remove its first line, or updates write it anew.

Your own pictures from the ISO are in your home directory, where the login screen can't see them. To give them to it, type your name and password there, click "Options >>" and then "Import from ISO...". The wizard also takes over your layout of screens and keyboard, but not your colors, as in Windows. It needs `sudo`. This does the same for the pictures:

```sh
sudo XDG_DATA_HOME=/usr/local/share /usr/lib/Vitre32/ImportWindows path/to/windows.iso
```
