add_executable(FileIndexer Main.cpp)
target_link_libraries(FileIndexer PRIVATE LibVitreIndex)
install(TARGETS FileIndexer RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
