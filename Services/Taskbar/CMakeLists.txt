find_package(Qt6 REQUIRED COMPONENTS DBus)

add_executable(Taskbar
    Applets.cpp
    ButtonSorter.cpp
    ClockWidget.cpp
    Dialogs.cpp
    Logo.cpp
    Main.cpp
    QuickLaunch.cpp
    RemoteMenu.cpp
    StatusNotifier.cpp
    SystemMenu.cpp
    TaskButton.cpp
    TaskbarWindow.cpp
    TrayWidget.cpp
    Volume.cpp
    VolumeApplet.cpp
    WorkspacePicker.cpp)
set_target_properties(Taskbar PROPERTIES AUTOMOC ON)
target_link_libraries(Taskbar PRIVATE LibSereneShell LibSereneWayland LibSereneQtTheme LibSereneExt Qt6::DBus Qt6::Widgets)
install(TARGETS Taskbar RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Serene")
