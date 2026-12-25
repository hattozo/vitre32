# xdg-open, which browsers use, doesn't understand quotes in Exec, so only use
# them where they are needed.
function(_vitre_quote path result)
    if(path MATCHES "[^A-Za-z0-9/._+-]")
        set(path "\"${path}\"")
    endif()
    set(${result} "${path}" PARENT_SCOPE)
endfunction()

# vitre_add_desktop_entry(<name> [<program>])
# Puts <name>.desktop.in, which starts a program of that name or another, into the start menu: one entry for the installed
# program, and one for the build directory, which Run.sh adds to XDG_DATA_DIRS.
function(vitre_add_desktop_entry name)
    set(program ${name})
    if(ARGC GREATER 1)
        set(program ${ARGV1})
    endif()
    set(VITRE_PROGRAM "${CMAKE_INSTALL_FULL_LIBEXECDIR}/Vitre32/${program}")
    _vitre_quote("${VITRE_PROGRAM}" VITRE_EXEC)
    configure_file(${name}.desktop.in ${name}.desktop @ONLY)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${name}.desktop"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/applications" RENAME org.vitre32.${name}.desktop)
    set(VITRE_PROGRAM "${PROJECT_BINARY_DIR}/Bin/${program}")
    _vitre_quote("${VITRE_PROGRAM}" VITRE_EXEC)
    configure_file(${name}.desktop.in "${PROJECT_BINARY_DIR}/Share/applications/org.vitre32.${name}.desktop" @ONLY)
endfunction()
