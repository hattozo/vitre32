add_executable(WineStyle Main.cpp Prefix.cpp Registry.cpp)
target_link_libraries(WineStyle PRIVATE LibVitreTheme)
install(TARGETS WineStyle RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
