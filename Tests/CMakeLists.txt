function(serene_add_test name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "SOURCES;LIBRARIES")
    add_executable(${name} ${arg_SOURCES})
    target_include_directories(${name} PRIVATE "${PROJECT_SOURCE_DIR}/Tests")
    target_link_libraries(${name} PRIVATE ${arg_LIBRARIES})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 60
        ENVIRONMENT "SERENE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res")
endfunction()

serene_add_test(TestCore SOURCES Core/TestCore.cpp LIBRARIES LibSereneCore)
serene_add_test(TestTheme SOURCES Theme/TestTheme.cpp LIBRARIES LibSereneTheme)
serene_add_test(TestExt SOURCES Ext/TestExt.cpp LIBRARIES LibSereneExt)

find_package(Qt6 REQUIRED COMPONENTS Test)
serene_add_test(TestStyle
    SOURCES Style/TestStyle.cpp Style/Gallery.cpp
    LIBRARIES LibSereneCore Qt6::Widgets Qt6::Test)
set_target_properties(TestStyle PROPERTIES AUTOMOC ON)
add_dependencies(TestStyle SereneStyle SerenePlatformTheme)
set_property(TEST TestStyle APPEND PROPERTY ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen"
    "QT_QPA_PLATFORMTHEME=serene"
    "QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")

add_executable(Gallery Style/GalleryMain.cpp Style/Gallery.cpp)
target_link_libraries(Gallery PRIVATE Qt6::Widgets)
add_dependencies(Gallery SereneStyle SerenePlatformTheme)
