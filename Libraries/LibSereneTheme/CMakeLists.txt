# Default.ini is compiled in, so a theme always exists and its values have one home.
set(default_ini "${PROJECT_SOURCE_DIR}/Base/Res/Themes/Default.ini")
file(READ "${default_ini}" SERENE_DEFAULT_THEME)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${default_ini}")
configure_file(DefaultTheme.h.in DefaultTheme.h @ONLY)

add_library(LibSereneTheme STATIC BevelPainter.cpp Canvas.cpp Color.cpp Theme.cpp)
set_target_properties(LibSereneTheme PROPERTIES OUTPUT_NAME SereneTheme)
target_include_directories(LibSereneTheme PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(LibSereneTheme PUBLIC LibSereneCore)
