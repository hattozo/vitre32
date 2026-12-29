# Shared, not static: the style and the platform theme are separate plugins in
# one process, and must see the same ThemeWatcher.
add_library(LibVitreQtTheme SHARED QtCanvas.cpp LanguageTexts.cpp QtTheme.cpp SmallButtons.cpp SoftText.cpp ThemeWatcher.cpp WindowPainter.cpp)
set_target_properties(LibVitreQtTheme PROPERTIES
    OUTPUT_NAME Vitre32QtTheme
    AUTOMOC ON
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR})
target_link_libraries(LibVitreQtTheme PUBLIC LibVitreTheme Qt6::Gui PRIVATE LibVitreFont)
install(TARGETS LibVitreQtTheme LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" NAMELINK_SKIP)
