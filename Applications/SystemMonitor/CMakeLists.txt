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
target_link_libraries(SystemMonitor PRIVATE LibVitre32Shell LibVitre32Core LibVitre32QtTheme Qt6::Network Qt6::Widgets)
install(TARGETS SystemMonitor RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
vitre32_add_desktop_entry(SystemMonitor)
