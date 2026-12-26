find_package(Qt6 REQUIRED COMPONENTS DBus)

add_executable(ClockSettings DateTab.cpp InternetTab.cpp Main.cpp SevenTabs.cpp TimeService.cpp ZoneTab.cpp)
set_target_properties(ClockSettings PROPERTIES AUTOMOC ON)
target_link_libraries(ClockSettings PRIVATE LibVitreShell LibVitreWayland LibVitreSettings Qt6::DBus Qt6::Widgets)
install(TARGETS ClockSettings RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
vitre_add_desktop_entry(ClockSettings)
