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
target_link_libraries(DisplaySettings PRIVATE LibVitreSettings LibVitreWayland LibVitreQtTheme LibVitreFont Qt6::Widgets)
install(TARGETS DisplaySettings RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
vitre_add_desktop_entry(DisplaySettings)
