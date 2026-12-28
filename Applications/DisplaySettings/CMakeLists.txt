add_executable(DisplaySettings
    BackgroundTab.cpp
    EffectsTab.cpp
    Main.cpp
    MonitorPicture.cpp
    MonitorTab.cpp
    Tabs.h
    AppearancePreview.h
    AppearanceTab.cpp
    ScreenSaverTab.cpp
    StyleTab.cpp
    )
set_target_properties(DisplaySettings PROPERTIES AUTOMOC ON)
target_link_libraries(DisplaySettings PRIVATE LibVitreSavers LibVitreCapture LibVitreShell LibVitreSettings LibVitreWayland LibVitreQtTheme LibVitreFont Qt6::Widgets)
install(TARGETS DisplaySettings RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
vitre_add_desktop_entry(DisplaySettings)
