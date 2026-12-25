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
It is part of the package, but nothing changes until you turn it on. The setup wizard asks for it, and `sudo /usr/lib/Vitre32/SetUpLogin enable` does the same: it installs `greetd` if needed and remembers what was there before. `sudo /usr/lib/Vitre32/SetUpLogin disable` goes back. Fedora has it in `/usr/libexec/Vitre32`.

"Switch User" in Windows XP mode needs systemd, and works as soon as this login screen is turned on. It opens a second one on another console.

If your screen goes black for a few seconds while you log on, its refresh rate changes between the login screen, the text console and the desktop. The names and modes of your screens are in Display Properties; with `video=DP-3:1920x1080@200` among the options of the kernel, for example, the console uses the same one.

Your own pictures from the ISO are in your home directory, where the login screen can't see them. To give them to it, type your name and password there, click "Options >>" and then "Import from ISO...". The wizard also takes over your layout of screens and keyboard, but not your colors, as in Windows. It needs `sudo`. This does the same for the pictures:

```sh
sudo XDG_DATA_HOME=/usr/local/share /usr/lib/Vitre32/ImportWindows path/to/windows.iso
```
