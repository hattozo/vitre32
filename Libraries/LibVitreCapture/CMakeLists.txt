# Images of screens and windows, for sharing them and for screenshots.
find_package(PkgConfig REQUIRED)
pkg_check_modules(WaylandClient REQUIRED IMPORTED_TARGET wayland-client)
pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
add_library(LibVitreCapture STATIC Capture.cpp Grab.cpp SharedImage.cpp)
set_target_properties(LibVitreCapture PROPERTIES OUTPUT_NAME Vitre32Capture AUTOMOC ON)
target_compile_options(LibVitreCapture PRIVATE -Wno-missing-field-initializers)
target_link_libraries(LibVitreCapture PUBLIC LibVitreCore Qt6::Gui PRIVATE PkgConfig::WaylandClient)
foreach(protocol
        staging/ext-foreign-toplevel-list/ext-foreign-toplevel-list-v1
        staging/ext-image-capture-source/ext-image-capture-source-v1
        staging/ext-image-copy-capture/ext-image-copy-capture-v1)
    vitre_add_wayland_protocol(LibVitreCapture CLIENT "${WAYLAND_PROTOCOLS_DIR}/${protocol}.xml")
endforeach()
