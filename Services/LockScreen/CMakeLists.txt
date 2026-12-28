# The password is checked by a small program of its own, because on some
# systems that must have more rights than a desktop program should.
if(CMAKE_SYSTEM_NAME STREQUAL "OpenBSD")
    set(implementation Bsd)
else()
    set(implementation Pam)
    find_library(PAM_LIBRARY pam REQUIRED)
endif()
add_executable(CheckPassword CheckPassword${implementation}.cpp)
if(PAM_LIBRARY)
    target_link_libraries(CheckPassword PRIVATE "${PAM_LIBRARY}")
endif()
install(TARGETS CheckPassword RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")

find_package(Qt6 REQUIRED COMPONENTS DBus)
add_executable(LockScreen
    Authenticator.cpp
    LockService.h
    LockWidget.cpp
    Main.cpp
    SleepWatcher.cpp
    VistaWidget.cpp WelcomeWidget.cpp)
set_target_properties(LockScreen PROPERTIES AUTOMOC ON)
target_link_libraries(LockScreen PRIVATE LibVitreSavers LibVitreShell LibVitreWayland LibVitreQtTheme Qt6::DBus Qt6::Widgets)
add_dependencies(LockScreen CheckPassword)
install(TARGETS LockScreen RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
