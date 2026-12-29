find_package(Qt6 REQUIRED COMPONENTS PrintSupport)
# The smaller programs of the Control Panel, in one file. The argument says
# which one.
find_package(Qt6 REQUIRED COMPONENTS DBus Network)
add_executable(Applets Accessibility.cpp Boot.cpp CharacterMap.cpp Cleanup.cpp Defaults.cpp DesktopIconSettings.cpp Fonts.cpp GameControllers.cpp Indexing.cpp Keyboard.cpp Magnifier.cpp Main.cpp Mobility.cpp Network.cpp Performance.cpp Power.cpp PrintersWindow.cpp Recorder.cpp Regional.cpp
    SecurityCenter.cpp StickyNotes.cpp StartupItems.cpp SystemConfiguration.cpp SystemInformation.cpp Users.cpp UsersXp.cpp Widgets.cpp)
set_target_properties(Applets PROPERTIES AUTOMOC ON)
target_link_libraries(Applets PRIVATE LibVitreExplorer LibVitreGlass LibVitreShell LibVitreSettings LibVitreWayland Qt6::DBus Qt6::Network Qt6::PrintSupport Qt6::Widgets)
install(TARGETS Applets RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
foreach(name KeyboardSettings AccessibilityOptions PowerOptions RegionalOptions Fonts UserAccounts MobilityCenter NetworkConnections DefaultPrograms
        PerformanceOptions DiskCleanup CharacterMap StickyNotes SystemInformation GameControllers SoundRecorder IndexingOptions Magnifier Printers BootScreen SecurityCenter SystemConfiguration)
    vitre_add_desktop_entry(${name} Applets)
endforeach()
