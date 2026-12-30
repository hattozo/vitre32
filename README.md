# Vitre32
A Wayland desktop environment for Unix-like operating systems that replicates Windows 2000, XP, Vista and 7.

At the first start, a wizard asks which version of Windows you want, finds your ISO and sets up the rest. It is in the Control Panel if you need it for later.

Without an ISO, the icons are those of ReactOS and the Tango project, which have licenses of their own (see `Licenses/ReactOSIcons`). You also won't be able to use Windows XP, Vista, and 7 without an ISO, only 2000.

Programs in Wine follow the color scheme too, and get their old look back when the session ends. To turn that off, put `Restyle=false` under `[Wine]` in `~/.config/Vitre32/Settings.ini`.

Vitre32 contains no files from Microsoft.

## Setting it up
### Installing
#### From GitHub Actions (Recommended)
This method requires that you have a GitHub account in order to download the artifacts.

**1. Go to the Actions tab at the top of the GitHub page.** Find the latest workflow run, scroll down to find Artifacts, and download the appropriate one for the system you use.

**2. Extract it.** you'll then find a package file that is for your system of choice.

**3. Copy the file location.** And run the command for the appropriate system you have in the terminal.
- For Arch-based distributions: ``sudo pacman -U (package file path)``
- For Debian-based distributions: ``sudo apt install (package file path)``
- For Fedora-based distributions: ``sudo dnf install (package file path)``

#### For source code builders
**1. Build and install the package.** On the computer where you want it:

Arch Linux:
```sh
sudo pacman -S --needed base-devel git
git clone https://github.com/hattozo/vitre32.git && cd vitre32
Ports/Arch/Build.sh --syncdeps
sudo pacman -U "$(ls -t Ports/Out/*.pkg.tar.zst | head -n 1)"
```

Debian 14, sid or Ubuntu 26.10 (older ones have no wlroots 0.20):
```sh
sudo apt install git dpkg-dev
git clone https://github.com/hattozo/vitre32.git && cd vitre32
sudo apt build-dep ./Ports/Debian
Ports/Debian/Build.sh
sudo apt install ./Ports/Out/*.deb
```

Fedora 44 or newer:
```sh
sudo dnf install git rpm-build dnf-plugins-core
git clone https://github.com/hattozo/vitre32.git && cd vitre32
sudo dnf builddep Ports/RedHat/vitre32.spec
Ports/RedHat/Build.sh
sudo dnf install ./Ports/Out/*.rpm
```

A package that you have built once works on your other computers too, as long as they have the same system and are up to date: copy the file from `Ports/Out` and only do the last step.

Packages for Debian need Debian 14 (testing) or sid, whether you built them or took them from GitHub. Debian 13 can't install them: its Qt is too old and it has no wlroots 0.20.

### Running 
**2. Start it.** Either way works, and nothing else has to be enabled or copied:
- If your computer has a login screen, log out and choose **Vitre32** there. The choice is often in a corner or behind a gear.
- If it starts with a text console, log on there as yourself and type `vitre32`.

**3. Follow the wizard.** It opens at the first start and asks which version of Windows you want. Windows 2000 works without anything else. For its original artwork, and for Windows XP, Vista and 7, have the ISO on the disk or the DVD in the drive; the wizard looks for both. Reading that of Vista or 7 needs 6 GB of free space for a moment, and `ffmpeg` for the sounds of its games. Its games (Solitaire, FreeCell, Spider Solitaire, Hearts, Minesweeper, Mahjong Titans, Purble Place and Chess Titans) are the originals and run in Wine; without it you get simpler ones, except for the last two.

**4. The login screen, if you want it.** The wizard offers to replace the login screen of your computer with the one of Vitre32. You can do that later, too:
```sh
vitre32 login-screen on
```
It turns off the login screen that you had and makes the computer start with this one. It takes effect with the next start of the computer, and `vitre32 login-screen off` puts everything back. Vitre32 can only do this with systemd.

To log on without a password when the computer starts, choose "Log on automatically" in the Control Panel under User Accounts (Users and Passwords in Windows 2000), or type `vitre32 auto-logon on`. Hold Shift while the login screen comes up to log on as somebody else. After logging off, it asks for the password as usual. A password store such as KWallet can't open by itself then, as it needs your password.

**5. The boot screen, if you want that, too.** The wizard asks for it on the same page. It has the look of the version of your login screen, or shows the name of your system without an ISO:
```sh
vitre32 boot-screen on
```
This makes the initramfs anew, which takes a moment, and `vitre32 boot-screen off` removes it again. It looks like the version of the login screen; `vitre32 boot-screen on XP` (or `2000`, `Vista`, `7`) chooses another one, as does the page Boot Screen of the Control Panel. Until it begins, the kernel shows its messages, unless you hide them (`vitre32 kernel-messages show` brings them back):
```sh
vitre32 kernel-messages hide
```
This adds the option `quiet` to the settings of systemd-boot or GRUB, and leaves fallback entries alone. With another boot loader, add it there yourself. All of this is also in the wizard and in the Control Panel, under Boot Screen. If you ever want to see the text, add `vitre32.boot=0` there for one start.

If the computer can't start, Windows Recovery helps, with Startup Repair, System Restore, a memory test and a command prompt:

```sh
vitre32 recovery on
```

It opens by itself instead of the emergency console. To see it at any time, press F8 while the boot screen begins. Startup Repair looks for damaged disks, disks in `/etc/fstab` that are gone, a kernel that doesn't fit, a missing initramfs, a wrong boot configuration and more, and changes nothing before you have seen the list and agreed. System Restore goes back to a snapshot (Btrfs with Snapper or Timeshift) or, on Arch Linux, to before an update, as long as pacman's cache still has the older packages. The setup wizard offers all of this, too.

### Drives that are always there
Right-click a drive in Computer and choose **Mount at startup...**, or "Change..." under "Change Drive Letter and Paths" in Disk Management. The drive is then in the same folder after each start of the computer. This adds a line to `/etc/fstab`; the file from before stays as `/etc/fstab.before-vitre32`. If the drive isn't connected, the computer starts without it.

### Backups
**Backup and Restore** in the Control Panel (Backup in Windows 2000 and XP) saves your files to another drive or a folder, now or on a schedule, and only what has changed since the last time. It can also save the whole system as a **system image**. If a disk breaks, open Windows Recovery, connect the drive with the image and choose System Image Recovery: it puts everything back, also on an empty disk that is large enough. This replaces what is on that disk, and it asks before it does.

If the computer can't start at all, Windows Recovery also runs from a USB drive: "Create a system repair disc" makes one, which erases that drive. System images can't be made yet of systems on encrypted disks, LVM or RAID.

### Other languages
The desktop speaks the language of the ISO that you import. If you import one in another language later, you can choose between them and English in **Region and Language** (Regional Options in Windows 2000 and XP), from the next time that you log on. The texts of one ISO are used for all versions of Windows. What Windows never said has to be translated by somebody: so far, that is done for Japanese (`Base/Res/Languages/ja.txt`), and the rest stays in English.

### After an update of Qt
Two small parts of Vitre32 only fit the version of Qt that they were built with. On Arch Linux they are built again with each update of Qt, if there is a C++ compiler (`sudo pacman -S --needed base-devel`). Otherwise, Vitre32 notices it when you log on and offers to do that, which takes a few seconds. You can also do it yourself, for example from a text console:

```sh
sudo vitre32 rebuild-qt
```

### If something goes wrong
- **The login screen doesn't work:** press Ctrl+Alt+F2, log on there, type `vitre32 login-screen off` and restart.
- **The computer hangs at the boot screen:** after 90 seconds it shows the text console, which says why. `vitre32.boot=0` at the kernel leaves the boot screen out.
- **The desktop doesn't start:** the reason is at the end of `~/.local/state/Vitre32/Session.log`. For the login screen, it is in `journalctl -b -t vitre32-login -u vitre32-logon`.
- **It stopped working after an update of the system:** Qt was probably updated. Build the package again (`git pull`, then step 1).

To try it without installing: `cmake -B Build -G Ninja && cmake --build Build && ./Run.sh`. What this needs is in the list of commands in `CLAUDE.md`. `Ports/README.md` has more about the packages.

## Is this made with AI?
If you couldn't tell with Claude being in the contributors list: Yes. Yes it is.

## Why did ~~you~~ Claude make this?
Because all the other Windows projects for Linux either looked inaccurate or were really difficult to setup. Then you have the projects that mod Windows itself and are really accurate but are insecure and break after a single update. This is supposed to be the best of both worlds. It should be easy to set up, contains everything required in your distro's packaging of choice, and it has a setup wizard for when you launch it for the first time.

As for why it's vibe-coded, I'm not investing years of my life into programming my Linux desktop to look like Windows. I have other things to do. I don't really care if this turns you away from the project. This project is for myself, and it is public if anyone also wants to use it or invest time into working on it.

## How accurate is this?
It's pretty accurate, almost 1:1. There are still some missing programs and control panel applets here and there, but for the most part, you wouldn't even be able to tell that you're on Linux unless if you were navigating the file structure or something.

## Is it as easy to use as Windows?
It should be, but you're still going to have to learn the Unix-isms if you're coming from Windows. You're inherently using a Unix system, so get used to it.

## Should I daily-drive it?
Probably not. I won't offer support if you run into issues. You'll have to make PR's yourself, and it's likely that I'll forget to review and merge them.