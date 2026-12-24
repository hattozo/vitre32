add_executable(ImportWindows Main.cpp)
target_link_libraries(ImportWindows PRIVATE LibVitreImport)
install(TARGETS ImportWindows RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
