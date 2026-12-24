add_executable(DisplaySettings
    BackgroundTab.cpp
    EffectsTab.cpp
    FontsTab.cpp
    Main.cpp
    MonitorPicture.cpp
    MonitorTab.cpp
    Tabs.h
    ThemePreview.h
    ThemesTab.cpp
    WorkspacesTab.cpp)
set_target_properties(DisplaySettings PROPERTIES AUTOMOC ON)
target_link_libraries(DisplaySettings PRIVATE LibSereneSettings LibSereneWayland LibSereneQtTheme LibSereneFont Qt6::Widgets)
install(TARGETS DisplaySettings RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Serene")
serene_add_desktop_entry(DisplaySettings)
