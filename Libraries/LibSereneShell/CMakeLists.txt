add_library(LibSereneShell STATIC Launcher.cpp)
set_target_properties(LibSereneShell PROPERTIES OUTPUT_NAME SereneShell AUTOMOC ON)
target_link_libraries(LibSereneShell PUBLIC LibSereneCore Qt6::Widgets)
