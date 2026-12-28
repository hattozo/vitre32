find_package(Qt6 REQUIRED COMPONENTS DBus)
set(file_manager "${PROJECT_SOURCE_DIR}/Applications/FileManager")
add_executable(Desktop DesktopMenu.cpp DesktopModel.cpp DesktopView.cpp Wallpaper.cpp Main.cpp
    # The question of Windows Vista before files are deleted
    "${file_manager}/FileTransfer.cpp" "${file_manager}/InfoPanel.cpp" "${file_manager}/HeaderFilm.cpp" "${file_manager}/VistaDialogs.cpp")
target_include_directories(Desktop PRIVATE "${file_manager}")
set_target_properties(Desktop PROPERTIES AUTOMOC ON)
target_link_libraries(Desktop PRIVATE LibVitreShell LibVitreWayland LibVitreQtTheme Qt6::DBus Qt6::Widgets)
install(TARGETS Desktop RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
