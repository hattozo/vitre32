# Platform probes. Sets:
#   VITRE_PTY_HEADER    header declaring forkpty()
#   VITRE_PTY_LIBS      library providing it, if not libc
#   VITRE_SYSINFO_IMPL  suffix of the SysInfo backend source file
include(CheckLibraryExists)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(VITRE_PTY_HEADER "pty.h")
elseif(CMAKE_SYSTEM_NAME STREQUAL "FreeBSD")
    set(VITRE_PTY_HEADER "libutil.h")
elseif(CMAKE_SYSTEM_NAME MATCHES "^(OpenBSD|NetBSD)$")
    set(VITRE_PTY_HEADER "util.h")
else()
    message(FATAL_ERROR "Vitre32 does not support ${CMAKE_SYSTEM_NAME} yet")
endif()
set(VITRE_SYSINFO_IMPL "${CMAKE_SYSTEM_NAME}")

find_path(VITRE_PTY_INCLUDE_DIR "${VITRE_PTY_HEADER}" REQUIRED)
check_library_exists(util forkpty "" VITRE_FORKPTY_IN_LIBUTIL)
set(VITRE_PTY_LIBS "")
if(VITRE_FORKPTY_IN_LIBUTIL)
    set(VITRE_PTY_LIBS util)
endif()
