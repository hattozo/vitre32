add_executable(Terminal
    ColorScheme.cpp
    Glyphs.cpp
    Main.cpp
    MainWindow.cpp
    SettingsTabs.cpp
    TerminalSettings.cpp
    TerminalView.cpp)
set_target_properties(Terminal PROPERTIES AUTOMOC ON)
target_link_libraries(Terminal PRIVATE LibSereneVT LibSereneSettings LibSereneShell LibSereneQtTheme LibSereneCore Qt6::Widgets)
install(TARGETS Terminal RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Serene")
serene_add_desktop_entry(Terminal)
serene_add_desktop_entry(TerminalSettings Terminal)
