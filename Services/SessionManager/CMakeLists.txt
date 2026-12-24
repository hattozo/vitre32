add_executable(SessionManager Main.cpp)
target_compile_definitions(SessionManager PRIVATE
    SERENE_LIBEXEC_DIR="${CMAKE_INSTALL_FULL_LIBEXECDIR}/Serene"
    SERENE_QT_PLUGIN_INSTALL_DIR="${CMAKE_INSTALL_PREFIX}/${SERENE_QT_PLUGIN_DIR}")
target_link_libraries(SessionManager PRIVATE LibSereneCore)
install(TARGETS SessionManager RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Serene")

# For login screens.
set(SERENE_SESSION_COMMAND "${CMAKE_INSTALL_FULL_LIBEXECDIR}/Serene/SessionManager")
configure_file(Serene.desktop.in Serene.desktop @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/Serene.desktop" DESTINATION "${CMAKE_INSTALL_DATADIR}/wayland-sessions")
