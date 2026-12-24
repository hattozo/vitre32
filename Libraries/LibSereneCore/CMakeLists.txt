add_library(LibSereneCore STATIC
    ConfigFile.cpp
    DesktopEntry.cpp
    Log.cpp
    PortablePty.cpp
    ProcessList$<IF:$<PLATFORM_ID:Linux>,Linux,Ps>.cpp
    SysInfo${SERENE_SYSINFO_IMPL}.cpp
    XdgPaths.cpp)
set_target_properties(LibSereneCore PROPERTIES OUTPUT_NAME SereneCore)
target_include_directories(LibSereneCore PUBLIC "${PROJECT_SOURCE_DIR}/Libraries")
set_property(SOURCE PortablePty.cpp PROPERTY
    COMPILE_DEFINITIONS "SERENE_PTY_HEADER=<${SERENE_PTY_HEADER}>")
set_property(SOURCE XdgPaths.cpp PROPERTY
    COMPILE_DEFINITIONS "SERENE_RES_INSTALL_DIR=\"${SERENE_RES_INSTALL_DIR}\"")
target_link_libraries(LibSereneCore PRIVATE ${SERENE_PTY_LIBS})
