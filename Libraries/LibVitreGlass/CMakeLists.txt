add_library(LibVitreGlass STATIC GlassBars.cpp)
set_target_properties(LibVitreGlass PROPERTIES OUTPUT_NAME Vitre32Glass AUTOMOC ON)
target_link_libraries(LibVitreGlass PUBLIC LibVitreShell Qt6::Widgets PRIVATE LibVitreWayland LibVitreQtTheme)
