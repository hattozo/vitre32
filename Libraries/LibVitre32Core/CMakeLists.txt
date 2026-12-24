add_library(LibVitre32Core STATIC
    ConfigFile.cpp
    DesktopEntry.cpp
    Log.cpp
    PortablePty.cpp
    ProcessList$<IF:$<PLATFORM_ID:Linux>,Linux,Ps>.cpp
    SysInfo${VITRE32_SYSINFO_IMPL}.cpp
    XdgPaths.cpp)
set_target_properties(LibVitre32Core PROPERTIES OUTPUT_NAME Vitre32Core)
target_include_directories(LibVitre32Core PUBLIC "${PROJECT_SOURCE_DIR}/Libraries")
set_property(SOURCE PortablePty.cpp PROPERTY
    COMPILE_DEFINITIONS "VITRE32_PTY_HEADER=<${VITRE32_PTY_HEADER}>")
set_property(SOURCE XdgPaths.cpp PROPERTY
    COMPILE_DEFINITIONS "VITRE32_RES_INSTALL_DIR=\"${VITRE32_RES_INSTALL_DIR}\"")
target_link_libraries(LibVitre32Core PRIVATE ${VITRE32_PTY_LIBS})
