add_library(LibVitre32Shell STATIC
    HelpMenu.cpp
    IconDelegate.cpp
    IconView.cpp
    Launcher.cpp
    OpenWithDialog.cpp
    Sound.cpp
    TrashCan.cpp)
set_target_properties(LibVitre32Shell PROPERTIES OUTPUT_NAME Vitre32Shell AUTOMOC ON)
target_link_libraries(LibVitre32Shell PUBLIC LibVitre32Core Qt6::Widgets PRIVATE LibVitre32QtTheme)
