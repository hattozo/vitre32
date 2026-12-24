# Vitre32
A Wayland desktop environment for Unix-like operating systems that replicates Windows 2000, XP, Vista and 7. It is a fork of Serene, which does the same for SerenityOS.

Vitre32 contains no files from Microsoft. Bring the ISO of a Windows version that you own, and `ImportWindows` takes the icons, cursors, sounds, fonts and wallpapers from it. All programs of the desktop are its own; none of Windows' programs are used.

At the first start, a wizard asks which version of Windows you want, finds your ISO and sets up the rest. It is in the Control Panel for later.

It is in development: Windows 2000 comes first. Without an ISO, the icons are those of ReactOS and the Tango project, which have licenses of their own (see `Licenses/ReactOSIcons`).

Programs in Wine follow the color scheme too, and get their old look back when the session ends. To turn that off, put `Restyle=false` under `[Wine]` in `~/.config/Vitre32/Settings.ini`.

## Is this made with AI?
Yes. Yes it is.
