add_library(Vitre32Style MODULE Vitre32Style.cpp Vitre32StylePlugin.cpp)
set_target_properties(Vitre32Style PROPERTIES
    AUTOMOC ON
    OUTPUT_NAME vitre32
    LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/QtPlugins/styles")
target_link_libraries(Vitre32Style PRIVATE LibVitre32QtTheme Qt6::Widgets)
install(TARGETS Vitre32Style LIBRARY DESTINATION "${VITRE32_QT_PLUGIN_DIR}/styles")
