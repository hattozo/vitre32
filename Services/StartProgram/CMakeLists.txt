find_package(Qt6 REQUIRED COMPONENTS DBus)
add_executable(StartProgram Main.cpp)
target_link_libraries(StartProgram PRIVATE LibVitreShell Qt6::DBus)
install(TARGETS StartProgram RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
