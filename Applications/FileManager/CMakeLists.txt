add_executable(FileManager
    FileModel.cpp
    FileOperation.cpp
    FileTable.cpp
    FileTransfer.cpp
    Main.cpp
    MainWindow.cpp
    PathBar.cpp
    PropertiesDialog.cpp
    TrashWindow.cpp)
set_target_properties(FileManager PROPERTIES AUTOMOC ON)
target_link_libraries(FileManager PRIVATE LibSereneShell LibSereneQtTheme Qt6::Widgets)
install(TARGETS FileManager RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Serene")

serene_add_desktop_entry(FileManager)
install(FILES serene-mimeapps.list DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
configure_file(serene-mimeapps.list "${PROJECT_BINARY_DIR}/Share/applications/serene-mimeapps.list" COPYONLY)
