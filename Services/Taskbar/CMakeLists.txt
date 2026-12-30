find_package(Qt6 REQUIRED COMPONENTS DBus Network)

add_executable(Taskbar
    ActionApplet.cpp
    Applets.cpp
    AutoPlayWindow.cpp
    AwakeService.cpp
    BatteryApplet.cpp
    ButtonSorter.cpp
    ClockFlyout.cpp
    ClockWidget.cpp
    CoverScreen.cpp
    Dialogs.cpp
    EndTask.cpp
    FileSearch.cpp
    FolderService.cpp
    GlassPopup.cpp
    GroupMenu.cpp
    HardwareApplet.cpp
    NetworkAgent.cpp NetworkApplet.cpp
    Logo.cpp
    Main.cpp
    OrbMenu.cpp
    PowerManager.cpp
    ProgramMenu.cpp
    QuickLaunch.cpp
    RemoteMenu.cpp
    ClosingView.cpp
    SecurityWindow.cpp
    SessionEnd.cpp
    StatusNotifier.cpp
    ShutDownWindow.cpp
    TurnOffWindow.cpp
    StartMenu.cpp
    StartPanel.cpp
    SuperBar.cpp
    JumpList.cpp
    ThumbnailBar.cpp
    TaskButton.cpp
    TaskbarWindow.cpp
    Thumbnail.cpp
    Toolbars.cpp
    TrayWidget.cpp
    TrayFlyouts.cpp
    VolumeApplet.cpp
    WirelessFlyout.cpp WirelessWindow.cpp
    WorkspacePicker.cpp
    "${PROJECT_SOURCE_DIR}/Applications/FileManager/ShellStyle.cpp" "${PROJECT_SOURCE_DIR}/Applications/FileManager/TaskPane.cpp")
set_target_properties(Taskbar PROPERTIES AUTOMOC ON)
target_link_libraries(Taskbar PRIVATE LibVitreExplorer LibVitreCapture LibVitreShell LibVitreWayland LibVitreQtTheme LibVitreExt Qt6::DBus Qt6::Network Qt6::Widgets)
install(TARGETS Taskbar RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
