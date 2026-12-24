function(vitre32_add_test name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "SOURCES;LIBRARIES")
    add_executable(${name} ${arg_SOURCES})
    target_include_directories(${name} PRIVATE "${PROJECT_SOURCE_DIR}/Tests")
    target_link_libraries(${name} PRIVATE ${arg_LIBRARIES})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 60
        ENVIRONMENT "VITRE32_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res")
endfunction()

vitre32_add_test(TestCore SOURCES Core/TestCore.cpp LIBRARIES LibVitre32Core)
vitre32_add_test(TestTheme SOURCES Theme/TestTheme.cpp LIBRARIES LibVitre32Theme)
vitre32_add_test(TestExt SOURCES Ext/TestExt.cpp LIBRARIES LibVitre32Ext)
vitre32_add_test(TestImport SOURCES Import/TestImport.cpp LIBRARIES LibVitre32Import)
# Set VITRE32_TEST_ISO_DIR to a directory with ISOs of Windows.
vitre32_add_test(TestImportIso SOURCES Import/TestImportIso.cpp LIBRARIES LibVitre32Import)
set_tests_properties(TestImportIso PROPERTIES SKIP_RETURN_CODE 77)
vitre32_add_test(TestVT SOURCES VT/TestVT.cpp LIBRARIES LibVitre32VT)
vitre32_add_test(TestCalculator SOURCES Calculator/TestCalculator.cpp "${PROJECT_SOURCE_DIR}/Applications/Calculator/Calculator.cpp" LIBRARIES LibVitre32Core)
target_include_directories(TestCalculator PRIVATE "${PROJECT_SOURCE_DIR}/Applications/Calculator")

find_package(Qt6 REQUIRED COMPONENTS Test)
vitre32_add_test(TestStyle
    SOURCES Style/TestStyle.cpp Style/Gallery.cpp
    LIBRARIES LibVitre32Core Qt6::Widgets Qt6::Test)
set_target_properties(TestStyle PROPERTIES AUTOMOC ON)
add_dependencies(TestStyle Vitre32Style Vitre32PlatformTheme)
set_property(TEST TestStyle APPEND PROPERTY ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen"
    "QT_QPA_PLATFORMTHEME=vitre32"
    "QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")

set(file_manager "${PROJECT_SOURCE_DIR}/Applications/FileManager")
vitre32_add_test(TestFileManager
    SOURCES FileManager/TestFileManager.cpp ${file_manager}/FileModel.cpp ${file_manager}/FileOperation.cpp ${file_manager}/FileTable.cpp
        ${file_manager}/FileTransfer.cpp ${file_manager}/MainWindow.cpp ${file_manager}/PathBar.cpp
        ${file_manager}/PropertiesDialog.cpp ${file_manager}/TrashWindow.cpp
    LIBRARIES LibVitre32Shell LibVitre32QtTheme Qt6::Widgets Qt6::Test)
target_include_directories(TestFileManager PRIVATE "${file_manager}")
set_target_properties(TestFileManager PROPERTIES AUTOMOC ON)
add_dependencies(TestFileManager Vitre32Style Vitre32PlatformTheme)
set_property(TEST TestFileManager APPEND PROPERTY ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen"
    "QT_QPA_PLATFORMTHEME=vitre32"
    "QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")

set(image_viewer "${PROJECT_SOURCE_DIR}/Applications/ImageViewer")
vitre32_add_test(TestImageViewer
    SOURCES ImageViewer/TestImageViewer.cpp ${image_viewer}/ImageView.cpp ${image_viewer}/ViewerWindow.cpp
    LIBRARIES LibVitre32Shell LibVitre32Core Qt6::Widgets Qt6::Test)
target_include_directories(TestImageViewer PRIVATE "${image_viewer}")
set_target_properties(TestImageViewer PROPERTIES AUTOMOC ON)
add_dependencies(TestImageViewer Vitre32Style Vitre32PlatformTheme)
set_property(TEST TestImageViewer APPEND PROPERTY ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen"
    "QT_QPA_PLATFORMTHEME=vitre32"
    "QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")

find_package(Qt6 REQUIRED COMPONENTS Network)
set(system_monitor "${PROJECT_SOURCE_DIR}/Applications/SystemMonitor")
vitre32_add_test(TestSystemMonitor
    SOURCES SystemMonitor/TestSystemMonitor.cpp ${system_monitor}/GraphWidget.cpp ${system_monitor}/MonitorWindow.cpp
        ${system_monitor}/NetworkTab.cpp ${system_monitor}/PerformanceTab.cpp ${system_monitor}/ProcessModel.cpp
        ${system_monitor}/StorageTab.cpp ${system_monitor}/Tabs.h
    LIBRARIES LibVitre32Shell LibVitre32QtTheme Qt6::Network Qt6::Widgets Qt6::Test)
target_include_directories(TestSystemMonitor PRIVATE "${system_monitor}")
set_target_properties(TestSystemMonitor PROPERTIES AUTOMOC ON)
add_dependencies(TestSystemMonitor Vitre32Style Vitre32PlatformTheme)
set_property(TEST TestSystemMonitor APPEND PROPERTY ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen"
    "QT_QPA_PLATFORMTHEME=vitre32"
    "QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")

# The other way to list processes also works on Linux.
vitre32_add_test(TestProcessListPs SOURCES Core/TestProcessListPs.cpp "${PROJECT_SOURCE_DIR}/Libraries/LibVitre32Core/ProcessListPs.cpp")
target_include_directories(TestProcessListPs PRIVATE "${PROJECT_SOURCE_DIR}/Libraries")

add_executable(Gallery Style/GalleryMain.cpp Style/Gallery.cpp)
target_link_libraries(Gallery PRIVATE Qt6::Widgets)
add_dependencies(Gallery Vitre32Style Vitre32PlatformTheme)

# The compositor, tested by a real client that is its session.
pkg_check_modules(TestClientDeps REQUIRED IMPORTED_TARGET wayland-client xkbcommon)
function(vitre32_add_test_client name)
    add_executable(${name} ${ARGN})
    target_include_directories(${name} PRIVATE "${PROJECT_SOURCE_DIR}/Tests")
    target_link_libraries(${name} PRIVATE LibVitre32Core PkgConfig::TestClientDeps)
    # Its listeners leave out events that newer protocol versions added.
    target_compile_options(${name} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wno-missing-field-initializers>)
    foreach(protocol
            "${PROJECT_SOURCE_DIR}/Protocols/Vitre32ShellV1.xml"
            "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/virtual-keyboard-unstable-v1.xml"
            "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/wlr-foreign-toplevel-management-unstable-v1.xml"
            "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/wlr-layer-shell-unstable-v1.xml"
            "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/wlr-screencopy-unstable-v1.xml"
            "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/wlr-virtual-pointer-unstable-v1.xml"
            "${WAYLAND_PROTOCOLS_DIR}/stable/xdg-shell/xdg-shell.xml"
            "${WAYLAND_PROTOCOLS_DIR}/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml")
        vitre32_add_wayland_protocol(${name} CLIENT "${protocol}")
    endforeach()
endfunction()
vitre32_add_test_client(TestWindowServer WindowServer/TestWindowServer.cpp)
vitre32_add_test_client(Screenshot WindowServer/Screenshot.cpp)

add_test(NAME TestWindowServer
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestWindowServer>)

vitre32_add_test_client(TestTaskbar Taskbar/TestTaskbar.cpp)
add_executable(TrayProgram Taskbar/TrayProgram.cpp)
target_link_libraries(TrayProgram PRIVATE Qt6::Widgets)
add_dependencies(TestTaskbar Shot TrayProgram WindowServer SessionManager Desktop Taskbar Vitre32Style Vitre32PlatformTheme)
add_test(NAME TestTaskbar
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestTaskbar> $<TARGET_FILE:SessionManager> $<TARGET_FILE:TrayProgram>)
set_tests_properties(TestTaskbar PROPERTIES TIMEOUT 90
    ENVIRONMENT "VITRE32_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")
set_tests_properties(TestWindowServer PROPERTIES TIMEOUT 90
    ENVIRONMENT "VITRE32_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res")

vitre32_add_test_client(TestNotifications Notifications/TestNotifications.cpp)
add_dependencies(TestNotifications Notifications WindowServer Vitre32Style Vitre32PlatformTheme)
add_test(NAME TestNotifications
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> dbus-run-session -- $<TARGET_FILE:TestNotifications> $<TARGET_FILE:Notifications>)
set_tests_properties(TestNotifications PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77
    ENVIRONMENT "VITRE32_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORM=wayland;QT_QPA_PLATFORMTHEME=vitre32;QT_FORCE_STDERR_LOGGING=1")

vitre32_add_test_client(TestLockScreen LockScreen/TestLockScreen.cpp)
add_dependencies(TestLockScreen LockScreen WindowServer Vitre32Style Vitre32PlatformTheme)
add_test(NAME TestLockScreen
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestLockScreen> $<TARGET_FILE:LockScreen>)
set_tests_properties(TestLockScreen PROPERTIES TIMEOUT 90
    ENVIRONMENT "VITRE32_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORM=wayland;QT_QPA_PLATFORMTHEME=vitre32")
# Every screen needs a surface of its own.
add_test(NAME TestLockScreenTwoScreens
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestLockScreen> $<TARGET_FILE:LockScreen>)
set_tests_properties(TestLockScreenTwoScreens PROPERTIES TIMEOUT 90
    ENVIRONMENT "VITRE32_TEST_SCREENS=2;VITRE32_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORM=wayland;QT_QPA_PLATFORMTHEME=vitre32")

set(display_settings "${PROJECT_SOURCE_DIR}/Applications/DisplaySettings")
add_executable(TestDisplaySettings DisplaySettings/TestDisplaySettings.cpp ${display_settings}/Tabs.h ${display_settings}/ThemePreview.h
    ${display_settings}/BackgroundTab.cpp ${display_settings}/EffectsTab.cpp ${display_settings}/FontsTab.cpp ${display_settings}/MonitorPicture.cpp
    ${display_settings}/MonitorTab.cpp ${display_settings}/ThemesTab.cpp ${display_settings}/WorkspacesTab.cpp
    "${PROJECT_SOURCE_DIR}/Applications/ClockSettings/ClockTab.cpp"
    "${PROJECT_SOURCE_DIR}/Applications/TaskbarSettings/StartButtonTab.cpp")
target_include_directories(TestDisplaySettings PRIVATE "${display_settings}" "${PROJECT_SOURCE_DIR}/Applications/ClockSettings"
    "${PROJECT_SOURCE_DIR}/Applications/TaskbarSettings")
target_link_libraries(TestDisplaySettings PRIVATE LibVitre32Settings LibVitre32Wayland LibVitre32QtTheme LibVitre32Font Qt6::Widgets Qt6::Test)
set_target_properties(TestDisplaySettings PROPERTIES AUTOMOC ON)
add_dependencies(TestDisplaySettings WindowServer Vitre32Style Vitre32PlatformTheme)
add_test(NAME TestDisplaySettings
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestDisplaySettings>)
set_tests_properties(TestDisplaySettings PROPERTIES TIMEOUT 60
    ENVIRONMENT "VITRE32_TEST_SCREENS=2;VITRE32_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORM=wayland;QT_QPA_PLATFORMTHEME=vitre32;QT_FORCE_STDERR_LOGGING=1")

set(terminal "${PROJECT_SOURCE_DIR}/Applications/Terminal")
add_executable(TestTerminal Terminal/TestTerminal.cpp ${terminal}/ColorScheme.cpp ${terminal}/Glyphs.cpp ${terminal}/MainWindow.cpp
    ${terminal}/SettingsTabs.cpp ${terminal}/TerminalSettings.cpp ${terminal}/TerminalView.cpp)
target_include_directories(TestTerminal PRIVATE "${terminal}")
target_link_libraries(TestTerminal PRIVATE LibVitre32VT LibVitre32Settings LibVitre32Shell LibVitre32QtTheme Qt6::Widgets Qt6::Test)
set_target_properties(TestTerminal PROPERTIES AUTOMOC ON)
add_dependencies(TestTerminal WindowServer Vitre32Style Vitre32PlatformTheme)
add_test(NAME TestTerminal
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestTerminal>)
set_tests_properties(TestTerminal PROPERTIES TIMEOUT 60
    ENVIRONMENT "VITRE32_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORM=wayland;QT_QPA_PLATFORMTHEME=vitre32;QT_FORCE_STDERR_LOGGING=1")

add_executable(TestShot Shot/TestShot.cpp)
target_link_libraries(TestShot PRIVATE Qt6::Widgets Qt6::Test)
set_target_properties(TestShot PROPERTIES AUTOMOC ON)
add_dependencies(TestShot Shot WindowServer Vitre32Style Vitre32PlatformTheme)
add_test(NAME TestShot
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> "${CMAKE_COMMAND}" -E env "VITRE32_SHOT=$<TARGET_FILE:Shot>" $<TARGET_FILE:TestShot>)
set_tests_properties(TestShot PROPERTIES TIMEOUT 60
    ENVIRONMENT "VITRE32_TEST_SCREENS=2;VITRE32_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORM=wayland;QT_QPA_PLATFORMTHEME=vitre32;QT_FORCE_STDERR_LOGGING=1")

pkg_check_modules(TestXcb REQUIRED IMPORTED_TARGET xcb)
vitre32_add_test_client(TestXwayland WindowServer/TestXwayland.cpp)
target_link_libraries(TestXwayland PRIVATE PkgConfig::TestXcb)
add_test(NAME TestXwayland
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestXwayland>)
set_tests_properties(TestXwayland PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77
    ENVIRONMENT "VITRE32_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res")

# The portal is not built without PipeWire.
find_program(PYTHON3 python3)
if(TARGET Portal AND PYTHON3)
    add_test(NAME TestPortal
        COMMAND "${PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/Portal/TestPortal.py" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
            "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh")
    set_tests_properties(TestPortal PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77
        ENVIRONMENT "VITRE32_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORMTHEME=vitre32")
endif()

if(PYTHON3)
    add_test(NAME TestSessionManager
        COMMAND "${PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/SessionManager/TestSessionManager.py" "${PROJECT_SOURCE_DIR}/Run.sh"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}" "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh")
    set_tests_properties(TestSessionManager PROPERTIES TIMEOUT 90
        ENVIRONMENT "VITRE32_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")
endif()

# Graphics drivers give images in other formats than software rendering does.
foreach(name TestShot TestTaskbar TestPortal)
    if(NOT TEST ${name})
        continue()
    endif()
    get_test_property(${name} ENVIRONMENT environment)
    if(name STREQUAL "TestShot")
        set(command "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh" $<TARGET_FILE:WindowServer>
            "${CMAKE_COMMAND}" -E env "VITRE32_SHOT=$<TARGET_FILE:Shot>" $<TARGET_FILE:TestShot>)
    elseif(name STREQUAL "TestTaskbar")
        set(command "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh" $<TARGET_FILE:WindowServer>
            $<TARGET_FILE:TestTaskbar> $<TARGET_FILE:SessionManager> $<TARGET_FILE:TrayProgram>)
    else()
        set(command "${PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/Portal/TestPortal.py" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
            "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh")
    endif()
    add_test(NAME ${name}Gpu COMMAND ${command})
    set_tests_properties(${name}Gpu PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77
        ENVIRONMENT "${environment};VITRE32_TEST_RENDERER=gles2")
endforeach()
