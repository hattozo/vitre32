add_library(LibVitreShell STATIC
    Banner.cpp
    HelpMenu.cpp
    IconDelegate.cpp
    IconView.cpp
    Launcher.cpp
    OpenWithDialog.cpp
    TrashCan.cpp
    Volume.cpp)
set_target_properties(LibVitreShell PROPERTIES OUTPUT_NAME Vitre32Shell AUTOMOC ON)
target_link_libraries(LibVitreShell PUBLIC LibVitreCore Qt6::Widgets PRIVATE LibVitreQtTheme)
