# The login screen. It runs in the same compositor as the desktop, and greetd,
# a small daemon, checks the password and starts the session.
find_package(Qt6 REQUIRED COMPONENTS Network)
add_executable(Login GreetdClient.cpp LoginWindow.cpp Main.cpp Sessions.cpp WelcomeWindow.cpp)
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
