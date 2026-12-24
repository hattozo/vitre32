add_executable(Settings Main.cpp)
target_link_libraries(Settings PRIVATE LibSereneShell LibSereneQtTheme Qt6::Widgets)
install(TARGETS Settings RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Serene")
serene_add_desktop_entry(Settings)
