# Platform probes. Sets:
#   SERENE_PTY_HEADER    header declaring forkpty()
#   SERENE_PTY_LIBS      library providing it, if not libc
#   SERENE_SYSINFO_IMPL  suffix of the SysInfo backend source file
include(CheckLibraryExists)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(SERENE_PTY_HEADER "pty.h")
elseif(CMAKE_SYSTEM_NAME STREQUAL "FreeBSD")
    set(SERENE_PTY_HEADER "libutil.h")
elseif(CMAKE_SYSTEM_NAME MATCHES "^(OpenBSD|NetBSD)$")
    set(SERENE_PTY_HEADER "util.h")
else()
    message(FATAL_ERROR "Serene does not support ${CMAKE_SYSTEM_NAME} yet")
endif()
set(SERENE_SYSINFO_IMPL "${CMAKE_SYSTEM_NAME}")

find_path(SERENE_PTY_INCLUDE_DIR "${SERENE_PTY_HEADER}" REQUIRED)
check_library_exists(util forkpty "" SERENE_FORKPTY_IN_LIBUTIL)
set(SERENE_PTY_LIBS "")
if(SERENE_FORKPTY_IN_LIBUTIL)
    set(SERENE_PTY_LIBS util)
endif()
