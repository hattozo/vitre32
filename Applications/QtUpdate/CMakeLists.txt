add_executable(QtUpdate Main.cpp)
set_target_properties(QtUpdate PROPERTIES AUTOMOC ON)
target_link_libraries(QtUpdate PRIVATE LibVitreShell Qt6::Widgets)
install(TARGETS QtUpdate RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
