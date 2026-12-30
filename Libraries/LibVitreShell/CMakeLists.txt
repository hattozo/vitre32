find_package(Qt6 REQUIRED COMPONENTS DBus Network)
add_library(LibVitreShell STATIC
    Account.cpp
    Accounts.cpp
    DesktopIcons.cpp
    TaskProgress.cpp
    PermanentMounts.cpp UnmountedDrives.cpp
    HardwareWatcher.cpp
    Welcome.cpp
    About.cpp
    Banner.cpp
    Battery.cpp Brightness.cpp DrawingTablets.cpp
    AutoLogon.cpp
    AutoPlay.cpp BootSettings.cpp CommandLink.cpp
    FileClipboard.cpp
    FileDialog.cpp
    FileIndex.cpp
    FileModel.cpp
    HelpMenu.cpp
    HiddenFonts.cpp
    IconDelegate.cpp
    IconView.cpp
    Issues.cpp
    Libraries.cpp
    Launcher.cpp
    LevelMeter.cpp
    LogonView.cpp
    Connections.cpp ConsentPanel.cpp
    MakeShortcuts.cpp
    MissingParts.cpp
    OpenWithDialog.cpp
    PasswordChanger.cpp
    PasswordDialog.cpp
    PathBar.cpp
    Places.cpp
    Power.cpp
    ProgramAliases.cpp
    ProgramFile.cpp
    StartSound.cpp
    StartupItems.cpp
    StatusMessages.cpp
    SwitchUser.cpp
    RootCommand.cpp
    RootDialog.cpp
    PolicyFile.cpp
    Printers.cpp
    Restrictions.cpp
    RootFiles.cpp
    SaveQuestion.cpp
    SecureScreen.cpp SettingsTasks.cpp
    Thumbnails.cpp
    TrashCan.cpp
    Usage.cpp
    Volume.cpp
    VolumeSlider.cpp
    WinePrograms.cpp)
set_target_properties(LibVitreShell PROPERTIES OUTPUT_NAME Vitre32Shell AUTOMOC ON)
target_link_libraries(LibVitreShell PUBLIC LibVitreCore LibVitreImport LibVitreIndex Qt6::Network Qt6::Widgets PRIVATE Qt6::DBus BootScenes LibVitreQtTheme LibVitreWayland)
target_compile_definitions(LibVitreShell PRIVATE VITRE_PROGRAM_DIR="${CMAKE_INSTALL_FULL_LIBEXECDIR}/Vitre32")
