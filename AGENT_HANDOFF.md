# Serene Desktop Environment — Engineering Handoff Report

This document summarizes the approved architecture, constraints, local environment findings, and implementation roadmap for **Serene** so another agent can immediately begin implementation with full context.

---

## 1. Project Overview & Approved Requirements

- **Name:** Serene
- **License:** BSD 2-Clause (all original source code; dynamically linked against LGPLv3 Qt 6 and MIT `wlroots`/Wayland/`libseat`).
- **Visual & Functional Goal:** A **SerenityOS-inspired** Wayland desktop environment written in **C++20** and **Qt 6** that closely replicates SerenityOS's classic late-1990s look, feel, and built-in desktop applications.
- **Coding Style & File Naming:** Primarily **PascalCase** for directories, file names, classes, and headers (matching SerenityOS conventions, e.g., `Libraries/LibSereneTheme/Theme.h`, `Services/WindowServer/`, `Applications/FileManager/`).
- **OS Portability:** First-class support for both **Linux** and **BSD-based operating systems** (FreeBSD, OpenBSD, NetBSD):
  - Zero `systemd` dependencies (`seatd`/`libseat` for session/VT access).
  - Portable event loops (`wl_event_loop`, `QSocketNotifier`, `QFileSystemWatcher` instead of Linux-only `epoll`/`inotify`).
  - Portable POSIX PTY wrapper (`<pty.h>` on Linux, `<libutil.h>` on FreeBSD, `<util.h>` on OpenBSD/NetBSD).
  - Platform HAL for system metrics (`/proc` on Linux; `sysctl` on FreeBSD/OpenBSD/NetBSD).
  - Clean standard C++20 compiling under both **Clang** (default on BSDs) and **GCC**.
- **Compositor Backend (Approved):** **`wlroots`** wrapped in clean C++20 RAII classes (`Services/WindowServer`).
- **Qt 6 Strategy (Approved):** System-wide **Qt 6 Widgets + custom `QStyle` (`QProxyStyle`) + `QPlatformTheme` (`QT_QPA_PLATFORMTHEME=serene`)** so both Serene native apps and third-party Qt 6 apps automatically look like SerenityOS and hot-reload themes live.
- **Extensions (Luau — Deferred):** Design clean C++20 capability-scoped extension interfaces (`Libraries/LibSereneExt`) now; defer embedding the Luau VM to Phase 2.
- **v0.1 Target Scope:** Full v0.1 Desktop Suite — Compositor (`WindowServer`), Session launcher, Taskbar, Desktop wallpaper/icons, FileManager, Terminal, SystemSettings, and live ThemeEditor.

---

## 2. Verified Workspace & Host Environment

- **Repository Path:** `/home/hattozo/Documents/serene` (fresh git repository on `master`, no commits yet).
- **Host OS:** Arch Linux (rolling).
- **Build Tools:** `cmake`, `ninja`, `g++`, `clang++`, `pkg-config`, `wayland-scanner`.
- **Installed Libraries (verified via `pkg-config`):**
  - `wlroots-0.20` (`-I/usr/include/wlroots-0.20 -I/usr/include/pixman-1 -I/usr/include/libdrm -lwlroots-0.20`)
  - `Qt 6.12.1`: `Qt6Core`, `Qt6Gui`, `Qt6Widgets`, `Qt6DBus`, `Qt6Svg`, `Qt6Test`, `Qt6WaylandClient` (private headers present under `/usr/include/qt6/QtWaylandClient/6.12.1/QtWaylandClient/private/`)
  - `wayland-server` 1.26.0, `wayland-client` 1.26.0, `wayland-protocols` 1.50 (`/usr/share/wayland-protocols`)
  - `cairo`, `pixman-1`, `freetype2`, `xkbcommon`, `libseat`, `libdrm`, `libinput`, `dbus-1`, `xcb-*`
- **`wlroots-0.20` API Notes:**
  - `wlr_backend_autocreate(struct wl_event_loop *loop, struct wlr_session **session_ptr)`
  - `wlr_renderer_autocreate(struct wlr_backend *backend)`
  - `wlr_allocator_autocreate(struct wlr_backend *backend, struct wlr_renderer *renderer)`
  - Includes built-in headers for `wlr_scene.h`, `wlr_xdg_shell.h`, `wlr_layer_shell_v1.h`, `wlr_xdg_decoration_v1.h`, `wlr_foreign_toplevel_management_v1.h`, `wlr_output_management_v1.h`, `wlr_data_device.h`, `wlr_xdg_toplevel_icon_v1.h`.
  - Protocol XMLs installed in `/usr/share/wayland-protocols` include `stable/xdg-shell/xdg-shell.xml` and `unstable/xdg-decoration/xdg-decoration-unstable-v1.xml`. Vendor `wlr-layer-shell-unstable-v1.xml` and `wlr-foreign-toplevel-management-unstable-v1.xml` under `Protocols/ThirdParty/`.

---

## 3. PascalCase Monorepo Layout

```text
serene/
├── CMakeLists.txt
├── LICENSE                                  # BSD 2-Clause
├── CMake/
│   ├── SerenePlatform.cmake                 # Linux/FreeBSD/OpenBSD/NetBSD probes (PTY, SysInfo, Audio)
│   └── SereneWayland.cmake                  # wayland-scanner & qtwaylandscanner helpers
├── Protocols/
│   ├── SereneShellV1.xml                    # Workspaces, live theme reload, window metadata
│   └── ThirdParty/                          # wlr-layer-shell-unstable-v1.xml, wlr-foreign-toplevel-management-unstable-v1.xml
├── Base/
│   └── Res/
│       ├── Themes/
│       │   ├── Default.ini                  # SerenityOS Classic (#d4d0c8 concrete gray, #0a246a->#a6caf0 gradient, #008080 teal)
│       │   ├── Redmond98.ini
│       │   └── DarkSerene.ini
│       ├── Icons/Serene/                    # 16x16 & 32x32 crisp pixel-art icons + index.theme
│       ├── Wallpapers/
│       └── Fonts/
├── Libraries/
│   ├── LibSereneCore/                       # ConfigFile (INI), XdgPaths, PortablePty, SysInfo (Linux/BSD HAL), Log
│   ├── LibSereneTheme/                      # Theme, ColorRole, Metrics, BevelPainter (pure C++ ARGB32 + Qt adapter)
│   ├── LibSereneIPC/                        # Local Unix socket IPC + live theme broadcast client/server
│   ├── LibSereneWayland/                    # Minimal BSD-2-Clause Qt6 QWaylandShellIntegrationPlugin for wlr-layer-shell + foreign-toplevel
│   └── LibSereneExt/                        # Capability-scoped C++20 extension interfaces (Luau-ready)
├── Plugins/
│   ├── SereneStyle/                         # Qt6 QStylePlugin (SereneStyle : QProxyStyle)
│   └── SerenePlatformTheme/                 # Qt6 QPlatformThemePlugin (QT_QPA_PLATFORMTHEME=serene)
├── Services/
│   ├── WindowServer/                        # wlroots-0.20 C++20 compositor + SerenityOS SSD engine + workspaces
│   ├── SessionManager/                      # Portable session bootstrapper (dbus-run-session, env, supervisor)
│   ├── Taskbar/                             # Bottom panel (SystemMenu, QuickLaunch, TaskList, Workspaces, CPU/Mem graph, Tray, Clock)
│   └── Desktop/                             # LayerBackground wallpaper + draggable ~/Desktop icon grid
├── Applications/
│   ├── FileManager/                         # SerenityOS-style file browser (Places/Tree, Icon/List/Columns, toolbar, properties)
│   ├── Terminal/                            # Portable POSIX PTY + VT100/xterm-256/truecolor state machine + Qt6 grid renderer
│   ├── SystemSettings/                      # Icon-grid Control Panel hub (Appearance, Wallpaper, Display, Input, Workspaces, About)
│   └── ThemeEditor/                         # Live mock-window & widget preview + Colors/Metrics/Flags editor + Apply live reload
└── Tests/
    ├── Core/                                # ConfigFile INI, PortablePty, SysInfo tests
    ├── Theme/                               # Theme loader & BevelPainter pixel-exact PNG tests
    ├── Terminal/                            # VT100/ANSI parser unit tests
    └── WindowServer/                        # Headless wlroots (WLR_BACKENDS=headless) protocol & SSD tests
```

---

## 4. Key Architectural Specifications

### 4.1 Theme Format & Shared Rendering (`Libraries/LibSereneTheme`)
- `Base/Res/Themes/Default.ini` mirrors SerenityOS's `[Meta]`, `[Flags]`, `[Metrics]`, and `[Colors]` sections (`DesktopBackground=#008080`, `Window=#d4d0c8`, `ActiveWindowBorder1=#0a246a`, `ActiveWindowBorder2=#a6caf0`, `ActiveWindowTitle=#ffffff`, `InactiveWindowBorder1=#808080`, `InactiveWindowBorder2=#c0c0c0`, `ThreedHighlight=#ffffff`, `ThreedShadow1=#808080`, `ThreedShadow2=#404040`, `Base=#ffffff`, `Selection=#0a246a`, `Tooltip=#ffffe1`, etc.).
- `LibSereneTheme` has **zero Qt dependency** in its core library so `WindowServer` and Qt plugins share the exact same `Theme` model and `BevelPainter` pixel geometry (`DrawRaisedBevel`, `DrawSunkenBevel`, `DrawHorizontalGradient`, `DrawPixelGlyph` for crisp 1px Minimize/Maximize/Restore/Close icons).
- **Live Theme Reload:** Saving/applying a theme in `ThemeEditor` notifies `WindowServer` / `LibSereneIPC`, which re-renders all compositor SSD titlebar buffers and broadcasts a reload signal to every running Qt app via `SerenePlatformTheme` (`QSocketNotifier`) and shell component.

### 4.2 Qt 6 Plugins (`Plugins/SereneStyle`, `Plugins/SerenePlatformTheme`)
- **`SereneStyle` (`QStylePlugin`):** Classic 2px raised/sunken 3D bevels, `(+1, +1)` pressed button shift, 1px dotted focus rects, chunky 16px square scrollbar arrows with checkerboard tracks, flat-until-hover toolbar buttons, classic menus with `MenuStripe`, crisp sharp tabs/groupboxes/progress bars/tooltips.
- **`SerenePlatformTheme` (`QPlatformThemePlugin`):** Loaded via `QT_QPA_PLATFORMTHEME=serene`. Sets default style `"serene"`, constructs `QPalette` from `Theme`, sets crisp font hinting and `"Serene"` icon theme, and subscribes to live theme reloads.

### 4.3 Wayland Compositor (`Services/WindowServer`)
- Built on `wlroots-0.20` using RAII C++20 wrappers (`WlListener`, `SceneNode`, `Output`, `Toplevel`, `LayerSurface`, `Seat`).
- Enforces `ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE` via `wlr_xdg_decoration_manager_v1`.
- Renders SerenityOS 3D beveled frames & gradient titlebars into ARGB32 `wlr_buffer`s attached to each window's `wlr_scene_tree`, with hit-testing for move, 8-way resize, double-click maximize, right-click window menu, and `[ _ ][ □ ][ X ]` buttons.
- Implements `zwlr_layer_shell_v1` (respecting exclusive zones), `zwlr_foreign_toplevel_management_v1` (driving Taskbar window list), `wlr_output_management_v1` (for `SystemSettings`), `wl_data_device` + primary selection, `zwp_text_input_v3`, optional `XWayland`, and `SereneShellV1` (workspaces + live theme sync).
- Supports nested development mode (`WLR_BACKENDS=wayland` or `x11`) and automated headless testing (`WLR_BACKENDS=headless`).

### 4.4 Desktop Shell (`Services/`)
- **`SessionManager`:** Bootstraps D-Bus if needed (`dbus-run-session`), sets `QT_QPA_PLATFORM=wayland`, `QT_QPA_PLATFORMTHEME=serene`, `XDG_CURRENT_DESKTOP=Serene`, starts `WindowServer`, waits for `WAYLAND_DISPLAY`, and supervises `Desktop` and `Taskbar`.
- **`Taskbar`:** Anchored bottom via `LibSereneWayland` (`LayerTop`, `ExclusiveZone = TaskbarHeight`). Houses: System Menu ("Serene" button reading XDG `.desktop` categories), Quick Launch strip, Window List (`zwlr_foreign_toplevel_management_v1`), Workspace Picker grid (`SereneShellV1`), and a sunken tray containing a SerenityOS-style scrolling CPU/RAM mini-graph applet, modular Volume applet, StatusNotifierItem tray, and Clock with calendar popup.
- **`Desktop`:** Anchored `LayerBackground` (`ExclusiveZone = -1`). Renders wallpaper modes (`Centered`, `Tiled`, `Stretched`, `Fill`) plus a snap-to-grid icon view of `~/Desktop` with rubber-band selection, drag-and-drop, and right-click context menu.

### 4.5 Native v0.1 Applications (`Applications/`)
Each application closely replicates the corresponding SerenityOS app's classic layout (menu bar + classic icon toolbar + sunken main view + beveled status bar):
1. **`FileManager`**: Places + directory tree sidebar, switchable Icon/List/Columns views, editable path bar, Back/Forward/Up/Home/New Folder toolbar, Properties dialog, `Open in Terminal`, XDG MIME launching.
2. **`Terminal`**: Portable `PortablePty` + decoupled C++20 VT100/xterm-256/truecolor state machine + crisp monospace `QWidget` renderer with scrollback, selection/clipboard, tabs, font/color/opacity settings.
3. **`SystemSettings`**: SerenityOS-style icon-grid Control Panel opening Appearance/Theme, Wallpaper, Display/Outputs, Input/Keybindings, Workspaces, and About Serene dialogs.
4. **`ThemeEditor`**: Live interactive preview of mock Active/Inactive windows (rendered with `BevelPainter`) and Qt widgets alongside categorized Colors/Metrics/Flags tabs, Open/Save `.ini`, and live Apply broadcast.

### 4.6 Extension Boundary (`Libraries/LibSereneExt`)
- Define `Capability` bitflags, `ExtensionManifest`, `ICompositorApi`, and `IAppletProvider`.
- Built-in Taskbar applets and compositor rules use these interfaces directly so adding a sandboxed Luau VM in Phase 2 requires zero core refactoring.

---

## 5. Execution Milestones & Verification Checklist

1. **Milestone 1 — Foundation, Theme & Qt Style:**
   - Create `LICENSE` (BSD 2-Clause), top-level `CMakeLists.txt`, `CMake/SerenePlatform.cmake`, `CMake/SereneWayland.cmake`, `Base/Res/Themes/Default.ini`.
   - Implement `LibSereneCore`, `LibSereneTheme`, `LibSereneExt`, `Plugins/SereneStyle`, `Plugins/SerenePlatformTheme`.
   - Verify: `cmake -B Build -G Ninja && cmake --build Build && ctest --test-dir Build --output-on-failure`; test any Qt6 app with `QT_QPA_PLATFORMTHEME=serene`.
2. **Milestone 2 — Wayland Compositor & SSD (`Services/WindowServer`):**
   - Author `Protocols/SereneShellV1.xml` and vendor `wlr-layer-shell-unstable-v1.xml` & `wlr-foreign-toplevel-management-unstable-v1.xml`.
   - Implement `LibSereneIPC` and `Services/WindowServer` against `wlroots-0.20` with full SerenityOS SSD titlebars, workspaces, layer-shell, and foreign-toplevel.
   - Verify: Headless CTest suite (`WLR_BACKENDS=headless`) + nested launch inside host Wayland/X11 session.
3. **Milestone 3 — Desktop Shell (`Services/SessionManager`, `Taskbar`, `Desktop`):**
   - Implement `LibSereneWayland` (custom BSD-2-Clause `QWaylandShellIntegrationPlugin` for `wlr-layer-shell` + foreign-toplevel client).
   - Implement `SessionManager`, `Taskbar`, and `Desktop`.
   - Verify: Launch `./Build/Services/SessionManager/SessionManager --nested` and confirm bottom panel, Start Menu, window list buttons, workspace switcher, and desktop icons work end-to-end.
4. **Milestone 4 — SerenityOS-Faithful Core App Suite:**
   - Implement `Terminal`, `FileManager`, `SystemSettings`, and `ThemeEditor`.
   - Verify: VT100 unit tests + manual end-to-end test inside nested session including live theme editing from `ThemeEditor` updating titlebars, Taskbar, Desktop, and open apps simultaneously.
5. **Milestone 5 — BSD Portability Hardening & Docs:**
   - Audit Clang/BSD build guards (`SysInfo` BSD backends, `PortablePty`, `seatd` docs), write `BUILDING_BSD.md`, ensure full CTest suite passes cleanly.
