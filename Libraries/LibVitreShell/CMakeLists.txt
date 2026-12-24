add_library(LibVitreShell STATIC
    HelpMenu.cpp
    IconDelegate.cpp
    IconView.cpp
    Launcher.cpp
    OpenWithDialog.cpp
    Sound.cpp
    TrashCan.cpp)
set_target_properties(LibVitreShell PROPERTIES OUTPUT_NAME Vitre32Shell AUTOMOC ON)
target_link_libraries(LibVitreShell PUBLIC LibVitreCore Qt6::Widgets PRIVATE LibVitreQtTheme)
