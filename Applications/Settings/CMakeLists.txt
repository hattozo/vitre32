add_executable(Settings Main.cpp)
target_link_libraries(Settings PRIVATE LibVitreShell LibVitreQtTheme Qt6::Widgets)
install(TARGETS Settings RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
vitre_add_desktop_entry(Settings)
