# The smaller programs of the Control Panel, in one file. The argument says
# which one.
find_package(Qt6 REQUIRED COMPONENTS DBus Network)
add_executable(Applets Accessibility.cpp Defaults.cpp Fonts.cpp Keyboard.cpp Main.cpp Mobility.cpp Network.cpp Power.cpp Regional.cpp Users.cpp Widgets.cpp)
set_target_properties(Applets PROPERTIES AUTOMOC ON)
target_link_libraries(Applets PRIVATE LibVitreGlass LibVitreShell LibVitreSettings LibVitreWayland Qt6::DBus Qt6::Network Qt6::Widgets)
install(TARGETS Applets RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
foreach(name KeyboardSettings AccessibilityOptions PowerOptions RegionalOptions Fonts UserAccounts MobilityCenter NetworkConnections DefaultPrograms)
    vitre_add_desktop_entry(${name} Applets)
endforeach()
