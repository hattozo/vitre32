find_package(Qt6 REQUIRED COMPONENTS DBus Network)
add_executable(FileManager
    AddressBar.cpp
    ArchiveOperation.cpp
    CategoryPage.cpp
    Arrangements.cpp ../MediaPlayer/Tags.cpp ControlPages.cpp
    DiscImage.cpp
    Drives.cpp
    FileOperation.cpp FileTiles.cpp FilmPreview.cpp
    FileTransfer.cpp
    FolderTree.cpp
    FontPages.cpp
    Main.cpp
    FolderOptions.cpp
    InfoPanel.cpp
    UndoHistory.cpp
    UnmountedDrives.cpp
    LibraryPages.cpp
    MainWindow.cpp
    MainWindowVista.cpp
    PanelCategories.cpp
    PropertiesDialog.cpp
    Figure.cpp SearchCompanion.cpp SearchWindow.cpp
    ShellStyle.cpp
    SettingsPages.cpp
    AccessPages.cpp
    AccountPages.cpp
    ActionPages.cpp
    BackupPages.cpp
    DefaultPages.cpp
    DisplayPages.cpp
    PlacePages.cpp
    TaskPane.cpp
    ThemeCover.cpp
    TileView.cpp
    TrashView.cpp
    HeaderFilm.cpp
    VistaDialogs.cpp)
add_executable(RootFiles FileTransfer.cpp RootFiles.cpp)
target_link_libraries(RootFiles PRIVATE Qt6::Core)
set_target_properties(FileManager PROPERTIES AUTOMOC ON)
target_link_libraries(FileManager PRIVATE LibVitreBackup LibVitreExplorer LibVitreCapture LibVitreImport LibVitreSettings LibVitreShell LibVitreWayland LibVitreQtTheme Qt6::DBus Qt6::Network Qt6::Widgets)
install(TARGETS FileManager RootFiles RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")

vitre_add_desktop_entry(FileManager)
vitre_add_desktop_entry(ControlPanel FileManager)
# Only for the icons of their windows, in Windows XP
foreach(place MyComputer MyDocuments RecycleBin)
    vitre_add_desktop_entry(${place} FileManager)
endforeach()
install(FILES vitre32-mimeapps.list DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
configure_file(vitre32-mimeapps.list "${PROJECT_BINARY_DIR}/Share/applications/vitre32-mimeapps.list" COPYONLY)

# For the icon of the window that copies files
vitre_add_desktop_entry(FileTransfer FileManager)
# For programs that open files with xdg-open, such as browsers
vitre_add_desktop_entry(RunProgram FileManager)
