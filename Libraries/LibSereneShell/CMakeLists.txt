add_library(LibSereneShell STATIC
    HelpMenu.cpp
    IconDelegate.cpp
    IconView.cpp
    Launcher.cpp
    OpenWithDialog.cpp
    Sound.cpp
    TrashCan.cpp)
set_target_properties(LibSereneShell PROPERTIES OUTPUT_NAME SereneShell AUTOMOC ON)
target_link_libraries(LibSereneShell PUBLIC LibSereneCore Qt6::Widgets PRIVATE LibSereneQtTheme)
