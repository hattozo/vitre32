function(vitre_add_test name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "SOURCES;LIBRARIES")
    add_executable(${name} ${arg_SOURCES})
    target_include_directories(${name} PRIVATE "${PROJECT_SOURCE_DIR}/Tests")
    target_link_libraries(${name} PRIVATE ${arg_LIBRARIES})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 60
        # No test may read all disks, or talk to the index of the session around it.
        # nor follow the policies of the computer that it runs on.
        # The installed style would not fit the libraries of this build.
        ENVIRONMENT "QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;VITRE_TEST_POLICIES=${CMAKE_CURRENT_BINARY_DIR}/${name}Policies.ini;VITRE_NO_INDEX=1;VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;VITRE_TEST_DATA=${CMAKE_CURRENT_SOURCE_DIR}/Data/Vitre32")
endfunction()

vitre_add_test(TestCore SOURCES Core/TestCore.cpp LIBRARIES LibVitreCore)
vitre_add_test(TestLanguage SOURCES Core/TestLanguage.cpp LIBRARIES LibVitreCore)
target_compile_definitions(TestLanguage PRIVATE VITRE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
vitre_add_test(TestTheme SOURCES Theme/TestTheme.cpp LIBRARIES LibVitreTheme)
vitre_add_test(TestBackup SOURCES Backup/TestBackup.cpp LIBRARIES LibVitreBackup)
vitre_add_test(TestIndex SOURCES Index/TestIndex.cpp LIBRARIES LibVitreIndex)
vitre_add_test(TestExt SOURCES Ext/TestExt.cpp LIBRARIES LibVitreExt)
vitre_add_test(TestImport SOURCES Import/TestImport.cpp LIBRARIES LibVitreImport LibVitreTheme)
# Set VITRE_TEST_ISO_DIR to a directory with ISOs of Windows.
vitre_add_test(TestImportIso SOURCES Import/TestImportIso.cpp LIBRARIES LibVitreImport)
set_tests_properties(TestImportIso PROPERTIES SKIP_RETURN_CODE 77)
set(wine_style "${PROJECT_SOURCE_DIR}/Services/WineStyle")
vitre_add_test(TestWineStyle SOURCES WineStyle/TestWineStyle.cpp ${wine_style}/OwnWine.cpp ${wine_style}/Prefix.cpp ${wine_style}/Registry.cpp LIBRARIES LibVitreImport LibVitreTheme)
target_include_directories(TestWineStyle PRIVATE "${wine_style}")
vitre_add_test(TestVT SOURCES VT/TestVT.cpp LIBRARIES LibVitreVT)
vitre_add_test(TestCalculator SOURCES Calculator/TestCalculator.cpp "${PROJECT_SOURCE_DIR}/Applications/Calculator/Calculator.cpp" "${PROJECT_SOURCE_DIR}/Applications/Calculator/SevenEngine.cpp" LIBRARIES LibVitreCore)
target_include_directories(TestCalculator PRIVATE "${PROJECT_SOURCE_DIR}/Applications/Calculator")

if(TARGET LogonManager)
    vitre_add_test(TestLogonManager SOURCES LogonManager/TestLogonManager.cpp LIBRARIES LibVitreCore)
    target_compile_definitions(TestLogonManager PRIVATE VITRE_LOGON_MANAGER="$<TARGET_FILE:LogonManager>")
    add_dependencies(TestLogonManager LogonManager)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME TestConfigureSystem COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/Login/TestConfigureSystem.sh" "${PROJECT_SOURCE_DIR}/Services/Login")
    add_test(NAME TestKernelMessages COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/Login/TestKernelMessages.sh" "${PROJECT_SOURCE_DIR}/Services/Login/KernelMessages")
    add_test(NAME TestChangeMounts COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/Login/TestChangeMounts.sh" "${PROJECT_SOURCE_DIR}/Services/Login/ChangeMounts")
endif()
if(TARGET BootScenes)
    vitre_add_test(TestBootScreen SOURCES BootScreen/TestBootScreen.cpp LIBRARIES BootScenes)
endif()
if(TARGET RecoveryWindows)
    vitre_add_test(TestRecovery SOURCES Recovery/TestRecovery.cpp LIBRARIES RecoveryWindows)
    add_test(NAME TestImageTools COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/Recovery/TestImageTools.sh" "${PROJECT_SOURCE_DIR}")
    add_test(NAME TestRecoveryTools COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/Recovery/TestRecoveryTools.sh" "${PROJECT_SOURCE_DIR}/Services/Recovery/RecoveryTools")
endif()

find_package(Qt6 REQUIRED COMPONENTS Test)
vitre_add_test(TestStyle
    SOURCES Style/TestStyle.cpp Style/Gallery.cpp
    LIBRARIES LibVitreCore Qt6::Widgets Qt6::Test)
set_target_properties(TestStyle PROPERTIES AUTOMOC ON)
add_dependencies(TestStyle VitreStyle VitrePlatformTheme)
set_property(TEST TestStyle APPEND PROPERTY ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen"
    "QT_QPA_PLATFORMTHEME=vitre32"
    "QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")

set(file_manager "${PROJECT_SOURCE_DIR}/Applications/FileManager")
vitre_add_test(TestFileManager
    SOURCES FileManager/TestFileManager.cpp ${file_manager}/Arrangements.cpp ${CMAKE_SOURCE_DIR}/Applications/MediaPlayer/Tags.cpp ${file_manager}/ArchiveOperation.cpp ${file_manager}/DiscImage.cpp ${file_manager}/Drives.cpp ${file_manager}/FileOperation.cpp ${file_manager}/FileTiles.cpp ${file_manager}/FilmPreview.cpp ${file_manager}/ControlPages.cpp ${file_manager}/HeaderFilm.cpp ${file_manager}/VistaDialogs.cpp ${file_manager}/MainWindowVista.cpp
        ${file_manager}/FileTransfer.cpp ${file_manager}/FolderOptions.cpp ${file_manager}/InfoPanel.cpp ${file_manager}/UndoHistory.cpp ${file_manager}/MainWindow.cpp ${file_manager}/AddressBar.cpp ${file_manager}/FolderTree.cpp
        ${file_manager}/PropertiesDialog.cpp ${file_manager}/Figure.cpp ${file_manager}/SearchCompanion.cpp ${file_manager}/SearchWindow.cpp ${file_manager}/SettingsPages.cpp ${file_manager}/AccessPages.cpp ${file_manager}/AccountPages.cpp ${file_manager}/ActionPages.cpp ${file_manager}/BackupPages.cpp ${file_manager}/DefaultPages.cpp ${file_manager}/DisplayPages.cpp ${file_manager}/LibraryPages.cpp ${file_manager}/PlacePages.cpp ${file_manager}/FontPages.cpp ${file_manager}/CategoryPage.cpp ${file_manager}/PanelCategories.cpp ${file_manager}/ShellStyle.cpp ${file_manager}/TaskPane.cpp ${file_manager}/ThemeCover.cpp ${file_manager}/TileView.cpp ${file_manager}/TrashView.cpp
    LIBRARIES LibVitreBackup LibVitreExplorer LibVitreCapture LibVitreSettings LibVitreShell LibVitreWayland LibVitreQtTheme Qt6::DBus Qt6::Network Qt6::Widgets Qt6::Test)
target_include_directories(TestFileManager PRIVATE "${file_manager}")
set_target_properties(TestFileManager PROPERTIES AUTOMOC ON)
add_dependencies(TestFileManager VitreStyle VitrePlatformTheme RootFiles)
set_property(TEST TestFileManager APPEND PROPERTY ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen"
    "QT_QPA_PLATFORMTHEME=vitre32"
    "QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")
# The same with a style that has what Explorer of Windows Vista needs
add_test(NAME TestFileManagerVista COMMAND TestFileManager VistaWindow CheckBoxesSelect KeepsFavorites VistaSearch VistaCopies DialogOfVista LongNamesStayNarrow fileDialogOpens fileDialogSaves)
set_tests_properties(TestFileManagerVista PROPERTIES TIMEOUT 60
    ENVIRONMENT "VITRE_RES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/Data/Vitre32;VITRE_TEST_IMPORT=${CMAKE_CURRENT_SOURCE_DIR}/Data/Imported;VITRE_SCHEME=Plain Glass;QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORMTHEME=vitre32;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")
add_test(NAME TestFileManagerSeven COMMAND TestFileManager VistaWindow KeepsFavorites LibraryWindow PagesOpenOnce RemembersItsSize DialogOfVista fileDialogOpens fileDialogSaves)
set_tests_properties(TestFileManagerSeven PROPERTIES TIMEOUT 60
    ENVIRONMENT "VITRE_RES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/Data/Vitre32;VITRE_TEST_EDITION=7;VITRE_TEST_IMPORT=${CMAKE_CURRENT_SOURCE_DIR}/Data/Imported;VITRE_SCHEME=Plain Glass;QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORMTHEME=vitre32;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")

# Windows XP with a classic scheme, which needs no style: its bars, panes and views
add_test(NAME TestFileManagerXp COMMAND TestFileManager)
set_tests_properties(TestFileManagerXp PROPERTIES TIMEOUT 90
    ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;VITRE_TEST_EDITION=XP;VITRE_TEST_IMPORT=${CMAKE_CURRENT_SOURCE_DIR}/Data/Imported;VITRE_SCHEME=Windows Standard;QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORMTHEME=vitre32;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")

find_package(Qt6 REQUIRED COMPONENTS PrintSupport)
set(notepad "${PROJECT_SOURCE_DIR}/Applications/Notepad")
vitre_add_test(TestNotepad SOURCES Notepad/TestNotepad.cpp ${notepad}/NotepadWindow.cpp ${notepad}/SearchDialog.cpp ${notepad}/TextFile.cpp
    LIBRARIES LibVitreShell LibVitreQtTheme Qt6::PrintSupport Qt6::Widgets Qt6::Test)
target_include_directories(TestNotepad PRIVATE "${notepad}")
set_target_properties(TestNotepad PROPERTIES AUTOMOC ON)
set_property(TEST TestNotepad APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

find_package(Qt6 REQUIRED COMPONENTS Network)
set(login "${PROJECT_SOURCE_DIR}/Services/Login")
vitre_add_test(TestLogin SOURCES Login/TestLogin.cpp ${login}/LogonClient.cpp ${login}/LoginWindow.cpp ${login}/WelcomeWindow.cpp ${login}/VistaWindow.cpp ${login}/OrbWindow.cpp ${login}/Sessions.cpp
    LIBRARIES LibVitreShell LibVitreWayland LibVitreQtTheme Qt6::DBus Qt6::Widgets Qt6::Test)
target_include_directories(TestLogin PRIVATE "${login}")
set_target_properties(TestLogin PROPERTIES AUTOMOC ON)
set_property(TEST TestLogin APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

set(taskbar "${PROJECT_SOURCE_DIR}/Services/Taskbar")
vitre_add_test(TestPassword SOURCES Taskbar/TestPassword.cpp LIBRARIES LibVitreShell Qt6::Widgets Qt6::Test)
target_include_directories(TestPassword PRIVATE "${taskbar}")
set_target_properties(TestPassword PROPERTIES AUTOMOC ON)
set_property(TEST TestPassword APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
vitre_add_test(TestAudioDevices SOURCES SoundSettings/TestAudioDevices.cpp "${PROJECT_SOURCE_DIR}/Applications/SoundSettings/AudioDevices.cpp" LIBRARIES LibVitreCore Qt6::Gui Qt6::Test)
target_include_directories(TestAudioDevices PRIVATE "${PROJECT_SOURCE_DIR}/Applications/SoundSettings")
set_target_properties(TestAudioDevices PROPERTIES AUTOMOC ON)
vitre_add_test(TestStartSound SOURCES StartSound/TestStartSound.cpp LIBRARIES LibVitreShell Qt6::Widgets Qt6::Test)
set_target_properties(TestStartSound PROPERTIES AUTOMOC ON)
set_property(TEST TestStartSound APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
vitre_add_test(TestPower SOURCES Power/TestPower.cpp LIBRARIES LibVitreShell Qt6::Widgets Qt6::Test)
set_target_properties(TestPower PROPERTIES AUTOMOC ON)
set_property(TEST TestPower APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

set(package_manager "${PROJECT_SOURCE_DIR}/Applications/PackageManager")
vitre_add_test(TestPackageManager SOURCES PackageManager/TestPackageManager.cpp ${package_manager}/Backend.cpp ${package_manager}/ChangeDialog.cpp
        ${package_manager}/PackageModel.cpp ${package_manager}/PackageWindow.cpp
        ${package_manager}/Repositories.cpp ${package_manager}/RepositoryDialog.cpp
    LIBRARIES LibVitreShell LibVitreQtTheme Qt6::Widgets Qt6::Test)
target_include_directories(TestPackageManager PRIVATE "${package_manager}")
set_target_properties(TestPackageManager PROPERTIES AUTOMOC ON)
set_property(TEST TestPackageManager APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

set(setup "${PROJECT_SOURCE_DIR}/Applications/Setup")
vitre_add_test(TestSetup SOURCES Setup/TestSetup.cpp ${setup}/SetupWizard.cpp LIBRARIES LibVitreImport LibVitreShell LibVitreTheme Qt6::DBus Qt6::Widgets Qt6::Test)
target_include_directories(TestSetup PRIVATE "${setup}")
set_target_properties(TestSetup PROPERTIES AUTOMOC ON)
set_property(TEST TestSetup APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

set(wordpad "${PROJECT_SOURCE_DIR}/Applications/WordPad")
vitre_add_test(TestWordPad SOURCES WordPad/TestWordPad.cpp ${wordpad}/RichText.cpp ${wordpad}/WordPadSeven.cpp ${wordpad}/WordPadWindow.cpp ${wordpad}/WordRibbon.cpp
    LIBRARIES LibVitreShell LibVitreQtTheme Qt6::PrintSupport Qt6::Widgets Qt6::Test)
target_include_directories(TestWordPad PRIVATE "${wordpad}")
set_target_properties(TestWordPad PROPERTIES AUTOMOC ON)
set_property(TEST TestWordPad APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

set(paint "${PROJECT_SOURCE_DIR}/Applications/Paint")
vitre_add_test(TestPaint SOURCES Paint/TestPaint.cpp ${paint}/PaintCanvas.cpp ${paint}/Dialogs.cpp ${paint}/Drawing.cpp ${paint}/PaintWindow.cpp ${paint}/Ribbon.cpp ${paint}/ToolBox.cpp
    LIBRARIES LibVitreShell LibVitreQtTheme Qt6::PrintSupport Qt6::Widgets Qt6::Test)
target_include_directories(TestPaint PRIVATE "${paint}")
set_target_properties(TestPaint PROPERTIES AUTOMOC ON)
set_property(TEST TestPaint APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

vitre_add_test(TestBrightness SOURCES Power/TestBrightness.cpp LIBRARIES LibVitreShell Qt6::Test)
set_target_properties(TestBrightness PROPERTIES AUTOMOC ON)

set(media_player "${PROJECT_SOURCE_DIR}/Applications/MediaPlayer")
vitre_add_test(TestMidi SOURCES MediaPlayer/TestMidi.cpp ${media_player}/MidiFile.cpp ${media_player}/Tags.cpp "${PROJECT_SOURCE_DIR}/Libraries/LibVitreMedia/AudioDisc.cpp" LIBRARIES LibVitreShell Qt6::Test)
target_include_directories(TestMidi PRIVATE "${media_player}")
set_target_properties(TestMidi PROPERTIES AUTOMOC ON)

set(image_viewer "${PROJECT_SOURCE_DIR}/Applications/ImageViewer")
vitre_add_test(TestImageViewer
    SOURCES ImageViewer/TestImageViewer.cpp ${image_viewer}/ImageView.cpp ${image_viewer}/PhotoFoot.cpp ${image_viewer}/ViewerWindow.cpp
    LIBRARIES LibVitreExplorer LibVitreGlass LibVitreShell LibVitreCore Qt6::PrintSupport Qt6::Widgets Qt6::Test)
target_include_directories(TestImageViewer PRIVATE "${image_viewer}")
set_target_properties(TestImageViewer PROPERTIES AUTOMOC ON)
add_dependencies(TestImageViewer VitreStyle VitrePlatformTheme)
set_property(TEST TestImageViewer APPEND PROPERTY ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen"
    "QT_QPA_PLATFORMTHEME=vitre32"
    "QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")

find_package(Qt6 REQUIRED COMPONENTS Network)
set(system_monitor "${PROJECT_SOURCE_DIR}/Applications/SystemMonitor")
vitre_add_test(TestSystemMonitor
    SOURCES SystemMonitor/TestSystemMonitor.cpp ${system_monitor}/GraphWidget.cpp ${system_monitor}/MonitorWindow.cpp ${system_monitor}/Priority.cpp
        ${system_monitor}/NetworkTab.cpp ${system_monitor}/NetworkingTab.cpp ${system_monitor}/PerformanceTab.cpp ${system_monitor}/ProcessModel.cpp
        ${system_monitor}/ServicesTab.cpp ${system_monitor}/StorageTab.cpp ${system_monitor}/Tabs.h ${system_monitor}/ApplicationsTab.cpp ${system_monitor}/ProcessTree.cpp ${system_monitor}/ProgramPath.cpp
        "${PROJECT_SOURCE_DIR}/Services/Taskbar/Dialogs.cpp" "${PROJECT_SOURCE_DIR}/Services/Taskbar/EndTask.cpp"
    LIBRARIES LibVitreShell LibVitreWayland LibVitreQtTheme Qt6::DBus Qt6::Network Qt6::Widgets Qt6::Test)
target_include_directories(TestSystemMonitor PRIVATE "${system_monitor}" "${PROJECT_SOURCE_DIR}/Services")
set_target_properties(TestSystemMonitor PROPERTIES AUTOMOC ON)
add_dependencies(TestSystemMonitor VitreStyle VitrePlatformTheme)
set_property(TEST TestSystemMonitor APPEND PROPERTY ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen"
    "QT_QPA_PLATFORMTHEME=vitre32"
    "QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")

# The other way to list processes also works on Linux.
vitre_add_test(TestProcessListPs SOURCES Core/TestProcessListPs.cpp "${PROJECT_SOURCE_DIR}/Libraries/LibVitreCore/ProcessListPs.cpp")
target_include_directories(TestProcessListPs PRIVATE "${PROJECT_SOURCE_DIR}/Libraries")

add_executable(Gallery Style/GalleryMain.cpp Style/Gallery.cpp)
target_link_libraries(Gallery PRIVATE Qt6::Widgets)
add_dependencies(Gallery VitreStyle VitrePlatformTheme)

# The compositor, tested by a real client that is its session.
pkg_check_modules(TestClientDeps REQUIRED IMPORTED_TARGET wayland-client xkbcommon)
function(vitre_add_test_client name)
    add_executable(${name} ${ARGN})
    target_include_directories(${name} PRIVATE "${PROJECT_SOURCE_DIR}/Tests")
    target_link_libraries(${name} PRIVATE LibVitreCore PkgConfig::TestClientDeps)
    # Its listeners leave out events that newer protocol versions added.
    target_compile_options(${name} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wno-missing-field-initializers>)
    foreach(protocol
            "${PROJECT_SOURCE_DIR}/Protocols/VitreShellV1.xml"
            "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/virtual-keyboard-unstable-v1.xml"
            "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/wlr-foreign-toplevel-management-unstable-v1.xml"
            "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/wlr-layer-shell-unstable-v1.xml"
            "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/wlr-screencopy-unstable-v1.xml"
            "${PROJECT_SOURCE_DIR}/Protocols/ThirdParty/wlr-virtual-pointer-unstable-v1.xml"
            "${WAYLAND_PROTOCOLS_DIR}/stable/xdg-shell/xdg-shell.xml"
            "${WAYLAND_PROTOCOLS_DIR}/staging/cursor-shape/cursor-shape-v1.xml"
            "${WAYLAND_PROTOCOLS_DIR}/stable/tablet/tablet-v2.xml" # which that one refers to
            "${WAYLAND_PROTOCOLS_DIR}/unstable/pointer-constraints/pointer-constraints-unstable-v1.xml"
            "${WAYLAND_PROTOCOLS_DIR}/unstable/idle-inhibit/idle-inhibit-unstable-v1.xml"
            "${WAYLAND_PROTOCOLS_DIR}/unstable/relative-pointer/relative-pointer-unstable-v1.xml"
            "${WAYLAND_PROTOCOLS_DIR}/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml")
        vitre_add_wayland_protocol(${name} CLIENT "${protocol}")
    endforeach()
endfunction()
vitre_add_test_client(TestWindowServer WindowServer/TestWindowServer.cpp)
vitre_add_test_client(Screenshot WindowServer/Screenshot.cpp)

vitre_add_test_client(TestPenFeel WindowServer/TestPenFeel.cpp)
foreach(part 1 2 3 4)
    add_test(NAME TestPenFeel${part}
        COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
            $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestPenFeel>)
    set_tests_properties(TestPenFeel${part} PROPERTIES TIMEOUT 120
        ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;VITRE_TEST_NO_PROGRAMS=1;VITRE_TEST_TABLET=tablet;VITRE_TEST_PART=${part}")
endforeach()

# In a directory of its own, as pens are only mice for the programs of the desktop
vitre_add_test_client(TestTablets WindowServer/TestTablets.cpp)
set_target_properties(TestTablets PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/Tests/Bin")
add_test(NAME TestTablets
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestTablets>)
set_tests_properties(TestTablets PROPERTIES TIMEOUT 90
    ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;VITRE_TEST_NO_PROGRAMS=1;VITRE_TEST_TABLET=tablet")

add_test(NAME TestWindowServer
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestWindowServer>)

# The compositor also draws the scene itself, where there is glass. Here it does
# that with everything, and compares each picture with a complete one.
vitre_add_test_client(TestGlass WindowServer/TestGlass.cpp)
add_test(NAME TestSceneRenderer
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestWindowServer>)
set_tests_properties(TestSceneRenderer PROPERTIES TIMEOUT 120
    ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;VITRE_TEST_NO_PROGRAMS=1;VITRE_TEST_POWER_SECONDS=1;VITRE_TEST_SCENE_RENDERER=check")
add_test(NAME TestGlassGpu
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestGlass>)
set_tests_properties(TestGlassGpu PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77
    ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;VITRE_TEST_GLASS=1;VITRE_TEST_RENDERER=gles2;VITRE_TEST_SCENE_RENDERER=check")

vitre_add_test_client(TestGlassFrame WindowServer/TestGlassFrame.cpp)
add_test(NAME TestGlassFrameGpu
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestGlassFrame>)
set_tests_properties(TestGlassFrameGpu PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77
    ENVIRONMENT "VITRE_RES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/Data/Vitre32;VITRE_SCHEME=Plain Glass;VITRE_TEST_RENDERER=gles2;VITRE_TEST_SCENE_RENDERER=check")

vitre_add_test_client(TestCurtain WindowServer/TestCurtain.cpp)
add_test(NAME TestCurtain
    COMMAND "${CMAKE_COMMAND}" -E env "XDG_DATA_HOME=${CMAKE_CURRENT_SOURCE_DIR}/Data/Imported" "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestCurtain>)
set_tests_properties(TestCurtain PROPERTIES TIMEOUT 60 ENVIRONMENT "VITRE_TEST_POWER_SECONDS=1;VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res")

# The picture of the login screen has to be there before the compositor starts.
vitre_add_test_client(TestWelcome WindowServer/TestWelcome.cpp)
add_test(NAME TestWelcome
    COMMAND "${CMAKE_COMMAND}" -E env "XDG_DATA_HOME=${CMAKE_CURRENT_SOURCE_DIR}/Data/Imported" "VITRE_TEST_WELCOME=${CMAKE_CURRENT_BINARY_DIR}/Welcome"
        sh -c "\"$1\" --make && exec \"$2\" \"$3\" \"$1\"" sh
        $<TARGET_FILE:TestWelcome> "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh" $<TARGET_FILE:WindowServer>)
set_tests_properties(TestWelcome PROPERTIES TIMEOUT 60 ENVIRONMENT "VITRE_TEST_EDITION=Vista;VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res")

vitre_add_test_client(TestMotion WindowServer/TestMotion.cpp "${PROJECT_SOURCE_DIR}/Services/WindowServer/Perspective.cpp")
add_test(NAME TestMotionGpu
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestMotion>)
set_tests_properties(TestMotionGpu PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77
    ENVIRONMENT "VITRE_RES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/Data/Vitre32;VITRE_SCHEME=Plain Glass;VITRE_TEST_RENDERER=gles2;VITRE_TEST_SCENE_RENDERER=check;VITRE_TEST_SLOW_MOTION=4")

vitre_add_test_client(TestTaskbar Taskbar/TestTaskbar.cpp)
add_executable(TrayProgram Taskbar/TrayProgram.cpp)
target_link_libraries(TrayProgram PRIVATE Qt6::Widgets)
add_dependencies(TestTaskbar FileManager Shot SystemMonitor TrayProgram WindowServer SessionManager Desktop Taskbar VitreStyle VitrePlatformTheme)
add_test(NAME TestTaskbar
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestTaskbar> $<TARGET_FILE:SessionManager> $<TARGET_FILE:TrayProgram>)
set_tests_properties(TestTaskbar PROPERTIES TIMEOUT 120
    ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")
set_tests_properties(TestWindowServer PROPERTIES TIMEOUT 90
    ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;VITRE_TEST_NO_PROGRAMS=1;VITRE_TEST_POWER_SECONDS=1")

vitre_add_test_client(TestNotifications Notifications/TestNotifications.cpp)
add_dependencies(TestNotifications Notifications WindowServer VitreStyle VitrePlatformTheme)
add_test(NAME TestNotifications
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> dbus-run-session -- $<TARGET_FILE:TestNotifications> $<TARGET_FILE:Notifications>)
set_tests_properties(TestNotifications PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77
    ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORM=wayland;QT_QPA_PLATFORMTHEME=vitre32;QT_FORCE_STDERR_LOGGING=1")

vitre_add_test_client(TestDesktop Desktop/TestDesktop.cpp)
target_link_libraries(TestDesktop PRIVATE LibVitreCore)
add_dependencies(TestDesktop Desktop WindowServer VitreStyle VitrePlatformTheme)
add_test(NAME TestDesktop
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestDesktop> $<TARGET_FILE:Desktop>)
set_tests_properties(TestDesktop PROPERTIES TIMEOUT 60
    ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORM=wayland;QT_QPA_PLATFORMTHEME=vitre32")

vitre_add_test_client(TestLockScreen LockScreen/TestLockScreen.cpp)
add_dependencies(TestLockScreen LockScreen WindowServer VitreStyle VitrePlatformTheme)
add_test(NAME TestLockScreen
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestLockScreen> $<TARGET_FILE:LockScreen>)
set_tests_properties(TestLockScreen PROPERTIES TIMEOUT 90
    ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORM=wayland;QT_QPA_PLATFORMTHEME=vitre32")
# Every screen needs a surface of its own.
add_test(NAME TestLockScreenTwoScreens
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestLockScreen> $<TARGET_FILE:LockScreen>)
set_tests_properties(TestLockScreenTwoScreens PROPERTIES TIMEOUT 90
    ENVIRONMENT "VITRE_TEST_SCREENS=2;VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORM=wayland;QT_QPA_PLATFORMTHEME=vitre32")

add_executable(TestSecureScreen Password/TestSecureScreen.cpp)
target_link_libraries(TestSecureScreen PRIVATE LibVitreShell Qt6::Widgets)
add_dependencies(TestSecureScreen Screenshot WindowServer VitreStyle VitrePlatformTheme)
add_test(NAME TestSecureScreen
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh" $<TARGET_FILE:WindowServer>
        $<TARGET_FILE:TestSecureScreen> $<TARGET_FILE:Screenshot> "${CMAKE_CURRENT_SOURCE_DIR}/Data")
set_tests_properties(TestSecureScreen PROPERTIES TIMEOUT 60
    ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORM=wayland;QT_QPA_PLATFORMTHEME=vitre32")

vitre_add_test_client(TestLockVista LockScreen/TestLockVista.cpp)
add_dependencies(TestLockVista LockScreen WindowServer VitreStyle VitrePlatformTheme)
add_test(NAME TestLockVista
    COMMAND "${CMAKE_COMMAND}" -E env "XDG_DATA_HOME=${CMAKE_CURRENT_SOURCE_DIR}/Data/Imported" "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestLockVista> $<TARGET_FILE:LockScreen>)
set_tests_properties(TestLockVista PROPERTIES TIMEOUT 60
    ENVIRONMENT "VITRE_TEST_SCREENS=2;VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORM=wayland;QT_QPA_PLATFORMTHEME=vitre32")

set(display_settings "${PROJECT_SOURCE_DIR}/Applications/DisplaySettings")
add_executable(TestDisplaySettings DisplaySettings/TestDisplaySettings.cpp ${display_settings}/Tabs.h ${display_settings}/AppearancePreview.h
    ${display_settings}/BackgroundTab.cpp ${display_settings}/EffectsTab.cpp ${display_settings}/AppearanceTab.cpp ${display_settings}/MonitorPicture.cpp
    ${display_settings}/MonitorTab.cpp ${display_settings}/ScreenSaverTab.cpp
    "${PROJECT_SOURCE_DIR}/Applications/TaskbarSettings/ClockTab.cpp"
    "${PROJECT_SOURCE_DIR}/Applications/TaskbarSettings/GeneralTab.cpp"
    "${PROJECT_SOURCE_DIR}/Applications/MouseSettings/MouseTabs.cpp"
    "${PROJECT_SOURCE_DIR}/Applications/MouseSettings/XCursorFile.cpp"
    "${PROJECT_SOURCE_DIR}/Applications/SoundSettings/SoundsTab.cpp"
    "${PROJECT_SOURCE_DIR}/Applications/TaskbarSettings/StartButtonTab.cpp"
    "${PROJECT_SOURCE_DIR}/Applications/VolumeMixer/Streams.cpp"
    "${PROJECT_SOURCE_DIR}/Applications/TaskbarSettings/WorkspacesTab.cpp")
target_include_directories(TestDisplaySettings PRIVATE "${display_settings}"
    "${PROJECT_SOURCE_DIR}/Applications/MouseSettings" "${PROJECT_SOURCE_DIR}/Applications/SoundSettings" "${PROJECT_SOURCE_DIR}/Applications/TaskbarSettings" "${PROJECT_SOURCE_DIR}/Applications/VolumeMixer")
target_link_libraries(TestDisplaySettings PRIVATE LibVitreSavers LibVitreCapture LibVitreShell LibVitreSettings LibVitreWayland LibVitreQtTheme LibVitreFont Qt6::Widgets Qt6::Test)
set_target_properties(TestDisplaySettings PROPERTIES AUTOMOC ON)
add_dependencies(TestDisplaySettings WindowServer VitreStyle VitrePlatformTheme)
add_test(NAME TestDisplaySettings
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestDisplaySettings>)
set_tests_properties(TestDisplaySettings PROPERTIES TIMEOUT 60
    ENVIRONMENT "VITRE_TEST_SCREENS=2;VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORM=wayland;QT_QPA_PLATFORMTHEME=vitre32;QT_FORCE_STDERR_LOGGING=1")

set(terminal "${PROJECT_SOURCE_DIR}/Applications/Terminal")
add_executable(TestTerminal Terminal/TestTerminal.cpp ${terminal}/ColorScheme.cpp ${terminal}/Glyphs.cpp ${terminal}/MainWindow.cpp
    ${terminal}/SettingsTabs.cpp ${terminal}/TerminalSettings.cpp ${terminal}/TerminalView.cpp)
target_include_directories(TestTerminal PRIVATE "${terminal}")
target_link_libraries(TestTerminal PRIVATE LibVitreVT LibVitreSettings LibVitreShell LibVitreQtTheme Qt6::Widgets Qt6::Test)
set_target_properties(TestTerminal PROPERTIES AUTOMOC ON)
add_dependencies(TestTerminal WindowServer VitreStyle VitrePlatformTheme)
add_test(NAME TestTerminal
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestTerminal>)
set_tests_properties(TestTerminal PROPERTIES TIMEOUT 60
    ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORM=wayland;QT_QPA_PLATFORMTHEME=vitre32;QT_FORCE_STDERR_LOGGING=1")

add_executable(TestShot Shot/TestShot.cpp "${PROJECT_SOURCE_DIR}/Applications/Shot/SnipFile.cpp")
target_include_directories(TestShot PRIVATE "${PROJECT_SOURCE_DIR}/Applications/Shot")
target_link_libraries(TestShot PRIVATE Qt6::Widgets Qt6::Test)
set_target_properties(TestShot PROPERTIES AUTOMOC ON)
add_dependencies(TestShot Shot WindowServer VitreStyle VitrePlatformTheme)
add_test(NAME TestShot
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> "${CMAKE_COMMAND}" -E env "VITRE_SHOT=$<TARGET_FILE:Shot>" $<TARGET_FILE:TestShot>)
set_tests_properties(TestShot PROPERTIES TIMEOUT 60
    ENVIRONMENT "VITRE_TEST_SCREENS=2;VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORM=wayland;QT_QPA_PLATFORMTHEME=vitre32;QT_FORCE_STDERR_LOGGING=1")

vitre_add_test(TestStartupItems SOURCES Applets/TestStartupItems.cpp LIBRARIES LibVitreShell Qt6::Test)
set_target_properties(TestStartupItems PROPERTIES AUTOMOC ON)

# The Snipping Tool of Windows 7
vitre_add_test_client(TestSnip Shot/TestSnip.cpp)
add_dependencies(TestSnip Shot)
add_test(NAME TestSnip
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh" $<TARGET_FILE:WindowServer> "${CMAKE_COMMAND}" -E env "VITRE_SHOT=$<TARGET_FILE:Shot>" $<TARGET_FILE:TestSnip>)
set_tests_properties(TestSnip PROPERTIES TIMEOUT 60
    ENVIRONMENT "VITRE_RES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/Data/Vitre32;VITRE_TEST_EDITION=7;VITRE_TEST_IMPORT=${CMAKE_CURRENT_SOURCE_DIR}/Data/Imported;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORM=wayland;QT_QPA_PLATFORMTHEME=vitre32")

pkg_check_modules(TestXcb REQUIRED IMPORTED_TARGET xcb xcb-shape xcb-xfixes xcb-xinput)
vitre_add_test_client(TestXwayland WindowServer/TestXwayland.cpp)
target_link_libraries(TestXwayland PRIVATE PkgConfig::TestXcb)
add_test(NAME TestXwayland
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        $<TARGET_FILE:WindowServer> $<TARGET_FILE:TestXwayland>)
set_tests_properties(TestXwayland PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77
    ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;VITRE_TEST_TABLET=late-tablet")

# As after an update of Qt: nothing fits, until RebuildQtParts has built it
add_test(NAME TestQtParts
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/QtParts/TestQtParts.sh" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}" "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh"
        "${PROJECT_SOURCE_DIR}/Libraries/LibVitreQtParts" "${PROJECT_BINARY_DIR}/Libraries/LibVitreQtParts/VitreQtPanelsProtocols")
set_tests_properties(TestQtParts PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77
    ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORM=wayland;QT_QPA_PLATFORMTHEME=vitre32;QT_FORCE_STDERR_LOGGING=1")

find_program(PYTHON3 python3)
if(PYTHON3)
    add_test(NAME TestPolkitAgent
        COMMAND "${PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/PolkitAgent/TestPolkitAgent.py" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
            "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh")
    set_tests_properties(TestPolkitAgent PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77
        ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORMTHEME=vitre32")
endif()

# The portal is not built without PipeWire.
if(TARGET Portal AND PYTHON3)
    add_test(NAME TestPortal
        COMMAND "${PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/Portal/TestPortal.py" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
            "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh")
    set_tests_properties(TestPortal PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77
        ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins;QT_QPA_PLATFORMTHEME=vitre32")
endif()

if(PYTHON3)
    vitre_add_test_client(LogOut Sounds/LogOut.cpp)
    add_dependencies(LogOut WindowServer SessionManager Desktop Taskbar)
    add_test(NAME TestSounds
        COMMAND "${PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/Sounds/TestSounds.py" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
            "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh" $<TARGET_FILE:LogOut>)
    set_tests_properties(TestSounds PROPERTIES TIMEOUT 60
        ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")
    add_test(NAME TestSessionManager
        COMMAND "${PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/SessionManager/TestSessionManager.py" "${PROJECT_SOURCE_DIR}/Run.sh"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}" "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh")
    set_tests_properties(TestSessionManager PROPERTIES TIMEOUT 90
        ENVIRONMENT "VITRE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res;QT_PLUGIN_PATH=${PROJECT_BINARY_DIR}/QtPlugins")
endif()

# Graphics drivers give images in other formats than software rendering does.
foreach(name TestShot TestTaskbar TestPortal)
    if(NOT TEST ${name})
        continue()
    endif()
    get_test_property(${name} ENVIRONMENT environment)
    if(name STREQUAL "TestShot")
        set(command "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh" $<TARGET_FILE:WindowServer>
            "${CMAKE_COMMAND}" -E env "VITRE_SHOT=$<TARGET_FILE:Shot>" $<TARGET_FILE:TestShot>)
    elseif(name STREQUAL "TestTaskbar")
        set(command "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh" $<TARGET_FILE:WindowServer>
            $<TARGET_FILE:TestTaskbar> $<TARGET_FILE:SessionManager> $<TARGET_FILE:TrayProgram>)
    else()
        set(command "${PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/Portal/TestPortal.py" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
            "${CMAKE_CURRENT_SOURCE_DIR}/WindowServer/RunHeadless.sh")
    endif()
    add_test(NAME ${name}Gpu COMMAND ${command})
    set_tests_properties(${name}Gpu PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77
        ENVIRONMENT "${environment};VITRE_TEST_RENDERER=gles2")
endforeach()

# Whatever the user has imported must not matter, nor that the tests may run
# inside of Vitre32.
get_property(tests DIRECTORY PROPERTY TESTS)
foreach(name IN LISTS tests)
    set_property(TEST ${name} APPEND PROPERTY ENVIRONMENT "XDG_DATA_HOME=${CMAKE_CURRENT_BINARY_DIR}/NoData")
    set_property(TEST ${name} APPEND PROPERTY ENVIRONMENT "XDG_DATA_DIRS=/usr/share") # not an import for all users
    if(NOT name STREQUAL "TestCore") # which looks for these directories
        set_property(TEST ${name} APPEND PROPERTY ENVIRONMENT "VITRE_TEST_NOT_INSTALLED=1")
    endif()
    # Some set an environment of their own, but none may look through the real disks.
    set_property(TEST ${name} APPEND PROPERTY ENVIRONMENT "VITRE_NO_INDEX=1")
    set_property(TEST ${name} APPEND PROPERTY ENVIRONMENT_MODIFICATION "FONTCONFIG_FILE=unset:")
    # Nor may the plugins of an installed Vitre32 come in, which need its libraries.
    get_property(environment TEST ${name} PROPERTY ENVIRONMENT)
    if(NOT environment MATCHES "QT_QPA_PLATFORMTHEME")
        set_property(TEST ${name} APPEND PROPERTY ENVIRONMENT_MODIFICATION "QT_QPA_PLATFORMTHEME=unset:")
    endif()
endforeach()

set(games "${PROJECT_SOURCE_DIR}/Applications/Games")
vitre_add_test(TestGames SOURCES Games/TestGames.cpp ${games}/Cards.cpp ${games}/Common.cpp ${games}/FreeCellGame.cpp ${games}/HeartsGame.cpp ${games}/MahjongGame.cpp ${games}/MineField.cpp ${games}/SolitaireGame.cpp ${games}/SpiderGame.cpp
    LIBRARIES LibVitreShell Qt6::Widgets)
target_include_directories(TestGames PRIVATE "${games}")

set(sidebar "${PROJECT_SOURCE_DIR}/Services/Sidebar")
vitre_add_test(TestSidebar SOURCES Sidebar/TestSidebar.cpp ${sidebar}/Answers.cpp ${sidebar}/CalendarGadget.cpp ${sidebar}/ClockGadget.cpp ${sidebar}/ContactsGadget.cpp ${sidebar}/CpuGadget.cpp ${sidebar}/CurrencyGadget.cpp
        ${sidebar}/Feed.cpp ${sidebar}/FeedGadget.cpp ${sidebar}/Gadget.cpp ${sidebar}/GadgetGallery.cpp ${sidebar}/GadgetOptions.cpp ${sidebar}/NotesGadget.cpp ${sidebar}/PuzzleGadget.cpp ${sidebar}/SlideShowGadget.cpp
        ${sidebar}/StocksGadget.cpp ${sidebar}/WeatherGadget.cpp "${PROJECT_SOURCE_DIR}/Services/Taskbar/FileSearch.cpp" LIBRARIES LibVitreShell LibVitreWayland LibVitreQtTheme Qt6::Network Qt6::Widgets)
target_include_directories(TestSidebar PRIVATE "${sidebar}" "${PROJECT_SOURCE_DIR}/Services/Taskbar")
set_target_properties(TestSidebar PROPERTIES AUTOMOC ON)
set_property(TEST TestSidebar APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

set(device_manager "${PROJECT_SOURCE_DIR}/Applications/DeviceManager")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(Qt6 REQUIRED COMPONENTS DBus Network)
    vitre_add_test(TestDevices SOURCES DeviceManager/TestDevices.cpp ${device_manager}/Devices.cpp ${device_manager}/DevicesLinux.cpp
        "${PROJECT_SOURCE_DIR}/Services/Taskbar/NetworkAgent.cpp" "${PROJECT_SOURCE_DIR}/Services/Taskbar/NetworkApplet.cpp" "${PROJECT_SOURCE_DIR}/Services/Taskbar/GlassPopup.cpp" "${PROJECT_SOURCE_DIR}/Services/Taskbar/TrayFlyouts.cpp" "${PROJECT_SOURCE_DIR}/Services/Taskbar/WirelessFlyout.cpp" LIBRARIES LibVitreWayland LibVitreExplorer LibVitreShell LibVitreQtTheme Qt6::DBus Qt6::Network Qt6::Test Qt6::Widgets)
    target_include_directories(TestDevices PRIVATE "${device_manager}" "${PROJECT_SOURCE_DIR}/Services/Taskbar")
    set_target_properties(TestDevices PROPERTIES AUTOMOC ON)
    set_property(TEST TestDevices APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

set(console "${PROJECT_SOURCE_DIR}/Applications/Console")
vitre_add_test(TestPolicyFile SOURCES Console/TestPolicyFile.cpp LIBRARIES LibVitreShell Qt6::Test)
set_target_properties(TestPolicyFile PROPERTIES AUTOMOC ON)
vitre_add_test(TestTasks SOURCES Console/TestTasks.cpp ${console}/TasksPage.cpp ${console}/ConsoleWindow.cpp ${console}/Console.h LIBRARIES LibVitreExplorer LibVitreShell LibVitreQtTheme Qt6::Widgets Qt6::Test)
target_include_directories(TestTasks PRIVATE "${console}")
set_target_properties(TestTasks PROPERTIES AUTOMOC ON)
set_property(TEST TestTasks APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_STYLE_OVERRIDE=fusion")
vitre_add_test(TestDisks SOURCES Console/TestDisks.cpp ${console}/DisksView.cpp ${console}/Partitions.cpp ${console}/ConsoleWindow.cpp ${console}/Console.h LIBRARIES LibVitreExplorer LibVitreShell LibVitreQtTheme Qt6::DBus Qt6::Widgets Qt6::Test)
target_include_directories(TestDisks PRIVATE "${console}")
set_target_properties(TestDisks PROPERTIES AUTOMOC ON)
set_property(TEST TestDisks APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_STYLE_OVERRIDE=fusion")

vitre_add_test(TestSavers SOURCES Savers/TestSavers.cpp LIBRARIES LibVitreSavers Qt6::Widgets Qt6::Test)
set_target_properties(TestSavers PROPERTIES AUTOMOC ON)
set_property(TEST TestSavers APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_STYLE_OVERRIDE=fusion")
