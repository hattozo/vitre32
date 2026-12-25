add_library(LibVitreShell STATIC
    Banner.cpp
    HelpMenu.cpp
    IconDelegate.cpp
    IconView.cpp
    Launcher.cpp
    MissingParts.cpp
    OpenWithDialog.cpp
    Places.cpp
    ProgramFile.cpp
    TrashCan.cpp
    Volume.cpp)
set_target_properties(LibVitreShell PROPERTIES OUTPUT_NAME Vitre32Shell AUTOMOC ON)
target_link_libraries(LibVitreShell PUBLIC LibVitreCore LibVitreImport Qt6::Widgets PRIVATE LibVitreQtTheme)
