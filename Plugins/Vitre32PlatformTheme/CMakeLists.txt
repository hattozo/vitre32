add_library(Vitre32PlatformTheme MODULE Vitre32PlatformTheme.cpp)
set_target_properties(Vitre32PlatformTheme PROPERTIES
    AUTOMOC ON
    OUTPUT_NAME vitre32
    LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/QtPlugins/platformthemes")
target_link_libraries(Vitre32PlatformTheme PRIVATE LibVitre32QtTheme Qt6::GuiPrivate)
install(TARGETS Vitre32PlatformTheme LIBRARY DESTINATION "${VITRE32_QT_PLUGIN_DIR}/platformthemes")
