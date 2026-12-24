find_package(Qt6 REQUIRED COMPONENTS DBus)
add_executable(Notifications
    Main.cpp
    NotificationService.cpp
    NotificationStack.cpp
    NotificationView.cpp)
set_target_properties(Notifications PROPERTIES AUTOMOC ON)
target_link_libraries(Notifications PRIVATE LibVitre32Shell LibVitre32Wayland LibVitre32QtTheme Qt6::DBus Qt6::Widgets)
install(TARGETS Notifications RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
