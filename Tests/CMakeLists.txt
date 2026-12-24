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

# The compositor, tested by a real client that is its session.
pkg_check_modules(TestClientDeps REQUIRED IMPORTED_TARGET wayland-client xkbcommon)
function(serene_add_test_client name)
    add_executable(${name} ${ARGN})
    target_include_directories(${name} PRIVATE "${PROJECT_SOURCE_DIR}/Tests")
    target_link_libraries(${name} PRIVATE LibSereneCore PkgConfig::TestClientDeps)
    # Its listeners leave out events that newer protocol versions added.
    target_compile_options(${name} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wno-missing-field-initializers>)
    foreach(protocol
            "${PROJECT_SOURCE_DIR}/Protocols/SereneShellV1.xml"
            "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/virtual-keyboard-unstable-v1.xml"
            "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/wlr-foreign-toplevel-management-unstable-v1.xml"
            "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/wlr-layer-shell-unstable-v1.xml"
            "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/wlr-screencopy-unstable-v1.xml"
            "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/wlr-virtual-pointer-unstable-v1.xml"
            "${WAYLAND_PROTOCOLS_DIR}/stable/xdg-shell/xdg-shell.xml"
            "${WAYLAND_PROTOCOLS_DIR}/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml")
        serene_add_wayland_protocol(${name} CLIENT "${protocol}")
    endforeach()
endfunction()
serene_add_test_client(TestWindowServer WindowServer/TestWindowServer.cpp)
serene_add_test_client(Screenshot WindowServer/Screenshot.cpp)

add_test(NAME TestWindowServer
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestWindowServer>)

serene_add_test_client(TestTaskbar Taskbar/TestTaskbar.cpp)
add_dependencies(TestTaskbar WindowServer SessionManager Desktop Taskbar SereneStyle SerenePlatformTheme)
add_test(NAME TestTaskbar
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestTaskbar> $<TARGET_FILE:SessionManager>)
set_tests_properties(TestTaskbar PROPERTIES TIMEOUT 90
    ENVIRONMENT "SERENE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")
set_tests_properties(TestWindowServer PROPERTIES TIMEOUT 90
    ENVIRONMENT "SERENE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res")

pkg_check_modules(TestXcb REQUIRED IMPORTED_TARGET xcb)
serene_add_test_client(TestXwayland WindowServer/TestXwayland.cpp)
target_link_libraries(TestXwayland PRIVATE PkgConfig::TestXcb)
add_test(NAME TestXwayland
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestXwayland>)
set_tests_properties(TestXwayland PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77
    ENVIRONMENT "SERENE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res")
