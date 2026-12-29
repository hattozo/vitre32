# Backups of files, as Backup and Restore makes them. Without Qt
find_package(Threads REQUIRED)
add_library(LibVitreBackup STATIC Plan.cpp Progress.cpp Store.cpp Transfer.cpp)
set_target_properties(LibVitreBackup PROPERTIES OUTPUT_NAME Vitre32Backup)
target_link_libraries(LibVitreBackup PUBLIC LibVitreCore Threads::Threads)
