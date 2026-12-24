find_package(Qt6 REQUIRED COMPONENTS Network)
add_executable(SystemMonitor
    GraphWidget.cpp
    Main.cpp
    MonitorWindow.cpp
    NetworkTab.cpp
    PerformanceTab.cpp
    ProcessModel.cpp
    StorageTab.cpp
    Tabs.h)
set_target_properties(SystemMonitor PROPERTIES AUTOMOC ON)
target_link_libraries(SystemMonitor PRIVATE LibSereneShell LibSereneCore LibSereneQtTheme Qt6::Network Qt6::Widgets)
install(TARGETS SystemMonitor RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Serene")
serene_add_desktop_entry(SystemMonitor)
