# Screen sharing. PipeWire is optional, as not every system has it.
find_package(PkgConfig REQUIRED)
pkg_check_modules(PipeWire IMPORTED_TARGET libpipewire-0.3>=0.3.60)
if(NOT PipeWire_FOUND)
    message(STATUS "libpipewire not found: programs will not be able to share the screen")
    return()
endif()
pkg_check_modules(WaylandClient REQUIRED IMPORTED_TARGET wayland-client)
pkg_check_modules(XkbCommon REQUIRED IMPORTED_TARGET xkbcommon)
find_package(Qt6 REQUIRED COMPONENTS DBus)

add_executable(Portal
    AppChooser.cpp
    FileChooser.cpp
    GlobalShortcuts.cpp
    Inhibit.cpp
    Main.cpp
    PortalHandle.cpp
    ScreenCast.cpp
    ShortcutDialog.cpp
    ShortcutKey.cpp
    SourceDialog.cpp
    Stream.cpp)
set_target_properties(Portal PROPERTIES AUTOMOC ON)
# PipeWire's headers are full of GNU extensions.
target_compile_options(Portal PRIVATE -Wno-pedantic -Wno-missing-field-initializers)
target_link_libraries(Portal PRIVATE LibVitreExplorer LibVitreCapture LibVitreWayland LibVitreShell LibVitreQtTheme Qt6::DBus Qt6::Widgets PkgConfig::PipeWire PkgConfig::WaylandClient PkgConfig::XkbCommon)
install(TARGETS Portal RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")

# Tell xdg-desktop-portal about it, also when running from the build directory.
install(FILES vitre32.portal DESTINATION "${CMAKE_INSTALL_DATADIR}/xdg-desktop-portal/portals")
install(FILES vitre32-portals.conf DESTINATION "${CMAKE_INSTALL_DATADIR}/xdg-desktop-portal")
configure_file(vitre32.portal "${PROJECT_BINARY_DIR}/Share/xdg-desktop-portal/portals/vitre32.portal" COPYONLY)
configure_file(vitre32-portals.conf "${PROJECT_BINARY_DIR}/Share/xdg-desktop-portal/vitre32-portals.conf" COPYONLY)
