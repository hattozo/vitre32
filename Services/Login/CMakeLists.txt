# The login screen. It runs in the same compositor as the desktop, and
# LogonManager checks the password and starts the session.
add_executable(Login LogonClient.cpp LoginWindow.cpp Main.cpp OrbWindow.cpp Sessions.cpp VistaWindow.cpp WelcomeWindow.cpp)
set_target_properties(Login PROPERTIES AUTOMOC ON)
target_link_libraries(Login PRIVATE LibVitreShell LibVitreWayland LibVitreQtTheme Qt6::Widgets)
install(TARGETS Login RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")

set(VITRE_PROGRAMS "${CMAKE_INSTALL_FULL_LIBEXECDIR}/Vitre32")
set(VITRE_PLUGINS "${CMAKE_INSTALL_PREFIX}/${VITRE_QT_PLUGIN_DIR}")
configure_file(vitre32-login.in vitre32-login @ONLY)
install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/vitre32-login" DESTINATION "${CMAKE_INSTALL_BINDIR}")
# The setup wizard runs it with sudo.
configure_file(SetUpLogin.in SetUpLogin @ONLY)
install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/SetUpLogin" ChangeMounts ConfigureSystem KernelMessages DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
# Beside the others, so that these can be tried without installing them
file(COPY ChangeMounts ConfigureSystem KernelMessages DESTINATION "${PROJECT_BINARY_DIR}/Bin")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    install(PROGRAMS SafeModeGenerator DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/systemd/system-generators" RENAME vitre32-safe-mode)
endif()
