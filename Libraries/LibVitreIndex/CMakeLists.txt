# The index of all files, and how to ask for it. Without Qt
find_package(Threads REQUIRED)
add_library(LibVitreIndex STATIC
    Crawler.cpp
    FileTree.cpp
    Protocol.cpp
    Query.cpp
    Server.cpp)
set_target_properties(LibVitreIndex PROPERTIES OUTPUT_NAME Vitre32Index)
target_link_libraries(LibVitreIndex PUBLIC LibVitreCore Threads::Threads)
