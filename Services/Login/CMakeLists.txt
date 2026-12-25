# The login screen. It runs in the same compositor as the desktop, and greetd,
# a small daemon, checks the password and starts the session.
find_package(Qt6 REQUIRED COMPONENTS Network)
add_executable(Login GreetdClient.cpp LoginWindow.cpp Main.cpp OrbWindow.cpp Sessions.cpp VistaWindow.cpp WelcomeWindow.cpp)
set_target_properties(Login PROPERTIES AUTOMOC ON)
target_link_libraries(Login PRIVATE LibVitreShell LibVitreWayland LibVitreQtTheme Qt6::Network Qt6::Widgets)
install(TARGETS Login RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")

set(VITRE_PROGRAMS "${CMAKE_INSTALL_FULL_LIBEXECDIR}/Vitre32")
set(VITRE_PLUGINS "${CMAKE_INSTALL_PREFIX}/${VITRE_QT_PLUGIN_DIR}")
configure_file(vitre32-login.in vitre32-login @ONLY)
install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/vitre32-login" DESTINATION "${CMAKE_INSTALL_BINDIR}")
configure_file(greetd.toml.in greetd.toml @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/greetd.toml" DESTINATION "${CMAKE_INSTALL_DATADIR}/Vitre32")
# The setup wizard runs it with sudo.
configure_file(SetUpLogin.in SetUpLogin @ONLY)
install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/SetUpLogin" DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")

# "Switch User" needs root for a second login screen. A socket starts it, which
# is always there and does nothing without the first one.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(units "${CMAKE_INSTALL_PREFIX}/lib/systemd/system")
    configure_file(greetd-second.toml.in greetd-second.toml @ONLY)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/greetd-second.toml" DESTINATION "${CMAKE_INSTALL_DATADIR}/Vitre32")
    install(PROGRAMS MaySwitchUser DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
    foreach(unit vitre32-switch-user.socket vitre32-switch-user@.service)
        configure_file("${unit}.in" "${unit}" @ONLY)
        install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${unit}" DESTINATION "${units}")
    endforeach()
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/wants")
    file(CREATE_LINK ../vitre32-switch-user.socket "${CMAKE_CURRENT_BINARY_DIR}/wants/vitre32-switch-user.socket" SYMBOLIC)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/wants/vitre32-switch-user.socket" DESTINATION "${units}/sockets.target.wants")
endif()
