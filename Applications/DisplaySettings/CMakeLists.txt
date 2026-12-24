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
target_link_libraries(DisplaySettings PRIVATE LibVitre32Settings LibVitre32Wayland LibVitre32QtTheme LibVitre32Font Qt6::Widgets)
install(TARGETS DisplaySettings RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
vitre32_add_desktop_entry(DisplaySettings)
