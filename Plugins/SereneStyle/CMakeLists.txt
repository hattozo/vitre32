add_library(SereneStyle MODULE SereneStyle.cpp SereneStylePlugin.cpp)
set_target_properties(SereneStyle PROPERTIES
    AUTOMOC ON
    OUTPUT_NAME serene
    LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/QtPlugins/styles")
target_link_libraries(SereneStyle PRIVATE LibSereneQtTheme Qt6::Widgets)
install(TARGETS SereneStyle LIBRARY DESTINATION "${SERENE_QT_PLUGIN_DIR}/styles")
