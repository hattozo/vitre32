add_library(VitrePlatformTheme MODULE FileDialogSource.cpp VitrePlatformTheme.cpp)
set_target_properties(VitrePlatformTheme PROPERTIES
    AUTOMOC ON
    OUTPUT_NAME vitre32
    LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/QtPlugins/platformthemes")
target_link_libraries(VitrePlatformTheme PRIVATE LibVitreExplorer LibVitreShell LibVitreQtTheme LibVitreQtParts Qt6::GuiPrivate)
install(TARGETS VitrePlatformTheme LIBRARY DESTINATION "${VITRE_QT_PLUGIN_DIR}/platformthemes")
