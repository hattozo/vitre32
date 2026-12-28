# What Explorer of Windows Vista and 7 is made of, also for the file dialog of all programs
add_library(LibVitreExplorer STATIC
    CheckBoxes.cpp
    DialogFrame.cpp
    FileTable.cpp
    GroupedFiles.cpp
    LibraryBar.cpp
    Favorites.cpp
    LibraryLocations.cpp
    SearchResults.cpp
    VistaBars.cpp
    VistaViews.cpp)
set_target_properties(LibVitreExplorer PROPERTIES OUTPUT_NAME Vitre32Explorer AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
target_include_directories(LibVitreExplorer INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(LibVitreExplorer PUBLIC LibVitreShell LibVitreWayland LibVitreQtTheme Qt6::Widgets)
