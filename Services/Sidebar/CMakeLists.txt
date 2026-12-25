find_package(Qt6 REQUIRED COMPONENTS Network)

add_executable(Sidebar
    CalendarGadget.cpp
    ClockGadget.cpp
    CpuGadget.cpp
    Feed.cpp
    FeedGadget.cpp
    Gadget.cpp
    GadgetGallery.cpp
    Main.cpp
    NotesGadget.cpp
    SidebarWindow.cpp
    SlideShowGadget.cpp)
set_target_properties(Sidebar PROPERTIES AUTOMOC ON)
target_link_libraries(Sidebar PRIVATE LibVitreShell LibVitreWayland LibVitreQtTheme Qt6::Network Qt6::Widgets)
install(TARGETS Sidebar RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
vitre_add_desktop_entry(Sidebar)
