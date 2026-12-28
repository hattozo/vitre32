find_package(Qt6 REQUIRED COMPONENTS Network)

add_executable(Sidebar
    Answers.cpp
    CalendarGadget.cpp
    ClockGadget.cpp
    ContactsGadget.cpp
    CpuGadget.cpp
    CurrencyGadget.cpp
    DesktopGadget.cpp
    Feed.cpp
    FeedGadget.cpp
    Gadget.cpp
    GadgetBar.cpp
    GadgetGallery.cpp
    GadgetHost.cpp
    GadgetOptions.cpp
    Main.cpp
    NotesGadget.cpp
    PuzzleGadget.cpp
    SidebarWindow.cpp
    SlideShowGadget.cpp
    StocksGadget.cpp
    WeatherGadget.cpp)
set_target_properties(Sidebar PROPERTIES AUTOMOC ON)
target_link_libraries(Sidebar PRIVATE LibVitreShell LibVitreWayland LibVitreQtTheme Qt6::Network Qt6::Widgets)
install(TARGETS Sidebar RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
vitre_add_desktop_entry(Sidebar)
