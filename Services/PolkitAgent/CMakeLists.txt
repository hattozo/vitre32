find_package(Qt6 REQUIRED COMPONENTS DBus Network)
add_executable(PolkitAgent
    Agent.cpp
    Helper.cpp
    Main.cpp)
set_target_properties(PolkitAgent PROPERTIES AUTOMOC ON)
target_link_libraries(PolkitAgent PRIVATE LibVitreShell LibVitreWayland LibVitreQtTheme Qt6::DBus Qt6::Network Qt6::Widgets)
install(TARGETS PolkitAgent RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
