cmake_minimum_required(VERSION 3.22)
project(Vitre32 VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

include(GNUInstallDirs)
include(CTest)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/CMake")
include(VitrePlatform)
include(VitreProgram)
include(VitreWayland)

# Vitre32's programs look for each other in their own directory.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/Bin")
add_compile_definitions(VITRE_VERSION="${PROJECT_VERSION}")
add_compile_options(-Wall -Wextra -Wpedantic)

find_package(Qt6 6.6 REQUIRED COMPONENTS Core Gui Widgets)
# Since Qt 6.10 the private targets live in packages of their own.
find_package(Qt6GuiPrivate ${Qt6_VERSION} EXACT QUIET)

set(VITRE_RES_INSTALL_DIR "${CMAKE_INSTALL_FULL_DATADIR}/Vitre32")
set(VITRE_QT_PLUGIN_DIR "${CMAKE_INSTALL_LIBDIR}/qt6/plugins" CACHE STRING
    "Where Qt plugins are installed, relative to the prefix")
# Lets installed plugins find libVitre32QtTheme under any prefix. The system
# looks into its own directory anyway, and Fedora allows nobody to say it again.
if(NOT CMAKE_INSTALL_PREFIX STREQUAL "/usr")
    set(CMAKE_INSTALL_RPATH "${CMAKE_INSTALL_FULL_LIBDIR}")
endif()

# Each component is added here as it is implemented.
foreach(component
        Libraries/LibVitreCore
        Libraries/LibVitreTheme
        Libraries/LibVitreFont
        Libraries/LibVitreBackup
        Libraries/LibVitreIndex
        Libraries/LibVitreImport
        Libraries/LibVitreExt
        Libraries/LibVitreVT
        Libraries/LibVitreQtTheme
        Libraries/LibVitreQtParts
        Plugins/VitreStyle
        Plugins/VitrePlatformTheme
        Libraries/LibVitreShell
        Libraries/LibVitreExplorer
        Libraries/LibVitreWayland
        Libraries/LibVitreGlass
        Libraries/LibVitreSettings
        Libraries/LibVitreCapture
        Libraries/LibVitreMedia
        Libraries/LibVitreSavers
        Services/WindowServer
        Services/SessionManager
        Services/StartProgram
        Services/Sidebar
        Services/Taskbar
        Services/Desktop
        Services/LockScreen
        Services/Login
        Services/LogonManager
        Services/BootScreen
        Services/Recovery
        Services/KeepScreen
        Services/Notifications
        Services/PolkitAgent
        Services/Portal
        Services/WineStyle
        Services/FileIndexer
        Applications/Applets
        Applications/Console
        Applications/Calculator
        Applications/ClockSettings
        Applications/DeviceManager
        Applications/DisplaySettings
        Applications/FileManager
        Applications/Games
        Applications/ImageViewer
        Applications/ImportWindows
        Applications/MediaPlayer
        Applications/MissingParts
        Applications/MouseSettings
        Applications/TabletSettings
        Applications/Notepad
        Applications/WordPad
        Applications/PackageManager
        Applications/QtUpdate
        Applications/Paint
        Applications/Setup
        Applications/Shot
        Applications/SearchEverything
        Applications/SoundSettings
        Applications/SystemMonitor
        Applications/SystemProperties
        Applications/TaskbarSettings
        Applications/Terminal
        Applications/Backup
        Applications/VolumeMixer)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${component}/CMakeLists.txt")
        add_subdirectory(${component})
    endif()
endforeach()

install(DIRECTORY Base/Res/ DESTINATION "${CMAKE_INSTALL_DATADIR}/Vitre32")

if(BUILD_TESTING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Tests/CMakeLists.txt")
    add_subdirectory(Tests)
endif()
