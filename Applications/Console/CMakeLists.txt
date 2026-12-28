# The administrative tools, in one frame. The argument says which one.
add_executable(Console ConsoleWindow.cpp DisksPage.cpp DisksView.cpp EventsPage.cpp Main.cpp Partitions.cpp PartitionWizard.cpp PerformancePage.cpp PolicyPage.cpp ServicesPage.cpp TasksPage.cpp UsersPage.cpp Console.h)
set_target_properties(Console PROPERTIES AUTOMOC ON)
target_link_libraries(Console PRIVATE LibVitreExplorer LibVitreQtTheme LibVitreShell LibVitreWayland Qt6::DBus Qt6::Widgets)
install(TARGETS Console RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
foreach(name GroupPolicy Services EventViewer TaskScheduler LocalUsers DiskManagement PerformanceMonitor ComputerManagement)
    vitre_add_desktop_entry(${name} Console)
endforeach()
