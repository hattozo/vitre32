add_executable(Desktop DesktopMenu.cpp DesktopModel.cpp DesktopView.cpp Wallpaper.cpp Main.cpp)
set_target_properties(Desktop PROPERTIES AUTOMOC ON)
target_link_libraries(Desktop PRIVATE LibVitre32Shell LibVitre32Wayland LibVitre32QtTheme Qt6::Widgets)
install(TARGETS Desktop RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
