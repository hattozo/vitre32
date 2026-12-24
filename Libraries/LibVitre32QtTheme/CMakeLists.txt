# Shared, not static: the style and the platform theme are separate plugins in
# one process, and must see the same ThemeWatcher.
add_library(LibVitre32QtTheme SHARED QtCanvas.cpp QtTheme.cpp ThemeWatcher.cpp WindowPainter.cpp)
set_target_properties(LibVitre32QtTheme PROPERTIES
    OUTPUT_NAME Vitre32QtTheme
    AUTOMOC ON
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR})
target_link_libraries(LibVitre32QtTheme PUBLIC LibVitre32Theme Qt6::Gui PRIVATE LibVitre32Font)
install(TARGETS LibVitre32QtTheme LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" NAMELINK_SKIP)
