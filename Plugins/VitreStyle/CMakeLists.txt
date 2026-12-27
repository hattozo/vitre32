add_library(VitreStyle MODULE ChildWindow.cpp VistaControls.cpp VitreStyle.cpp VitreStylePlugin.cpp)
set_target_properties(VitreStyle PROPERTIES
    AUTOMOC ON
    OUTPUT_NAME vitre32
    LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/QtPlugins/styles")
target_link_libraries(VitreStyle PRIVATE LibVitreWayland LibVitreQtTheme Qt6::Widgets)
install(TARGETS VitreStyle LIBRARY DESTINATION "${VITRE_QT_PLUGIN_DIR}/styles")
