add_executable(SessionManager Main.cpp)
target_compile_definitions(SessionManager PRIVATE
    VITRE_LIBEXEC_DIR="${CMAKE_INSTALL_FULL_LIBEXECDIR}/Vitre32"
    VITRE_QT_PLUGIN_INSTALL_DIR="${CMAKE_INSTALL_PREFIX}/${VITRE_QT_PLUGIN_DIR}")
target_link_libraries(SessionManager PRIVATE LibVitreCore LibVitreFont LibVitreQtParts)
add_dependencies(SessionManager ImportWindows)
install(TARGETS SessionManager RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")

configure_file(vitre32.in vitre32 @ONLY)
install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/vitre32" DESTINATION "${CMAKE_INSTALL_BINDIR}")

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    install(FILES vitre32-session.target DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/systemd/user")
endif()

# For login screens.
set(VITRE_SESSION_COMMAND "${CMAKE_INSTALL_FULL_LIBEXECDIR}/Vitre32/SessionManager")
configure_file(Vitre32.desktop.in Vitre32.desktop @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/Vitre32.desktop" DESTINATION "${CMAKE_INSTALL_DATADIR}/wayland-sessions")
