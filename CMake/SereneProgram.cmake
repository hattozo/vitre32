# serene_add_desktop_entry(<name> [<program>])
# Puts <name>.desktop.in, which starts a program of that name or another, into the start menu: one entry for the installed
# program, and one for the build directory, which Run.sh adds to XDG_DATA_DIRS.
function(serene_add_desktop_entry name)
    set(program ${name})
    if(ARGC GREATER 1)
        set(program ${ARGV1})
    endif()
    set(SERENE_PROGRAM "${CMAKE_INSTALL_FULL_LIBEXECDIR}/Serene/${program}")
    configure_file(${name}.desktop.in ${name}.desktop @ONLY)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${name}.desktop"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/applications" RENAME org.serene.${name}.desktop)
    set(SERENE_PROGRAM "${PROJECT_BINARY_DIR}/Bin/${program}")
    configure_file(${name}.desktop.in "${PROJECT_BINARY_DIR}/Share/applications/org.serene.${name}.desktop" @ONLY)
endfunction()
