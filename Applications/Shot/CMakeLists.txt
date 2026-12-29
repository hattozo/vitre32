pkg_check_modules(WaylandClient REQUIRED IMPORTED_TARGET wayland-client)
pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
add_executable(Shot
    Camera.cpp
    ClipboardOwner.cpp
    Main.cpp
    RegionSelector.cpp
    ShotWindow.cpp
    SnipFile.cpp
    SnippingTool.cpp
    SnipSelector.cpp
    SnipView.cpp)
set_target_properties(Shot PROPERTIES AUTOMOC ON)
target_compile_options(Shot PRIVATE -Wno-missing-field-initializers)
target_link_libraries(Shot PRIVATE LibVitreExplorer LibVitreCapture LibVitreShell LibVitreWayland LibVitreQtTheme Qt6::Widgets PkgConfig::WaylandClient)
vitre_add_wayland_protocol(Shot CLIENT "${WAYLAND_PROTOCOLS_DIR}/staging/ext-data-control/ext-data-control-v1.xml")
install(TARGETS Shot RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
vitre_add_desktop_entry(Shot)
vitre_add_desktop_entry(SnippingTool Shot)
