add_executable(WineStyle Main.cpp OwnWine.cpp Prefix.cpp Registry.cpp)
target_link_libraries(WineStyle PRIVATE LibVitreFont LibVitreImport LibVitreTheme)
install(TARGETS WineStyle RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
