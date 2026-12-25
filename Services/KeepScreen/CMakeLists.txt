# Only Linux has its consoles in the kernel, on the screen of the compositor.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(KeepScreenDrm REQUIRED IMPORTED_TARGET libdrm)
    add_executable(KeepScreen Main.cpp)
    target_link_libraries(KeepScreen PRIVATE PkgConfig::KeepScreenDrm)
    install(TARGETS KeepScreen RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
    configure_file(vitre32-keep-screen.service.in vitre32-keep-screen.service @ONLY)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/vitre32-keep-screen.service" DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/systemd/system")
    # greetd brings it along, and it does nothing if its login screen isn't ours.
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/wants")
    file(CREATE_LINK ../vitre32-keep-screen.service "${CMAKE_CURRENT_BINARY_DIR}/wants/vitre32-keep-screen.service" SYMBOLIC)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/wants/vitre32-keep-screen.service" DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/systemd/system/greetd.service.wants")
endif()
