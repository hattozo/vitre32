add_executable(MissingParts Main.cpp)
target_link_libraries(MissingParts PRIVATE LibVitreShell Qt6::Widgets)
install(TARGETS MissingParts RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
