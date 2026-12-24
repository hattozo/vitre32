# Shared, not static: the style and the platform theme are separate plugins in
# one process, and must see the same ThemeWatcher.
add_library(LibSereneQtTheme SHARED QtCanvas.cpp QtTheme.cpp ThemeWatcher.cpp WindowPainter.cpp)
set_target_properties(LibSereneQtTheme PROPERTIES
    OUTPUT_NAME SereneQtTheme
    AUTOMOC ON
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR})
target_link_libraries(LibSereneQtTheme PUBLIC LibSereneTheme Qt6::Gui PRIVATE LibSereneFont)
install(TARGETS LibSereneQtTheme LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" NAMELINK_SKIP)
