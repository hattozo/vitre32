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
It is part of the package, but nothing changes until you turn it on. Install `greetd`, look at `/usr/share/Vitre32/greetd.toml`, and copy it to `/etc/greetd/config.toml`.

Your own pictures from the ISO are in your home directory, where the login screen can't see them. This puts them where all users can:

```sh
sudo XDG_DATA_HOME=/usr/local/share /usr/lib/Vitre32/ImportWindows path/to/windows.iso
```
