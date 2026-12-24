# What the players share. Qt Multimedia is optional.
find_package(Qt6 QUIET COMPONENTS Multimedia MultimediaWidgets)
if(NOT Qt6Multimedia_FOUND OR NOT Qt6MultimediaWidgets_FOUND OR Qt6Multimedia_VERSION VERSION_LESS 6.8)
    message(STATUS "Qt Multimedia 6.8 not found: the Sound Player and Video Player are left out")
    return()
endif()
add_library(LibVitre32Media STATIC JumpSlider.cpp MediaFiles.cpp)
set_target_properties(LibVitre32Media PROPERTIES OUTPUT_NAME Vitre32Media AUTOMOC ON)
target_link_libraries(LibVitre32Media PUBLIC LibVitre32Core Qt6::Widgets Qt6::Multimedia)
