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
target_link_libraries(FileManager PRIVATE LibVitre32Shell LibVitre32QtTheme Qt6::Widgets)
install(TARGETS FileManager RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")

vitre32_add_desktop_entry(FileManager)
install(FILES vitre32-mimeapps.list DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
configure_file(vitre32-mimeapps.list "${PROJECT_BINARY_DIR}/Share/applications/vitre32-mimeapps.list" COPYONLY)
