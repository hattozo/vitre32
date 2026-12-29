# Finds the parts. Without Qt.
add_library(LibVitreQtParts STATIC QtParts.cpp)
set_target_properties(LibVitreQtParts PROPERTIES OUTPUT_NAME VitreQtParts)
set(VITRE_QT_PARTS_DIR "${CMAKE_INSTALL_FULL_LIBEXECDIR}/Vitre32/QtParts")
target_compile_definitions(LibVitreQtParts PRIVATE VITRE_QT_PARTS_DIR="${VITRE_QT_PARTS_DIR}")
target_link_libraries(LibVitreQtParts PUBLIC LibVitreCore ${CMAKE_DL_LIBS})

file(STRINGS QtParts.h interface REGEX "constexpr int Interface")
string(REGEX MATCH "[0-9]+" VITRE_QT_INTERFACE "${interface}")

find_package(Qt6 REQUIRED COMPONENTS WaylandClient Widgets)
find_package(Qt6WaylandClientPrivate ${Qt6_VERSION} EXACT QUIET)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WaylandClient REQUIRED IMPORTED_TARGET wayland-client)
pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)

# The only two that use what is private in Qt. RebuildQtParts builds the same files, without
# CMake: keep both in step.
add_library(VitreQtPanels MODULE Panels.cpp)
set_target_properties(VitreQtPanels PROPERTIES OUTPUT_NAME Panels)
target_link_libraries(VitreQtPanels PRIVATE Qt6::Widgets Qt6::GuiPrivate Qt6::WaylandClientPrivate PkgConfig::WaylandClient)
foreach(protocol
        "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/wlr-layer-shell-unstable-v1.xml"
        "${WAYLAND_PROTOCOLS_DIR}/staging/ext-session-lock/ext-session-lock-v1.xml"
        "${WAYLAND_PROTOCOLS_DIR}/stable/xdg-shell/xdg-shell.xml")
    vitre_add_wayland_protocol(VitreQtPanels CLIENT "${protocol}")
endforeach()

add_library(VitreQtPlatformTheme MODULE PlatformTheme.cpp)
set_target_properties(VitreQtPlatformTheme PROPERTIES OUTPUT_NAME PlatformTheme)
target_link_libraries(VitreQtPlatformTheme PRIVATE Qt6::GuiPrivate)

foreach(part VitreQtPanels VitreQtPlatformTheme)
    set_target_properties(${part} PROPERTIES PREFIX "" LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/QtParts" CXX_VISIBILITY_PRESET hidden C_VISIBILITY_PRESET hidden)
    target_compile_definitions(${part} PRIVATE VITRE_QT_INTERFACE=${VITRE_QT_INTERFACE})
endforeach()
install(TARGETS VitreQtPanels VitreQtPlatformTheme LIBRARY DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32/QtParts")

# What RebuildQtParts needs
set(protocols "${CMAKE_CURRENT_BINARY_DIR}/VitreQtPanelsProtocols")
set(sources "${CMAKE_INSTALL_DATADIR}/Vitre32/QtParts")
install(FILES Panels.cpp PanelCalls.h PlatformTheme.cpp PlatformSource.h DESTINATION "${sources}")
foreach(name wlr-layer-shell-unstable-v1 ext-session-lock-v1 xdg-shell)
    install(FILES "${protocols}/${name}-protocol.c" "${protocols}/${name}-client-protocol.h" DESTINATION "${sources}")
endforeach()
set(VITRE_QT_PARTS_SOURCES "${CMAKE_INSTALL_FULL_DATADIR}/Vitre32/QtParts")
configure_file(RebuildQtParts.in "${PROJECT_BINARY_DIR}/Bin/RebuildQtParts" @ONLY USE_SOURCE_PERMISSIONS)
install(PROGRAMS "${PROJECT_BINARY_DIR}/Bin/RebuildQtParts" DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
