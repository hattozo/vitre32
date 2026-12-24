# What the players share. Qt Multimedia is optional.
find_package(Qt6 QUIET COMPONENTS Multimedia MultimediaWidgets)
if(NOT Qt6Multimedia_FOUND OR NOT Qt6MultimediaWidgets_FOUND OR Qt6Multimedia_VERSION VERSION_LESS 6.8)
    message(STATUS "Qt Multimedia 6.8 not found: the Sound Player and Video Player are left out")
    return()
endif()
add_library(LibSereneMedia STATIC JumpSlider.cpp MediaFiles.cpp)
set_target_properties(LibSereneMedia PROPERTIES OUTPUT_NAME SereneMedia AUTOMOC ON)
target_link_libraries(LibSereneMedia PUBLIC LibSereneCore Qt6::Widgets Qt6::Multimedia)
