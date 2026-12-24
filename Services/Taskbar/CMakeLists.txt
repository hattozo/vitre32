add_executable(Taskbar
    Applets.cpp
    ClockWidget.cpp
    Dialogs.cpp
    Logo.cpp
    Main.cpp
    SystemMenu.cpp
    TaskButton.cpp
    TaskbarWindow.cpp
    WorkspacePicker.cpp)
set_target_properties(Taskbar PROPERTIES AUTOMOC ON)
target_link_libraries(Taskbar PRIVATE LibSereneShell LibSereneWayland LibSereneQtTheme LibSereneExt Qt6::Widgets)
install(TARGETS Taskbar RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Serene")
