find_package(Qt6 REQUIRED COMPONENTS WaylandClient)
find_package(Qt6WaylandClientPrivate ${Qt6_VERSION} EXACT QUIET)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WaylandClient REQUIRED IMPORTED_TARGET wayland-client)
pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)

add_library(LibVitre32Wayland STATIC Global.cpp IdleInhibitor.cpp LayerShell.cpp MainScreen.cpp MonitorClient.cpp SessionLocker.cpp ShellClient.cpp)
set_target_properties(LibVitre32Wayland PROPERTIES OUTPUT_NAME Vitre32Wayland AUTOMOC ON)
target_link_libraries(LibVitre32Wayland
    PUBLIC Qt6::Widgets LibVitre32Core
    PRIVATE Qt6::GuiPrivate Qt6::WaylandClientPrivate PkgConfig::WaylandClient)
foreach(protocol
        "${PROJECT_SOURCE_DIR}/Protocols/Vitre32ShellV1.xml"
        "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/wlr-foreign-toplevel-management-unstable-v1.xml"
        "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/wlr-layer-shell-unstable-v1.xml"
        "${WAYLAND_PROTOCOLS_DIR}/staging/ext-idle-notify/ext-idle-notify-v1.xml"
        "${WAYLAND_PROTOCOLS_DIR}/staging/ext-session-lock/ext-session-lock-v1.xml"
        "${WAYLAND_PROTOCOLS_DIR}/unstable/idle-inhibit/idle-inhibit-unstable-v1.xml"
        "${WAYLAND_PROTOCOLS_DIR}/stable/xdg-shell/xdg-shell.xml")
    vitre32_add_wayland_protocol(LibVitre32Wayland CLIENT "${protocol}")
endforeach()
