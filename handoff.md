# Serene handoff

Serene is a Wayland desktop that looks and works like SerenityOS, written in
C++20 with Qt 6 and wlroots. This file is for continuing on another Arch Linux
PC: what to do first, what is left, and what is known to be untested. How the
code is organized is in `CLAUDE.md`.

State as of 2026-12-23: it runs as a real desktop from a text console, and all
seven test programs passed on the old PC (a ThinkPad with Intel HD 3000).

## 1. On the old PC: commit and push

**GitHub does not have most of the project yet.** Only the first two commits'
worth of work is committed: the theme, the Qt style and the base libraries. The
compositor, taskbar, desktop, session manager, fonts, icons and their tests are
still uncommitted.

```sh
cd ~/Documents/serene
rm a.out                 # an empty stray file
git add -A
git status               # Services/, Protocols/, Tools/, Run.sh and so on must be listed
git commit
git push -u origin master
```

The remote is `https://github.com/hattozo/serene.git`. Build directories are
ignored by git.

## 2. On the new PC: install and build

```sh
sudo pacman -Syu --needed base-devel git cmake ninja \
    qt6-base wlroots0.20 wayland wayland-protocols libxkbcommon libinput \
    libdrm pango fontconfig libxcb xcb-util-wm \
    xorg-xwayland seatd dbus adwaita-icon-theme

git clone https://github.com/hattozo/serene.git ~/Documents/serene
cd ~/Documents/serene
cmake -B Build -G Ninja
cmake --build Build
ctest --test-dir Build --output-on-failure
```

- The list was made from the packages that own the files the build uses, but a
  build on a fresh system has **not been tried**. If CMake misses something, add
  its package here.
- wlroots must be 0.20.x. Its API changes with every minor version.
- Optional: `qt6-svg` for SVG icons and wallpapers, `clang` for the sanitizer
  build described in `CLAUDE.md`.
- A terminal, a file manager and a browser have to be installed separately. The
  quick launch buttons use the first one found of each.

## 3. Run it

```sh
./Run.sh
```

In X11 or Wayland this opens a window, which is the safer first try. For the
whole screen, switch to a console with Ctrl+Alt+F3, log in and run the same
command. Quit with Exit... in the start menu or Ctrl+Alt+Backspace.

Messages go to `~/.local/state/Serene/Session.log`, and those of the session
before that to `Session.log.old`.

Settings do not move over with git. They are in `~/.config/Serene/Settings.ini`,
which is optional:

| Section | Keys |
|---|---|
| `[Theme]` | `Name` (a file in `Themes/`, such as `Default`, `Redmond98`, `DarkSerene`) |
| `[Fonts]` | `Family`, `Size`, `FixedFamily`, `FixedSize`, `Antialias` |
| `[Appearance]` | `Shadows` |
| `[Desktop]` | `Wallpaper`, `WallpaperMode` (`Fill`, `Stretched`, `Centered`, `Tiled`) |
| `[Taskbar]` | `QuickLaunch` (comma-separated .desktop ids), `ClockFormat` |
| `[Keyboard]` | `Layout`, `Variant`, `Options` |
| `[Workspaces]` | `Count` |

The theme, fonts, shadows and wallpaper change while running. The others need a
new session.

## 4. Check these first

- [ ] **Switching consoles and back.** This used to lose the taskbar. The cause
      was reproduced and fixed with a simulated screen, but the fix has not been
      confirmed on a real console.
- [ ] **Graphics driver.** Only Intel graphics has been used. Others, NVIDIA in
      particular, are untested.
- [ ] **Several monitors**, and scaled (HiDPI) ones. Neither has been tested. The
      taskbar and the desktop icons are only on the primary screen by design so far.
- [ ] **Restart and Shut down** in the Exit dialog. Only Log out is known to work.

## 5. What is left

In the order suggested so far, starting with what daily use needs most.

### Next
- [ ] **Screen lock.** There is none: anyone at the computer can use the session.
      Needs `ext-session-lock-v1` in WindowServer and a lock program using PAM,
      plus locking when idle and before suspend.
- [ ] **Volume control** in the taskbar, with the keyboard's volume keys. It must
      not depend on one sound system (PipeWire on Linux, OSS or sndio on BSD).
- [ ] **Tray icons** (StatusNotifierItem over D-Bus).

### Serene's own programs (milestone 4)
None of them exists yet; the start menu offers the installed programs instead.
- [ ] **Terminal**: `PortablePty` in LibSereneCore is done and tested. Needed: the
      VT100/xterm-256/truecolor state machine with unit tests, a grid widget,
      scrollback, selection, tabs and settings.
- [ ] **FileManager**: places and tree sidebar, icon, list and column views, path
      bar, properties, opening files by type.
- [ ] **SystemSettings**: appearance, fonts, wallpaper, display, input, workspaces.
      Until then, settings are edited by hand.
- [ ] **ThemeEditor**: preview with `BevelPainter`, live apply. The theme classes
      can already load and save.

### WindowServer
- [ ] Programs' own icons in titlebars (`xdg-toplevel-icon-v1`, or from the
      .desktop file). All windows show the same generic one.
- [ ] Input methods (`text-input-v3`, `input-method-v2`), needed for Chinese,
      Japanese and Korean.
- [ ] Touchscreens and tablets are ignored.
- [ ] Pointer constraints and relative motion, which many games need.
- [ ] Notifications have no daemon yet.
- [ ] Applying display settings over `wlr-output-management` is written but
      untested, and nothing uses it yet.

### Desktop and taskbar
- [ ] Icons cannot be dragged to a place of their own, and files cannot be dropped.
- [ ] A panel on every monitor.
- [ ] The taskbar shows the windows of all workspaces. `serene_shell_v1` does not
      say which workspace a window is on.

### Look
- [ ] GTK programs keep their own look, font and icons. They need a GTK theme, and
      Katica installed where all programs find it.

### BSD support and release (milestone 5)
- [ ] The FreeBSD, OpenBSD and NetBSD parts (`SysInfo*.cpp`, the PTY headers) have
      never been compiled. WindowServer also includes `<linux/input-event-codes.h>`.
- [ ] `BUILDING_BSD.md`.
- [ ] Installing to the system. `cmake --install` worked early on, before the
      services existed, and has not been tried since. It also installs an entry for
      login screens.
- [ ] Extensions in Luau. Only the C++ interfaces exist (LibSereneExt).

## 6. Decisions already made

- **Keep Qt; do not port SerenityOS's LibGUI.** Its programs are tied to its own
  window server, and its Linux build leaves the widgets out. Artwork, themes,
  geometry and self-contained logic are reused instead, with their copyright notices.
- **No LibSereneIPC**, although the original plan had it. Programs watch the
  settings and theme files, and `serene_shell_v1` covers the rest.
- **Current SerenityOS source wins** where it differs from old screenshots.
- No systemd dependency, and nothing that only works on Linux without an
  alternative.

The original plan is still in git: `git show 27c328d:AGENT_HANDOFF.md`. Its
milestones 1 and 2 are done, apart from the gaps above, and 3 is mostly done.

## 7. Continuing with Claude Code

Conversations stay on the old PC. On the new one, run `claude` in the repository
and say: *Read handoff.md and continue with section 5.*
