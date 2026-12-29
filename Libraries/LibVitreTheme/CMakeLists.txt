# The default scheme is compiled in, so a theme always exists and its values have one home.
set(default_ini "${PROJECT_SOURCE_DIR}/Base/Res/Schemes/Windows Standard.ini")
file(READ "${default_ini}" VITRE_DEFAULT_THEME)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${default_ini}")
configure_file(DefaultTheme.h.in DefaultTheme.h @ONLY)

add_library(LibVitreTheme STATIC GlassFrame.cpp PictureCache.cpp Skin.cpp StylePainter.cpp Canvas.cpp Color.cpp Theme.cpp)
set_target_properties(LibVitreTheme PROPERTIES OUTPUT_NAME Vitre32Theme)
target_include_directories(LibVitreTheme PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(LibVitreTheme PUBLIC LibVitreCore PRIVATE LibVitreImport)
