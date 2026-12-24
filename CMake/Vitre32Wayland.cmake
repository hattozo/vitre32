# vitre32_add_wayland_protocol(<target> <SERVER|CLIENT> <protocol.xml>)
# Generates the C glue for a Wayland protocol and adds it to <target>.
# The header is included as "<name>-protocol.h" for a server, which is what
# wlroots' own headers expect, or "<name>-client-protocol.h" for a client.
function(vitre32_add_wayland_protocol target side xml)
    find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
    string(TOLOWER "${side}" side_lower)
    if(NOT side_lower MATCHES "^(server|client)$")
        message(FATAL_ERROR "side must be SERVER or CLIENT, got ${side}")
    endif()

    get_filename_component(name "${xml}" NAME_WE)
    get_filename_component(xml "${xml}" ABSOLUTE)
    # One directory per target: two targets may use the same protocol.
    set(dir "${CMAKE_CURRENT_BINARY_DIR}/${target}Protocols")
    set(header "${dir}/${name}-protocol.h")
    if(side_lower STREQUAL "client")
        set(header "${dir}/${name}-client-protocol.h")
    endif()
    set(code "${dir}/${name}-protocol.c")
    file(MAKE_DIRECTORY "${dir}")

    add_custom_command(OUTPUT "${header}" "${code}"
        COMMAND "${WAYLAND_SCANNER}" ${side_lower}-header "${xml}" "${header}"
        COMMAND "${WAYLAND_SCANNER}" private-code "${xml}" "${code}"
        DEPENDS "${xml}" VERBATIM)
    target_sources(${target} PRIVATE "${header}" "${code}")
    target_include_directories(${target} PRIVATE "${dir}")
endfunction()
