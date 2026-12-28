find_package(Qt6 REQUIRED COMPONENTS Network)
add_executable(SystemMonitor
    ApplicationsTab.cpp
    GraphWidget.cpp
    Main.cpp
    MonitorWindow.cpp
    NetworkTab.cpp NetworkingTab.cpp
    PerformanceTab.cpp
    Priority.cpp
    ProcessModel.cpp
    ProcessTree.cpp
    ProgramPath.cpp
    ServicesTab.cpp
    StorageTab.cpp
    Tabs.h
    # The same windows as those of the taskbar
    ${PROJECT_SOURCE_DIR}/Services/Taskbar/Dialogs.cpp
    ${PROJECT_SOURCE_DIR}/Services/Taskbar/EndTask.cpp)
target_include_directories(SystemMonitor PRIVATE "${PROJECT_SOURCE_DIR}/Services")
set_target_properties(SystemMonitor PROPERTIES AUTOMOC ON)
target_link_libraries(SystemMonitor PRIVATE LibVitreShell LibVitreWayland LibVitreCore LibVitreQtTheme Qt6::DBus Qt6::Network Qt6::Widgets)
install(TARGETS SystemMonitor RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
vitre_add_desktop_entry(SystemMonitor)
