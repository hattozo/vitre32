# The screen savers. They draw without a graphics card, so that they also work on a
# locked screen and as a small preview.
find_package(Qt6 REQUIRED COMPONENTS Widgets)
add_library(LibVitreSavers STATIC Flat.cpp Maze.cpp Raster.cpp Saver.cpp SaverSettings.cpp SaverWidget.cpp Solid.cpp)
set_target_properties(LibVitreSavers PROPERTIES OUTPUT_NAME Vitre32Savers AUTOMOC ON)
target_link_libraries(LibVitreSavers PUBLIC LibVitreCore Qt6::Widgets PRIVATE LibVitreQtTheme)
