# vitre32_add_desktop_entry(<name> [<program>])
# Puts <name>.desktop.in, which starts a program of that name or another, into the start menu: one entry for the installed
# program, and one for the build directory, which Run.sh adds to XDG_DATA_DIRS.
function(vitre32_add_desktop_entry name)
    set(program ${name})
    if(ARGC GREATER 1)
        set(program ${ARGV1})
    endif()
    set(VITRE32_PROGRAM "${CMAKE_INSTALL_FULL_LIBEXECDIR}/Vitre32/${program}")
    configure_file(${name}.desktop.in ${name}.desktop @ONLY)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${name}.desktop"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/applications" RENAME org.vitre32.${name}.desktop)
    set(VITRE32_PROGRAM "${PROJECT_BINARY_DIR}/Bin/${program}")
    configure_file(${name}.desktop.in "${PROJECT_BINARY_DIR}/Share/applications/org.vitre32.${name}.desktop" @ONLY)
endfunction()
