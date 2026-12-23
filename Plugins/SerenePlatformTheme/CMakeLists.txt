add_library(SerenePlatformTheme MODULE SerenePlatformTheme.cpp)
set_target_properties(SerenePlatformTheme PROPERTIES
    AUTOMOC ON
    OUTPUT_NAME serene
    LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/QtPlugins/platformthemes")
target_link_libraries(SerenePlatformTheme PRIVATE LibSereneQtTheme Qt6::GuiPrivate)
install(TARGETS SerenePlatformTheme LIBRARY DESTINATION "${SERENE_QT_PLUGIN_DIR}/platformthemes")
