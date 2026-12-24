# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

Serene is a Wayland desktop environment that replicates SerenityOS's look and userland on Unix-like systems (C++20, Qt 6, wlroots 0.20). `handoff.md` lists what is done, untested and left to do.

## Commands

```sh
cmake -B Build -G Ninja && cmake --build Build      # programs go to Build/Bin, Qt plugins to Build/QtPlugins
ctest --test-dir Build -j4 --output-on-failure      # everything; needs no screen
ctest --test-dir Build -R TestTaskbar --output-on-failure   # one test program
ctest --test-dir Build -R TestXwayland --repeat until-fail:20   # look for races
./Run.sh                                            # the desktop: a window under X11/Wayland, full screen on a console
```

The Qt-free test programs always run all their `TEST()` cases. `TestStyle` is a Qt Test and takes a case name, but needs the environment that `Tests/CMakeLists.txt` sets.

Sanitizers (plugins and system libraries leak by design, hence no leak check):

```sh
cmake -B BuildSan -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=all"
cmake --build BuildSan && ASAN_OPTIONS=detect_leaks=0 ctest --test-dir BuildSan --output-on-failure
```

To see something without a screen, run any command as the session of a headless compositor. `Build/Bin/Screenshot file.ppm [x y]...` clicks at the points, then captures:

```sh
SERENE_RES_DIR=$PWD/Base/Res QT_PLUGIN_PATH=$PWD/Build/QtPlugins \
    Tests/WindowServer/RunHeadless.sh $PWD/Build/Bin/WindowServer COMMAND...
```

`SERENE_TEST_SERVER_OPTIONS=--debug` makes the compositor log more there. `build/` is VSCodium's own build directory, separate from `Build/`.

**You may be running inside Serene.** Check for a live `WindowServer` before stopping processes, and never kill Serene's programs by name: that ends the user's desktop and this session.

## Architecture

**Process structure.** `SessionManager` sets up the environment and message bus, then becomes `WindowServer -- SessionManager --components`. The compositor starts that command once Xwayland is ready and exits when it does. The second SessionManager keeps `Desktop` and `Taskbar` running. They find each other by being in the same directory.

**One painter for everything.** `LibSereneTheme` has no Qt dependency. `BevelPainter` draws on an abstract `Canvas`; the compositor implements it with raw pixels (`PixelCanvas`) and Qt code with `QtCanvas`. Geometry shared by titlebars and widgets belongs there. Themes use SerenityOS's key names, so its theme files load unchanged. `Default.ini` is compiled in as the fallback and must define every role.

**Live reload has no IPC.** Each process watches the settings and theme files: Qt processes through `ThemeWatcher`, WindowServer by polling once a second. `serene_shell_v1` (`Protocols/SereneShellV1.xml`) carries workspaces, an immediate reload, logging out and the Super key. `LibSereneQtTheme` is a shared library because the style and platform theme plugins must share one `ThemeWatcher`.

**WindowServer.** `Server` owns everything. `Toplevel` holds the window behaviour; `XdgToplevel` and the class in `Xwayland.cpp` connect it to the two kinds of clients. A window's position and size are those of its content; `Frame` and `Shadow` lie around that at negative coordinates. Input finds its target through scene nodes, whose `data` must only ever point to a `SceneOwner`. `wlr_surface::data` is the scene tree that popups attach to.

**Qt shell programs.** `LibSereneWayland` turns a `QWidget` into a layer surface and wraps the window list (`ShellClient`). `LayerKeeper` recreates the widget when its screen goes away, which happens on console switches; use it for every panel-like window. `LibSereneShell` starts programs and finds their icons.

## Pitfalls

- wlroots headers are only included through `Services/WindowServer/Wlr.h`, which renames what C++ rejects (`static` in array parameters, `class`, `namespace`, `delete`). Anything they include from elsewhere must be included before that.
- wlroots destroys scene nodes together with their surface. Holding one longer needs a destroy listener, as in `SurfaceNode`.
- X11 sizes that Xwayland reports lag behind requests. `Xwayland.cpp` remembers what it last asked for, and works around windows that wlroots 0.20.2 misses. Repeat `TestXwayland` in parallel after touching it.
- Private Qt API is confined to `LayerShell.cpp` and `SerenePlatformTheme.cpp`, and ties the build to the exact Qt version.
- Do not create an empty `QFont` in the platform theme: Qt then settles on its default font before the theme can provide one.
- Qt may log to the journal; set `QT_FORCE_STDERR_LOGGING=1` to see its messages.
- Katica and Csilla are bitmap fonts converted by `Tools/ConvertSerenityFont.py`. They are only sharp at 10pt and its multiples at 96 DPI. `Tools/ImportSerenityIcons.sh` regenerates the icon theme from a SerenityOS source tree.

## Conventions

- PascalCase for files, directories, types and functions, except where overriding Qt's; `m_` for members and `s_` for statics.
- No systemd dependency, and Linux, FreeBSD, OpenBSD and NetBSD are all targets. Platform differences go into `CMake/SerenePlatform.cmake` and per-platform files such as `SysInfoLinux.cpp`.
- The project is BSD 2-Clause. Code derived from SerenityOS keeps its copyright notices in the file; its license is in `Licenses/SerenityOS.txt`.
- When matching SerenityOS, read its current source for exact measurements instead of estimating from screenshots.
