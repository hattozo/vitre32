add_library(LibVitreCore STATIC
    BootControl.cpp
    ChangeWatcher.cpp
    ConfigFile.cpp
    Policy.cpp
    DesktopEntry.cpp
    GpuInfo.cpp
    Log.cpp
    Language.cpp
    LogonMessage.cpp
    Phrases.cpp
    PortablePty.cpp
    SafeMode.cpp
    Sound.cpp
    PenSettings.cpp
    ProcessList$<IF:$<PLATFORM_ID:Linux>,Linux,Ps>.cpp
    SysInfo${VITRE_SYSINFO_IMPL}.cpp
    WelcomePicture.cpp
    WinePrefixes.cpp
    NextSession.cpp XdgPaths.cpp)
set_target_properties(LibVitreCore PROPERTIES OUTPUT_NAME Vitre32Core)
target_include_directories(LibVitreCore PUBLIC "${PROJECT_SOURCE_DIR}/Libraries")
set_property(SOURCE PortablePty.cpp PROPERTY
    COMPILE_DEFINITIONS "VITRE_PTY_HEADER=<${VITRE_PTY_HEADER}>")
set_property(SOURCE XdgPaths.cpp PROPERTY
    COMPILE_DEFINITIONS "VITRE_RES_INSTALL_DIR=\"${VITRE_RES_INSTALL_DIR}\"")
target_link_libraries(LibVitreCore PRIVATE ${VITRE_PTY_LIBS} ${CMAKE_DL_LIBS})
