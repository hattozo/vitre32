# Default.ini is compiled in, so a theme always exists and its values have one home.
set(default_ini "${PROJECT_SOURCE_DIR}/Base/Res/Themes/Default.ini")
file(READ "${default_ini}" VITRE32_DEFAULT_THEME)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${default_ini}")
configure_file(DefaultTheme.h.in DefaultTheme.h @ONLY)

add_library(LibVitre32Theme STATIC BevelPainter.cpp Canvas.cpp Color.cpp Theme.cpp)
set_target_properties(LibVitre32Theme PROPERTIES OUTPUT_NAME Vitre32Theme)
target_include_directories(LibVitre32Theme PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(LibVitre32Theme PUBLIC LibVitre32Core)
