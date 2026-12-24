add_executable(Terminal
    ColorScheme.cpp
    Glyphs.cpp
    Main.cpp
    MainWindow.cpp
    SettingsTabs.cpp
    TerminalSettings.cpp
    TerminalView.cpp)
set_target_properties(Terminal PROPERTIES AUTOMOC ON)
target_link_libraries(Terminal PRIVATE LibVitre32VT LibVitre32Settings LibVitre32Shell LibVitre32QtTheme LibVitre32Core Qt6::Widgets)
install(TARGETS Terminal RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
vitre32_add_desktop_entry(Terminal)
vitre32_add_desktop_entry(TerminalSettings Terminal)
