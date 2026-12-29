find_package(PkgConfig REQUIRED)
# wlroots breaks its API in every minor release, hence the exact version.
pkg_check_modules(Wlroots REQUIRED IMPORTED_TARGET wlroots-0.20)
pkg_check_modules(WindowServerDeps REQUIRED IMPORTED_TARGET
    egl glesv2 wayland-server xkbcommon libinput pixman-1 pangocairo xcb xcb-randr xcb-shape xcb-ewmh xcb-icccm xcb-record)
pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
set(WAYLAND_PROTOCOLS_DIR "${WAYLAND_PROTOCOLS_DIR}" CACHE INTERNAL "")

add_executable(WindowServer
    Backdrop.cpp
    Curtain.cpp
    Flip.cpp
    Frame.cpp
    ButtonTip.cpp
    GeometryLabel.cpp
    GlassSheet.cpp
    Input.cpp
    LayerSurface.cpp
    Main.cpp
    Monitors.cpp
    Output.cpp
    Perspective.cpp
    PenRings.cpp
    PixelBuffer.cpp
    Popup.cpp
    PopupEffects.cpp
    PopupMenu.cpp
    PowerSaver.cpp
    SceneRenderer.cpp
    Server.cpp
    SessionLock.cpp
    Shadow.cpp
    ShellProtocol.cpp
    SurfaceEffects.cpp
    Tablets.cpp
    TestTablet.cpp
    TextCursor.cpp
    TextRenderer.cpp
    Toplevel.cpp
    MessageSounds.cpp
    OwnIcon.cpp
    WindowIcons.cpp
    WindowMotion.cpp
    WindowSwitcher.cpp
    Wireframe.cpp
    XdgToplevel.cpp
    XClipboard.cpp
    XConfinement.cpp
    Xwayland.cpp)
target_compile_definitions(WindowServer PRIVATE WLR_USE_UNSTABLE)
target_link_libraries(WindowServer PRIVATE LibVitreCore LibVitreFont LibVitreTheme PkgConfig::Wlroots PkgConfig::WindowServerDeps)

vitre_add_wayland_protocol(WindowServer SERVER "${PROJECT_SOURCE_DIR}/Protocols/VitreShellV1.xml")
foreach(name wlr-layer-shell-unstable-v1 wlr-foreign-toplevel-management-unstable-v1)
    vitre_add_wayland_protocol(WindowServer SERVER "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/${name}.xml")
endforeach()
# The layer shell refers to xdg_popup.
vitre_add_wayland_protocol(WindowServer SERVER "${WAYLAND_PROTOCOLS_DIR}/stable/xdg-shell/xdg-shell.xml")

install(TARGETS WindowServer RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
