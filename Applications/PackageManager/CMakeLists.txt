add_executable(PackageManager Backend.cpp ChangeDialog.cpp Main.cpp PackageModel.cpp PackageWindow.cpp Repositories.cpp RepositoryDialog.cpp)
set_target_properties(PackageManager PROPERTIES AUTOMOC ON)
target_link_libraries(PackageManager PRIVATE LibVitreExplorer LibVitreShell LibVitreWayland LibVitreQtTheme Qt6::Widgets)
install(TARGETS PackageManager RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
vitre_add_desktop_entry(PackageManager)

# For packages of the AUR
configure_file(AurTool "${PROJECT_BINARY_DIR}/Bin/AurTool" COPYONLY)
install(PROGRAMS AurTool DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
