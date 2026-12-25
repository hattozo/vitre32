# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

Vitre32 is a Wayland desktop environment that replicates Windows 2000, XP, Vista and 7 on Unix-like systems (C++20, Qt 6, wlroots 0.20). Windows 2000, XP and the Package Manager are done; Vista and 7 follow.

**Names.** Code says `Vitre` (namespace, `LibVitre...`, `VITRE_...`). What is installed or stored says `Vitre32` (`~/.config/Vitre32`, `org.vitre32.*`, the icon theme), to not clash with the older project `vitre`.

**No file from Microsoft may enter the repository.** Artwork comes from the user's ISO at run time. Check `git ls-files` before committing.

## Commands

Needed on Arch Linux: `base-devel git cmake ninja qt6-base wlroots0.20 wayland wayland-protocols libxkbcommon libinput libdrm pango fontconfig libxcb xcb-util-wm xorg-xwayland libglvnd seatd dbus adwaita-icon-theme pam libpng 7zip`. Optional parts are left out without `pipewire wireplumber xdg-desktop-portal` (screen sharing, global hotkeys), `qt6-multimedia` (the players), `qt6-svg`, and `python-gobject gst-plugin-pipewire` (tests of the portal). wlroots must be 0.20.x.

```sh
cmake -B Build -G Ninja && cmake --build Build      # programs go to Build/Bin, Qt plugins to Build/QtPlugins
ctest --test-dir Build -j4 --output-on-failure      # everything; needs no screen
ctest --test-dir Build -R TestTaskbar --output-on-failure   # one test program
ctest --test-dir Build -R TestXwayland --repeat until-fail:20   # look for races
VITRE_TEST_RENDERER=gles2 ctest --test-dir Build -R TestWindowServer   # on the graphics card
./Run.sh                                            # the desktop: a window under X11/Wayland, full screen on a console
```

GitHub runs the tests in a container without a language, a system bus or systemd, where "/" is on no disk: `bwrap` with `--clearenv` and a `--tmpfs /` shows what fails there.

A test that exits with 77 is skipped, for example without a graphics card (`...Gpu`) or `gdbus`: look for that before trusting a pass.

The Qt-free test programs always run all their `TEST()` cases. `TestStyle` is a Qt Test and takes a case name, but needs the environment that `Tests/CMakeLists.txt` sets.

Sanitizers (plugins and system libraries leak by design, hence no leak check):

```sh
cmake -B BuildSan -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=all"
cmake --build BuildSan && ASAN_OPTIONS=detect_leaks=0 ctest --test-dir BuildSan --output-on-failure
```

To see something without a screen, run any command as the session of a headless compositor, usually a script that starts programs, waits and takes a picture. `Build/Bin/Screenshot file.ppm [x y]...` clicks at the points, then captures (the points are those of a screen of 1280x720, whatever its size); it can also hover, right-click, press keys hold Alt+Tab, and record an effect in several frames (options at the top of `Tests/WindowServer/Screenshot.cpp`).

```sh
VITRE_RES_DIR=$PWD/Base/Res QT_PLUGIN_PATH=$PWD/Build/QtPlugins XDG_DATA_DIRS=$PWD/Build/Share:/usr/share \
    QT_QPA_PLATFORM=wayland QT_QPA_PLATFORMTHEME=vitre32 \
    Tests/WindowServer/RunHeadless.sh $PWD/Build/Bin/WindowServer COMMAND...
```

`Ports/` has the packages for Arch Linux, Debian and Fedora, each with a `Build.sh`.

For the desktop and taskbar too, let the script start `SessionManager --components` with `VITRE_NESTED=1`, which leaves out `Notifications` and `Portal`. The settings and runtime directories are private there, but the message bus is the user's: put `dbus-run-session --` before the command, or test programs answer for the real desktop.

`VITRE_TEST_SERVER_OPTIONS=--debug` makes the compositor log more. `build/` is VSCodium's own build directory, separate from `Build/`.

A real session has a scheme from its first moment on, and a script that writes the settings after the start does not show what goes wrong there.

**You may be running inside Vitre32.** Check for a live `WindowServer` before stopping processes, and never kill Vitre32's programs by name: that ends the user's desktop and this session.

## Architecture

**Process structure.** `SessionManager` sets up the environment and message bus, then becomes `WindowServer -- SessionManager --components`. The compositor starts that command once Xwayland is ready and exits when it does. The second SessionManager keeps `Desktop`, `Taskbar`, `LockScreen`, `Notifications` and `Portal` running. They find each other by being in the same directory.

**One painter for everything.** `LibVitreTheme` has no Qt dependency. `StylePainter` draws on an abstract `Canvas`; the compositor implements it with raw pixels (`PixelCanvas`) and Qt code with `QtCanvas`. Whatever depends on the visual style belongs there, as XP's and later styles will be drawn from bitmaps. A `Theme` is a color scheme of Windows, with its names for colors, sizes and fonts. `Base/Res/Schemes/Windows Standard.ini` is compiled in as the fallback and must define everything.

**Only with an ISO.** By the user's wish, XP, Vista and 7 need the import of their ISO (`XdgPaths::FindImport`), and without it `XdgPaths::Edition()` says 2000, whatever is set, which has free icons. Setup and `NextSession` follow that. A made-up import in a test needs a `Manifest.ini`.

**Windows XP.** `[Shell] Edition=XP` chooses the version; whatever differs asks for `XdgPaths::Edition()` or for a skin, and must leave Windows 2000 as it is, to the pixel (compare pictures of both builds). `ImportVisualStyle` turns any `.msstyles` of XP into `Styles/<name>-<color>/` (pictures and `Style.ini`, with Windows' names for the parts) and a scheme for each color and size, whose `[Style] Skin` names it. `Theme::GetSkin()` is null for classic schemes; otherwise `Skin` draws the parts for `StylePainter`, the style plugin and the shell. Only XP has: `StartPanel` (two columns; `Usage` counts in `Usage.ini` which programs are used most), `TaskPane`, `TileView` and the categories of the Control Panel in Explorer, `TurnOffWindow` (behind it, a picture of the screen fades to gray: `CoverScreen::Background::Fade`), `ThemesTab` and `StyleTab` in Display Properties (themes are in `Themes/`), and the Welcome screen (`LibVitreShell/Welcome.h`), which the lock screen and the login screen share. `[Shell] WelcomeScreen=false` brings back the classic windows of both; User Accounts sets it, and tells the login screen with `ImportWindows --share-settings` as root. Large letters are drawn with `SoftText`. Wine gets the original `.msstyles` (`StyleValues`), in which the importer writes the sizes of the system's fonts in pixels (`SetPixelSizes`): Wine applies them itself when some programs start, and takes points for pixels. The question box has no sound in XP, unlike in 2000. The box of Alt+Tab has none of the visual style. The shadows of menus and tooltips are exact (`ShadowImages::OfXp`), and the notifications have the balloons of XP, whose tail points to the icon in the tray that they are about (`TrayWidget::PlaceOf`).

**Windows Vista.** Its ISO can be read, and windows with their animations, controls, Alt+Tab, the desktop, the taskbar, the start menu, the Sidebar, Explorer and the Control Panel have its look, the login screen, but not yet the programs. `IsReady` decides what Setup offers. `./Run.sh --try Vista` shows it in a window. Ask `XdgPaths::IsSince("Vista")` for what 7 has, too. Everything is in `sources/install.wim`, which is unpacked for a moment (6 GB of space), and the registry (`ReadHive`) replaces `HIVEDEF.INF`. `[Places]` in `Vista.ini` says in which directory files are. Its visual style is binary (`BinaryStyle`): `StyleNames.ini` has the names for its numbers, and `Style.ini` then says `[format] version=2`, for which `Skin` follows `inherits` from class to class. It gives two schemes, `Windows Aero` (`[Style] Glass=true`, `GlassColor`) and `Windows Vista Basic`. What the DWM draws is in one picture, `diskstream` of `dwmwindow`, with an `atlasrect` for each part; the Start button is `startmiddle::button`; `transitiondurations` are the times for fading between states. The orb is `Bitmaps/Orb1.png` to `Orb5.png`. The style of 7 can be read, too, but nobody has compared it yet.

**Frames of Vista.** `GlassFrame` (in `LibVitreTheme`) has all measures, taken from the real one, which it matches to 1 or 2 of 255 (`~/Documents/winvista/Captures/Frames` has it on black, white and gray). `Frame` puts a `Glass` below everything of the window, then the shadow, the outline and the light of the buttons, which lies between that and the buttons. The reflections are one picture for the whole screen that moves by 11.5 % of what the window is away from its middle; the shader draws them. Without a graphics card, or with `Windows Vista Basic`, the skin draws opaque frames. `ButtonTip` has the tooltips of the buttons, only since Vista. Titles on glass have no colored edges as with ClearType, as a picture has only one transparency for all three colors. `VistaControls` in the style plugin has the menus and sliders, and `Fader`, which moves controls slowly from one state to the next (`transitiondurations`). Letters are smoothed as with ClearType by default (`FontSettings::subpixels`), with the filter of FreeType that came closest to a picture of the original. Qt only does so in ordinary widgets, not in pictures or a `QRasterWindow`. `Tests/Data` has a plain glass of our own for the tests.

**Motion of Vista.** `Perspective.cpp` (without wlroots) says where the corners of a window are at each moment as it opens, closes, is minimized and so on, from the real one filmed frame by frame in slow motion (`~/Documents/winvista/Captures/Animations`; there, Shift slows it down with `AnimationsShiftKey`). Maximizing and back have none, by the user's wish. A window that closes or is minimized stays above the one that becomes active (`ToFront`). Many programs give up their decoration right before they close, so `XdgToplevel` only takes the frame away with the next commit. `WindowMotions` runs it: a `Picture` in `SceneRenderer` is a texture with a part of the scene, live or frozen, and a `PictureNode` shows it anywhere, also tilted. The window itself is hidden from drawing meanwhile (`SetHidden`), but not for wlroots, programs and the pointer. As wlroots then takes what lies below for covered, `PictureNode` reports its own damage. Glass in a picture is not blurred, as in the original. With glass, Alt+Tab is `Flip`, and Super+Tab is `Flip3D`; both and the classic `WindowSwitcher` are a `Switcher`. Everything that belongs to a window must be below its `Tree()`, or it stays behind. `VITRE_TEST_SLOW_MOTION=20` shows all of it that much slower.

**The shell of Vista.** `HasVistaLook` and `HasGlassLook` (`Services/Taskbar/Look.h`) tell which taskbar it is. All measures are from the real one (`~/Documents/winvista/Captures/Shell`, on black, white and stripes). `set_glass` in the protocol puts glass below a part of a panel or popup, and `show_thumbnail` a live picture of a window above it; `SurfaceEffects` does both, with the next commit of the surface. The programs paint everything else themselves, also frames and shadows (`GlassPopup`, `GlassFrame::DrawPane`), and `SetShadowMargins` says how much of a popup is only shadow. The Start button is higher than the taskbar (`OrbOverhang`), so use `TopOfTaskbar` for what opens above. The desktop has a second wallpaper below the first, as the first ends at the taskbar. `OrbMenu` is the start menu; its programs come from the menus of `StartMenu`. Buttons are only grouped if they would be narrower than 120 pixels. They, Quick Launch and the Start button change their look at once, as filmed, unlike all other buttons. All pictures of a style of Vista are premultiplied, except the large one of the DWM (`Skin::Read`).

**Explorer of Vista.** `MainWindowVista.cpp` puts it together, if the style has what it needs (`HasVistaExplorer`): `VistaBars` (address, search field, commands, details), `VistaViews` (icons of all sizes, the tree) and `SearchResults`. With `set_glass` for an ordinary window, the glass of the title goes on into the content (`Toplevel::ExtendGlass`), and the compositor draws no title there; `NavigationBar` draws the same border with `GlassFrame::DrawBorder(..., Height)`, so the two must agree. Measures come from `Captures/Shell` and from the `UIFILE` resources of `shell32.dll` and `shellstyle.dll`, which say colors and margins in plain text. `ControlPages` is the whole Control Panel: home, categories, Personalization, System, Network and Sharing Center, whose address is `control:/` with the name of the page. Programs for it go into the table in `Applets()`; those of others are found by their .desktop files.

**Copying in Vista.** `FileOperation` shows `TransferDialog` and `ConflictDialog` instead of the older windows (`VistaDialogs`, which the desktop uses, too). `VITRE_TEST_SLOW_COPY=60` waits that many milliseconds after each megabyte, to have time to look. `FileTransfer::Answer::KeepBoth` finds a free name.

**Logging on in Vista.** `LogonView` (in `LibVitreShell`) is the whole screen: the users, the password, the list of Ctrl+Alt+Del, changing the password, messages and the turning ring. `VistaWindow` (the login screen), `VistaWidget` (a locked screen) and `CoverScreen::Background::Logon` (Ctrl+Alt+Del and the end of a session) fill it. Sizes, pictures and fonts come from the resource `UIFILE` 11000 in `authui.dll`, and it was compared with the real one at 800x600 (`~/Documents/winvista/Captures/Logon`). By the user's wish there is no classic window in Vista: `WelcomeScreen` only counts in XP. What Windows doesn't have (the desktop to log on to, another user, the import) is in the menu of the round button at the lower left. `OrbWindow` shows the pearl once after the computer started, which `Login.ini` remembers by the kernel's id of that start. That file is in `/var/lib/Vitre32/Login`, which `SetUpLogin` makes, as the user of greetd has no home on Arch Linux. A locked screen is only on the main screen, and the others are black (`SessionLocker`, whose `create` may return null).

**The curtain.** By the user's wish every screen of Vista fades into the next one. Windows dims the gamma for that, which virtual machines can't do, so their captures show hard cuts; `Curtain` in the compositor is black over everything instead. A session begins dark until desktop and taskbar, or any window, are there. Programs use `CloseCurtain(context, then)` and `OpenCurtain()` (`set_curtain` in the protocol); unlocking opens it by itself, and so does time, but not at the end of a session, whose last picture is black for the next one. The times are estimates, both in `Curtain.h`. By the user's wish the screen of Ctrl+Alt+Del comes and goes without it, and so does the lock, while unlocking has it and plays the sound of the logon. At the end of a session there is nothing but the wallpaper until the sound is over, and only then does it turn dark (`SessionEnd::TurnDark`). `TestCurtain` and `TestLockVista` have a made-up import in `Tests/Data/Imported`.

**Volume of Vista.** `VolumeSlider` in `LibVitreShell` is the slider of the tray and of the mixer, measured in the virtual machine (with a silent sound card). `LevelMeter` listens to the sound server and shows in green how loud it is; the gray part is what the volume takes away. The icon above it does nothing, as in SP2 (its link came with 7), and the pages of the Control Panel change at once there, too.

**Sidebar.** SessionManager keeps `Sidebar` running in Vista only. Each gadget is a class of its own (`Gadget::Kinds`), of which only the pictures come from the ISO (`[GadgetClock]` and so on in `Vista.ini`, whose files must have different names, as 7-Zip puts them all in one directory). What the user chose is in `Sidebar.ini`. Feeds are untrusted (`ParseFeed`), and nothing is asked for before the user has typed an address.

**Changing the version.** By the user's wish nothing changes in a session that is running: the wizard only notes the version in `[NextSession]`, and SessionManager makes it the current one before anything else starts (`NextSession`).

**Hardware.** `HardwareWatcher` (in `LibVitreShell`) hears from the kernel what is plugged in or taken out. `HardwareApplet` in the tray plays the sounds for that, which only XP has, and removes drives through udisks. `NetworkApplet` shows the connection, and `WirelessWindow` joins wireless networks with `nmcli`; it hides the icon of nm-applet, which is still needed for passwords. `DeviceManager` reads `/sys` (`DevicesLinux.cpp`), with the names from hwdata, and turns USB and PCI devices off as root until the next start, but never what the computer needs. `TestDevices` has a made-up `/sys`.

**First start.** SessionManager runs `Setup`, the wizard that chooses the version and imports the ISO, before anything else until `[Setup] Done=true`. `VITRE_SKIP_SETUP` leaves it out, and `RunHeadless.sh` sets that and `VITRE_NO_SOUNDS`.

**Sounds.** `LibVitreCore/Sound.h` plays the sound of an event, under Windows' names for them (`SystemHand`). A scheme in `SoundSchemes/` maps events to files in `Sounds/`; the importer makes them from `HIVEDEF.INF` and `MMOPT.INF`. In Vista, the login screen plays that of the start (`SystemStart`) with the pearl, and the session that of the logon. The sound server of the login screen can't know where the loudspeakers are (it took the headphones of the user's microphone), so the taskbar notes the output of each user in `/var/lib/Vitre32/Sound` (`StartSound`), and the login screen plays it there with `aplay`. `VITRE_START_SOUND` is another directory for tests. The compositor, the style plugin (message boxes), Explorer (`Navigating`) and SessionManager play them. Logging out waits for the end of the sound (`Server::LogOut`).

**Artwork.** `ImportWindows ISO` (`LibVitreImport`) writes to `~/.local/share/Vitre32/Windows/<edition>/`, which `XdgPaths::ResourceDirs()` lists first. `Base/Res/Import/<edition>.ini` says which resource of which file becomes what. ISOs are untrusted: all parsing goes through `Bytes`, which checks every read. Only one import is used, the user's before the one for all users (`ResourceDirs`). Without an import, `Base/Res/Icons/Vitre32` has icons of ReactOS and Tango under licenses of their own (`Licenses/ReactOSIcons`), made by `Tools/ImportReactOSIcons.py`. Raise `FormatVersion` in `Importer.cpp` when an import gives more than before: `ImportWindows --update` then repeats it at the next start. The imported icon theme is called `Vitre32-<edition>` and inherits it; two themes of one name would not work, as Qt then prefers the last.

**Fonts.** `UseOwnFontConfiguration()` writes a fontconfig file for the session, on top of the system's and the user's: it adds the fonts of the ISO, turns off smoothing for a query without a name, from which Wine takes its default, and turns off the smoothing and slight hinting that desktops like KDE set for all fonts. Without an ISO, `Base/Res/Fonts` has Wine's Tahoma (`Licenses/WineFonts`). Microsoft Sans Serif has no bold letters, so the importer makes them from `sserife.fon` (`BitmapFont`) as Windows would. The Command Prompt has the raster font of Windows' console (`vgaoem.fon`, called "Terminal"). Windows does not kern.

**Popups.** The compositor fades or scrolls in the menus of all programs (`PopupEffects`). As in Windows, they disappear at once, and only the item that was chosen fades out: `VitreStyle` tells its place with `SetPopupChoice()`, so menus of programs without that style just disappear. Dropdowns always slide open and the volume window has no effect, which programs ask for with `SetPopupEffect()`.

**Wine.** `Services/WineStyle` writes the color scheme, the icons and the sounds to the registry of Wine with `regedit`, and restores the values from before when the session ends. The icons are taken from the original programs that an import keeps in `Wine/`, by type of file and only in `HKEY_LOCAL_MACHINE`, where Wine looks. The icons of message boxes and toolbars are inside of Wine's libraries: `OwnWine` makes a directory that looks like the installed Wine, with links and three patched copies (`ResourcePatcher`), whose scripts come first in `$PATH`. They start the installed Wine if it was updated since. Wine's message boxes make no sound, so the compositor recognizes those icons in new windows (`MessageSounds`). It does nothing in a nested session unless `[Wine] Restyle=true`. The start menu reads the shortcuts of all prefixes itself (`WinePrograms`), as what Wine exports for other desktops gets lost. Never test on the user's `~/.wine`: set `WINEPREFIX` and `HOME`. Never use a copy of the user's registry either: it lists the real files in `~/.local/share/applications/wine`, which Wine deletes if it doesn't find their programs in the copy.

**Live reload has no IPC.** Each process watches the settings and theme files: Qt processes through `ThemeWatcher`, WindowServer by polling once a second. `vitre_shell_v1` (`Protocols/VitreShellV1.xml`) carries workspaces, an immediate reload, locking, monitors, always on top, global hotkeys, arranging windows, dialogs without an icon, windows above the start button (`PlaceInCorner`), logging out, and the Super, volume and screenshot keys. Super with R, E or F goes to the taskbar (`ShortcutPressed`). `ShortcutPressed` also tells of Ctrl+Alt+Del. A new request needs the version in `ShellProtocol.cpp` and in both places where `ShellClient.cpp` binds it. `LibVitreQtTheme` is a shared library because the style and platform theme plugins must share one `ThemeWatcher`.

**WindowServer.** `Server` owns everything. `Toplevel` holds the window behaviour; `XdgToplevel` and the class in `Xwayland.cpp` connect it to the two kinds of clients. A window's position and size are those of its content; `Frame` and `Shadow` lie around that at negative coordinates. Windows get a frame unless they ask for none (`IsDecorated`). Input finds its target through scene nodes, whose `data` must only ever point to a `SceneOwner`. `wlr_surface::data` is the scene tree that popups attach to.

**Glass.** For the glass of Vista and 7, `SceneRenderer` goes through the scene of wlroots itself, but only while there is a `GlassNode` to be seen on that screen; otherwise, and so always in 2000 and XP, wlroots does it (`wlr_scene_output_commit`). wlroots still draws the single pictures, in one pass, and `Backdrop` draws the glass in the middle of it with shaders of its own: it copies what is there, blurs it at half the size and adds a tint. That only works as the GLES2 renderer draws at once, and `Backdrop` must put back what wlroots has set. More than one pass would be slow, as wlroots waits for the graphics card after each with NVIDIA. `Glass` can also have reflections (`SetStripes`). Glass needs all that shines into it anew (`Backdrop::Reach`), hence the larger damage. It needs a graphics card (`CanDrawGlass`). `VITRE_TEST_SCENE_RENDERER=check` draws everything that way, compares each picture with a complete one and aborts if one is wrong: use it with any test after touching this. `VITRE_TEST_GLASS=1` puts a ring of glass around each window. Private fields of wlroots (`WLR_PRIVATE`) are used there, so read it again for a new version.

**Settings** are all in `~/.config/Vitre32/Settings.ini`. Most take effect while running; `[ScreenLock]`, `[Environment]` and `ShowVolumePercent` need a new session. Add new keys here:

| Section | Keys |
|---|---|
| `[Shell]` | `Edition` (`2000`, `XP`; later `Vista`, `7`), `WelcomeScreen` (of XP) |
| `[NextSession]` | `Edition`, `Scheme`, for when the user logs on again |
| `[Setup]` | `Done`; `IgnoredParts` (software that the user doesn't want to hear about) |
| `[Environment]` | variables that SessionManager sets |
| `[Sounds]` | `Scheme` (a file in `SoundSchemes/`), `Volume` (0 to 100) |
| `[Theme]` | `Scheme` (a file in `Schemes/`), `ColorScheme` (of the Terminal), `Name` (of a theme of XP) |
| `[Wine]` | `Restyle`, `OwnIcons`, `Prefixes` (separated by colons) |
| `[Fonts]` | `Family`, `Size`, `TitleFamily`, `TitleSize`, `FixedFamily`, `FixedSize`, `Antialias` |
| `[Appearance]` | `WindowShadows`, `MenuShadows`, `TooltipShadows` (`Shadows` for all), `IconLabelShadows`, `AnimateWindows`, `MenuEffect` (`Fade`, `Scroll`, `None`), `CursorShadow`, `Tooltips`, `ShowGeometry` (`OnMoveAndResize`, `OnMoveOnly`, `OnResizeOnly`, `Never`) |
| `[Desktop]` | `Wallpaper`, `WallpaperMode` (`Fill`, `Stretched`, `Centered`, `Tiled`), `Color` |
| `[Display]` | `Main` (the main screen, such as `DP-2`) |
| `[Monitor DP-2]` | `Mode` (`1920x1080@200000`, in mHz), `Scale`, `Position` (`0,0`) |
| `[Terminal]` | see `Applications/Terminal/TerminalSettings.h` |
| `[Taskbar]` | `QuickLaunch` (.desktop ids), `ClockFormat`, `ShowVolumePercent`, `StartText`, `StartIcon`, `AlwaysOnTop`, `AutoHide`, `ShowClock`, `ShowQuickLaunch`, `ShowVolume`, `ShowNetwork` (by default not in 2000), `ShowPower` (the plug, also while the battery is not in use), `Graphs` (of CPU and memory), `Group`, `Thumbnails` (Vista) |
| `[StartMenu]` | `Pinned` (.desktop ids, Vista), `SmallIcons`, `ShowFavorites`, `ShowLogOff`, `ExpandControlPanel`, `ExpandDocuments`, `Hidden` (.desktop ids) |
| `[Sidebar]` | `Show`, `AlwaysOnTop` (Vista) |
| `[Run]`, `[Favorites]` | `Command1`, `Place1` and so on |
| `[Calculator]` | `Scientific` |
| `[Mouse]` | `LeftHanded`, `DoubleClickTime` (milliseconds), `Speed` (-5 to 5), `Acceleration`, `Pointers` (an Xcursor theme; none for Windows' own) |
| `[ScreenSaver]` | `Name` (kept for later: there are no screen savers yet) |
| `[ScreenLock]` | `Minutes` (0 for never), `BeforeSleep` |
| `[Keyboard]` | `Layout`, `Variant`, `Options` (of XKB, separated by commas), `RepeatDelay`, `CursorBlink` (milliseconds), `RepeatRate` (letters per second) |
| `[Accessibility]` | `StickyKeys`, `ToggleKeys`, `BounceTime` (milliseconds, 0 for off), `MouseKeys`, `MouseKeysSpeed` (1 to 10); `HighContrast`, `SchemeBefore` |
| `[Power]` | `ScreenOff`, `Suspend` (minutes, 0 for never), `ScreenOffBattery`, `SuspendBattery`; `Scheme`, `ShowDetails`; `PowerButton`, `SleepButton`, `LidClosed`, `CriticalAction` (`Nothing`, `Ask`, `StandBy`, `Hibernate`, `ShutDown`); `LowBattery`, `CriticalBattery` (percent); `Profile`, `ProfileBattery` (of power-profiles-daemon) |
| `[Notepad]`, `[Paint]` | `Width`, `Height`; `Font`, `WordWrap`, `StatusBar` (XP) |
| `[Workspaces]` | `Rows`, `Columns` |
| `[FileManager]` | `View` (0 to 2), `ShowDotfiles`, `ShowToolbar`, `ShowLocationBar`, `ShowStatusBar`, `ShowFolderPane`, `FullAddress`, `ClassicControlPanel` (XP, Vista); `VistaView` (0 to 6), `ShowDetailsPane`, `ShowPreviewPane`, `ShowMenuBar`, `ShowTree`, `ConfirmDelete` (Vista); `WebView`, `OwnWindow`, `SingleClick` (of Folder Options, the last also for the desktop) |
| `[MediaPlayer]` | `Volume`; `Visualization` (`Bars`, `Samples`, `AlbumCover`) |
| `[PackageManager]` | `Show` (`Programs`, `Explicit`, `Everything`) |
| `[SystemMonitor]` | `AlwaysOnTop`, `MinimizeOnUse`, `HideWhenMinimized`, `UpdateSpeed` (`High`, `Normal`, `Low`, `Paused`), `ApplicationsView` (0 to 2), `GraphPerProcessor`, `KernelTimes`, `Column1` and so on, `Tab`, `Tree` |

`FileDialog.ini`, `Games.ini`, `Desktop.ini` and `Sidebar.ini` beside it are what the file dialog, the games, the desktop (where its icons are, in cells of a grid) and the gadgets remember, which must not make every program read the settings again. `Shortcuts.ini` holds the global hotkeys that the user allowed. The log of a session is `~/.local/state/Vitre32/Session.log`.

**Screens.** `Monitors` chooses the main screen and applies `[Display]` and `[Monitor NAME]`. The order in which drivers report screens means nothing, and Qt's primary screen is only the first of them: use `MainScreen`. Pass the screen in `LayerOptions` too, as Qt may believe that a window is on another.

**Explorer.** `FileManager` also shows My Computer (`computer:/`), the Recycle Bin (`trash:/`, a `TrashView`) and the Control Panel (`control:/`), which lists programs of the category `Settings` except those of other desktops and package managers (`DesktopEntry::IsInControlPanel`). `InfoPanel` can also have buttons and links. Tabs, which Windows 2000 had not, are the user's wish: all share the views of the window (`MainWindow::Tab` is what differs), and with only one the window must look as if there were none. In Vista they have more space (`vitreRoomy`). `ArchiveOperation` unpacks and makes archives beside the target and then renames, so nothing half done or replaced is ever seen. `DiscImage` mounts ISOs with udisks: root makes the device, on behalf of the user, who can then eject it. The dialogs there are programs of their own, whose measures are those of Windows 2000. So are those of the menu and the toolbars (`BandLines`, `BarButton`, `AddressBar`), which match it pixel by pixel. Setting the time goes through `org.freedesktop.timedate1`.

**Programs and scripts in Explorer.** `Launcher::RunProgram` gives `.exe`, `.msi` and `.bat` files to Wine, and runs scripts and Unix programs, those without windows in a terminal. A script needs no ending if it starts with `#!`. "Run" comes before "Open" in the menus, which shows the file in a program instead. What is not marked as executable needs the user's yes. `LibVitreImport` reads PE and ELF files (`ProgramDetails`), also for their icons and the Details page of `PropertiesDialog`.

**Missing software.** `MissingParts` (in `LibVitreShell`) knows the optional parts, how to see whether they are there and their packages on each system. `MissingParts::Require("wine")` offers to install one in a terminal. SessionManager runs the program `MissingParts` for those that nothing else would ask for. `VITRE_TEST_MISSING=wine,portal` pretends.

**File dialog.** `FileDialog` serves all programs: Qt's through the platform theme (`FileDialogHelper`), others through the portal (`FileChooser`). By the user's wish it is as convenient as that of Vista and 7, and not a copy of the one in 2000.

**Control Panel.** Its smaller programs are in one, `Applets`, whose argument says which.

**One window.** Programs that a session needs only once start with `OnlyOne` (in `LibVitreWayland`), which brings the first one to the front instead.

**Package Manager.** By the user's wish it has a practical layout of its own, with the controls of Windows 2000, and everything has to fit on 640x480 with the taskbar. `Backend.cpp` has a class for each package manager, which only knows commands and how to read their output (`TestPackageManager`). `ChangeDialog` shows what a change would do before it asks for the password. pacman's database is never refreshed on its own, as that leads to partial upgrades. `Repositories.cpp` edits the files that say where packages come from: it only computes the new text, `RepositoryDialog` shows it and writes it as root. What the user types must never be able to become a second line there. Removing a package also removes what only it needed, unless "Keep dependencies" is on (`RemoveOnly`). Package files come from the File dialog or are dropped on the window (`InstallFiles`).

**Commands as root.** `RootCommand` (in `LibVitreShell`) gives sudo the password and runs a command that neither ends with the program nor with the session; `RootDialog` asks for it. Nothing in the session answers polkit, so what other services refuse goes that way, too (`TimeService`). Never try it with the real sudo and a wrong password.

**Files that belong to root.** By the user's wish nothing in Explorer is gray because of permissions: it asks for the password when it comes to that, each time. `RootFiles` (in `LibVitreShell`) starts the program of the same name as root, which does one thing after another and ends with it; `RootFiles::IsNeeded...` tells when. Only a folder that the user can't even read opens in an Explorer that runs as root (`--administrator`). It gets a copy of the settings and next to nothing of the environment, and sends the programs that it starts back to the user's Explorer, except Notepad and an empty Terminal. Tests pretend with a `sudo` that calls `unshare -r`.

**Games.** One program, `Games`, whose argument says which. The rules are in classes without a window (`TestGames`), and what the games remember is in `Games.ini`. Cards and tiles come from the ISO (`Cards.cpp`, `Minesweeper.cpp`), and are drawn without one. Minesweeper matches Windows 2000 pixel by pixel, and FreeCell deals the same games for the same numbers.

**Default programs.** `Applets defaults` for the usual purposes, and File Types in Explorer's Folder Options for each ending. Both write `mimeapps.list` through `Launcher::SetDefault`.

**Setting it up.** `/usr/bin/vitre32` starts a session, turns the login screen `on` and `off` and imports an ISO; the README explains it for users, so keep the two together. `SetUpLogin` finds the user that greetd runs as, which has another name on Debian.

**Login screen.** `Login` runs in a WindowServer of its own (`vitre32-login`) and speaks with greetd, which does everything that needs root. Never write a replacement for that lightly: a mistake locks users out. By the user's wish it looks like Windows' defaults and follows nobody's colors. "Import from ISO..." in its options starts `Setup --login-screen` through greetd as the user who logs on, since the login screen can't read their files. That wizard runs `ImportWindows --share` with `sudo`, which copies the finished import and the layouts of screens and keyboard to `/usr/local/share/Vitre32`; ISOs are never read as root. The setup wizard can also turn the login screen on and off, with `SetUpLogin` as root, which puts everything back if a step fails. Try that script only in a sandbox with an `/etc` of its own.

**Switching users.** (`SwitchUser::LockAndLeave()` is the only right way to do that from a program: it locks first.) greetd has one console for its login screen and the session after it, so during a session there is no login screen anywhere. "Switch User" (since XP, in "Log Off" and on the locked Welcome screen) asks LockScreen over D-Bus (`LockService`), which locks first and then calls `SwitchUser::ShowLoginScreen()`. That connects to `vitre32-switch-user.socket`, and systemd starts a second greetd on a free console (`greetd-second.toml`), if `MaySwitchUser` finds that the request comes from whoever sits at the computer. The login screen goes back to a session that is still there instead of starting another, and a second one (`--second`) then ends. All of this was tried in a virtual machine made of the running system: 9p read-only with an overlay in memory and users of its own.

**Between two sessions.** The kernel would show the text console between the login screen and the session, in the mode that the screens prefer, and some stay black for seconds after each change. `KeepScreen` (`vitre32-keep-screen.service`, which greetd brings along) prevents that: it keeps the graphics cards open, takes the console away from the screen (`/sys/class/vtconsole`) unless one of the consoles 2 to 7 is in front, and outlasts the shutdown, so the last picture stays until the power is off. Connector names such as `DP-3` change from one start to the next on computers with two cards, so options of the kernel can't help. A compositor stops drawing as it ends (`Server::Ending`), so its last picture is also the first of the next one. A second login screen uses the consoles from 8 on.

**Ending a session.** `SessionEnd` in the taskbar closes all programs, asks if some stay, shows the Welcome screen with "Windows is shutting down..." or else nothing but the wallpaper, plays the sound, and only then does it (`set_ending` in the protocol). An empty battery doesn't wait for any of that.

**Wallets.** `SetUpLogin` adds pam_kwallet5 and pam_gnome_keyring to `/etc/pam.d/greetd`, also with each update of the package (`update`), so the password of the logon opens them. For KWallet, SessionManager has to run `pam_kwallet_init` before anything that could ask for it.

**Ctrl+Alt+Del and shutting down.** `CoverScreen` in the taskbar covers all screens and has windows of its own on a stack (`CoverWindow`): `ShutDownWindow`, and those of `SecurityWindow.cpp`. `PasswordChanger` answers the questions of `passwd`.  `Power` (in `LibVitreShell`) finds the command. The `loginctl` of systemd can't turn the computer off, unlike that of elogind, so `systemctl` does it there. Never try this without a sandbox that hides `/run`: it works.

**Task Manager.** `SystemMonitor` has the menus and measures of Windows 2000. By the user's wish, the Performance page says what people of today understand, the meters have plain text, and graphics cards have a page (`GpuReader`, which only asks once someone looks). It has to work when nothing else does: the compositor itself starts it for Ctrl+Shift+Esc, whatever can hang is read in the `Background`, `OnlyOne` replaces one that doesn't answer, and it comes back after a crash.

**Programs that hang.** The compositor pings them (`Toplevel::IsResponding`) when Task Manager asks, with `check_toplevel`. "End Task" (`EndTask.cpp`) closes a window and, if that has no effect, offers `kill_toplevel`.

**Batteries.** `Battery` (in `LibVitreShell`) asks UPower, which also knows UPSs, and otherwise the system. `VITRE_TEST_POWER_SUPPLY=directory` pretends one. The virtual machine shows the original behaviour with a made-up ACPI table (`-acpitable`).

**Power manager.** `PowerManager` in the taskbar does what PowerDevil does in KDE: the compositor passes on the power and sleep buttons, the lid and the brightness keys (`ShortcutPressed`), and logind leaves them to us through an inhibitor. It also warns of an empty battery and tells the compositor whether other times count (`set_power_source`). It never acts on a made-up battery or in a nested session.

**Console.** It is seen for a moment between two sessions, so `SessionManager` and `vitre32-login` clear it and print nothing there. The login screen's messages are in `journalctl -t vitre32-login`.

**Text cursor.** `TextCursor` inverts what is below the pointer, by reading the last image of the screen. It only does so for cursors that are nothing but black.

**Mouse.** The compositor applies `[Mouse]`: it swaps the buttons itself, for all devices, and libinput does speed and acceleration. Qt programs get the double-click time from the platform theme. Games lock the pointer or keep it in their window (`Input::UpdateConstraint`), which only works while their window has the keyboard. Xwayland needs a motion after the pointer entered a window, or it sends the next click elsewhere.

**Programs.** `LibVitreVT` is the terminal emulation, without Qt and with its own tests (`TestVT`). `LibVitreSettings` is the window of all settings programs. `LibVitreCapture` takes images for the portal and for `Shot`. `LibVitreMedia` is what `MediaPlayer` uses for files and playlists. `Launcher` finds the program for a file and asks with `OpenWithDialog`; the portal shows the same dialog to other programs (`AppChooser`). Programs that open a new type of file need a line in `vitre32-mimeapps.list`. `RunProgram.desktop` runs `.exe` files that others open with `xdg-open`, which can't read quotes in `Exec`. `vitre_add_desktop_entry` puts a program into the start menu, also when it runs from `Build/`.

**Locking.** `SessionLock` hides every layer but `Layer::Lock` and alone decides about the keyboard focus while locked. `LockScreen` draws the password window and asks `CheckPassword`, a separate process. If it dies, the screen stays locked and SessionManager starts another. Never test wrong passwords against real PAM: `pam_faillock` can lock the user's account.

**Screen sharing.** `Services/Portal` is a backend for xdg-desktop-portal, built only with PipeWire. The compositor sends an image only after a change and counts a cancelled one as sent, hence `Capture::StartOver()`. Run `TestPortal` several times at once after touching it. Image formats depend on the graphics driver (NVIDIA offers only three bytes per pixel), so use `SharedImage` and the `...Gpu` tests. Images stay on the graphics card (`GraphicsMemory`) if the other program can take them there: with two cards, some programs only work that way.

**Global hotkeys.** The portal's `GlobalShortcuts` asks the user and then grabs keys with `grab_key`, which the compositor allows only to programs from its own directory. Keys without a modifier still reach the windows. The portal refuses programs that it has no name for, and takes the name from the unit of systemd that they run in: `Launcher::Run` with an id goes through `StartProgram`, which enters one and then becomes the program. A later move misses what the program has started by then. Tests that call the portal from a shell of another desktop have a name and prove nothing.

**Notifications.** `Services/Notifications` owns `org.freedesktop.Notifications`. All notifications share one layer surface, whose mask lets the mouse through beside them. They look like the balloons of Windows 2000 (measured from a screenshot); the lowest one has the tail. Buttons, larger pictures and the X that appears with the pointer are ours. The tail points to the icon in the tray of the same process, or else of a similar name (`PlaceOf`); the balloon begins there if it has room, and otherwise ends there. Those of Vista fade in for one second and out during the last five, but disappear at once if the user closes them.

**Autostart.** SessionManager starts what `LoadAutostart()` finds in `~/.config/autostart` and `/etc/xdg/autostart`, as programs of the desktop called "Vitre32", and ends it with the session. `VITRE_NO_AUTOSTART` leaves that out, as in all tests.

**Other desktops.** All sessions of a user share one message bus. SessionManager sets the environment of the programs that the bus starts and restores it afterwards, and `Portal --take-over` ends the xdg-desktop-portal of the desktop before. Chromium-based programs choose their password store by desktop name, hence `XDG_CURRENT_DESKTOP=Vitre32:KDE` for users of KWallet.

**Qt shell programs.** `LibVitreWayland` turns a `QWidget` into a layer surface and wraps the window list (`ShellClient`). `LayerKeeper` recreates the widget when its screen goes away, which happens on console switches; use it for every panel-like window. A layer surface isn't told when its screen moves, so `LayerSurface` listens to the screen itself: with an old position, Qt puts menus elsewhere. `LibVitreShell` starts programs and finds their icons.

## Pitfalls

- wlroots headers are only included through `Services/WindowServer/Wlr.h`, which renames what C++ rejects (`static` in array parameters, `class`, `namespace`, `delete`). Anything they include from elsewhere must be included before that.
- wlroots destroys scene nodes together with their surface. Holding one longer needs a destroy listener, as in `SurfaceNode`.
- Wine asks X11 for the space of maximized windows (`Xwayland::UpdateWorkArea`). With a wrong answer, programs that draw their own frame, such as FL Studio, cover the taskbar. Wine 11.11 (in Vinegar) asks for a titlebar for maximized windows that have their own, and cuts off the top of their content; 11.23 no longer does.
- Wine reads the space for windows once and keeps it as long as any of its processes live, which is often longer than a session. It only reads it again when the screens change, so `Xwayland::UpdatePrimaryScreen` pretends that, also for each new `explorer.exe`.
- Whether a window in full screen covers the others depends on the focus (`Toplevel::CoversEverything`). Its dialogs and windows that are always on top must stay visible. The dialogs of a window that is always on top are, too (`IsOnTop`).
- Menus of many programs in Wine (with Qt, or Photoshop) are ordinary windows without a frame that belong to another one. Those are the only X11 windows that choose their place (`PlacesItself`); all others are centered.
- X11 windows can have parts cut out ("shape"), which wlroots ignores: they are black in the picture of the window. `WindowShape` draws it again without them. Wine does that for windows with a transparent background, such as splash screens.
- Some programs, such as the overlay of GPU Screen Recorder, grab the keyboard and pass its keys on through a uinput device without lights. Caps Lock therefore belongs to all keyboards (`Input::ShareLocks`).
- A menu that opens from an action of another menu is closed at once. Use a window, as `WirelessWindow` does.
- X11 sizes that Xwayland reports lag behind requests. `Xwayland.cpp` remembers what it last asked for, and works around windows that wlroots 0.20.2 misses. Repeat `TestXwayland` in parallel after touching it.
- Qt opens an invisible file dialog of its own beside ours, which is modal. Ours must be shown after it (`FileDialogHelper`).
- Popups of surfaces below the windows are in `Layer::Menu`, not within their parent.
- Private Qt API is confined to `LayerShell.cpp` and `VitrePlatformTheme.cpp`, and ties the build to the exact Qt version.
- Do not create an empty `QFont` in the platform theme: Qt then settles on its default font before the theme can provide one.
- Qt may log to the journal; set `QT_FORCE_STDERR_LOGGING=1` to see its messages.
- Schemes give font sizes in pixels, for which `QFont::pointSize()` is -1: use `PointSizeOf()`. Windows' fonts are drawn without smoothing but with full hinting, others with smoothing.
- `Tests/WindowServer/RunHeadless.sh` keeps the settings private but not `XDG_DATA_HOME` or `HOME`: set those too.
- When matching Windows, compare pixels with real screenshots. The user also has a virtual machine (`~/Documents/win2000/Run.sh --try`): work on an overlay (`qemu-img create -b`), and restart Windows after changing its colors, as Explorer chooses its icons at the start. That for Windows XP is `~/Documents/winxp/Run.sh --try`. That for Vista is `~/Documents/winvista/Run.sh --try`, in VMware, as only that has a driver for Aero (QEMU needs a SATA disk for it); `Captures` beside it has frames of its animations. Titlebars are exact: their gradient runs only between the icon's and the buttons' space, in 16.16 fixed point (`TestTheme`).
- A Wayland object that the compositor sends new objects through, such as the window list, must be stopped and not just destroyed: a lost object number breaks the connection later.
- Qt sends exported D-Bus signals later. One emitted right before its object is deleted gets lost: send the message directly, as in `PortalHandle`.
- `QWidget::setMask()` on a translucent window also stops the area outside from being repainted. To let only the mouse through, use `windowHandle()->setMask()`.
- With `AUTOMOC`, a header with `Q_OBJECT` but no source file of the same name must be listed in `CMakeLists.txt`.

- `QFileSystemModel` reports changes only for its own four columns, and `FileModel` has others.
- Tests must set `XDG_CONFIG_HOME` and `XDG_DATA_HOME`, or they change the user's settings and trash. `Tests/CMakeLists.txt` hides the user's imported artwork from all of them.

## Not done or not tested yet

- Not tried for real: the login screen with a real greetd on real hardware (it works in a virtual machine), screen sharing with Discord, turning real screens off and standby, the packages for Debian and Fedora and the workflows, printing, unlocking with a real password, locking before sleep, logging out of KDE from `Run.sh`, global hotkeys and notifications of real programs, scaled monitors, changing the time or the time zone, the volume mixer with real programs, the Package Manager with anything but pacman, pointer speed and acceleration with a real mouse, locking the pointer in real games, whether the sounds can be heard, connecting to a wireless network, removing a real drive, turning real devices off. The code for the BSDs has never been compiled.
- The glass and the motions were never on a real screen, where fences (`in_timeline`) come into play, only on both graphics cards without one. Screens that are turned were not tried with them.
- Missing in the compositor: input methods, touchscreens and tablets, SVG icons in titlebars, `xdg-toplevel-icon-v1`.
- Missing of Windows Vista: gadgets on the desktop, those for the weather, currencies, contacts, stocks and the puzzle, the window that a headline opens, the power window of the tray (it is the menu of XP). Of its Explorer: stacks and filters in the headers, saved searches, the index, ratings and tags, and the streaks in the details pane are only similar.
- Missing of Windows XP: the Search Companion, grouped task buttons, hidden tray icons, the look of its Task Manager and Media Player, screen savers.
- Missing elsewhere: Printers, Scheduled Tasks, Game Controllers and Administrative Tools in the Control Panel, a Group Policy Editor, the pages Hardware and Wheel of Mouse Properties and pointers of one's own there, undo across several Explorer windows (each is a process with its own `UndoHistory`) and on the desktop, My Network Places, an agent for polkit, ThemeEditor, ClipboardHistory, CrashReporter, a taskbar on every monitor, a history of notifications, a theme for GTK, per-program volumes without PulseAudio or PipeWire.

## Decisions

- One workspace by default, as Windows has no more. `[Workspaces]` turns them on.
- No LibVitreIPC, although the original plan (`git show 27c328d:AGENT_HANDOFF.md`) had it. Programs watch files, and `vitre_shell_v1` covers the rest.
- A window that asks for no frame gets none, as in KDE.

## Conventions

- PascalCase for files, directories, types and functions, except where overriding Qt's; `m_` for members and `s_` for statics.
- No systemd dependency, and Linux, FreeBSD, OpenBSD and NetBSD are all targets. Platform differences go into `CMake/VitrePlatform.cmake` and per-platform files such as `SysInfoLinux.cpp`.
- The project is BSD 2-Clause.
