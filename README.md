# Vitre32
A Wayland desktop environment for Unix-like operating systems that replicates Windows 2000, XP, Vista and 7.

At the first start, a wizard asks which version of Windows you want, finds your ISO and sets up the rest. It is in the Control Panel if you need it for later.

It is in development: Windows 2000 comes first. Without an ISO, the icons are those of ReactOS and the Tango project, which have licenses of their own (see `Licenses/ReactOSIcons`).

Programs in Wine follow the color scheme too, and get their old look back when the session ends. To turn that off, put `Restyle=false` under `[Wine]` in `~/.config/Vitre32/Settings.ini`.

Vitre32 contains no files from Microsoft.

## Installing
`Ports/` has scripts that build packages for Arch Linux, Debian and Fedora, and explains how to turn on the login screen. To try it without installing: `cmake -B Build -G Ninja && cmake --build Build && ./Run.sh`.

## Is this made with AI?
Yes. Yes it is.

## Why did ~~you~~ Claude make this?
Because all the other Windows projects for Linux either looked inaccurate or were really difficult to setup. This is supposed to be the best of all worlds. It should be easy to set up, contains everything required in your distro's packaging of choice, and it has a setup wizard for when you launch it for the first time.

As for why it's vibe-coded, I'm not investing years of my life into programming my Linux desktop to look like Windows. I have other things to do. I don't really care if this turns you away from the project. This project is for myself, and it is public if anyone also wants to use it or invest time into working on it.

## Should I daily-drive it?
Probably not. I won't offer support if you run into issues. You'll have to make PR's yourself, and it's likely that I'll forget to review and merge them.

## How did this start
I initially wanted to replicate SerenityOS userland as that OS looked nice but ended up going with Windows since I'm more used to it. LOL!

## Is it as easy to use as Windows?
It should be, but you're still going to have to learn the Unix-isms if you're coming from Windows. You're inherently using a Unix system, so get used to it.