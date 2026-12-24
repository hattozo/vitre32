find_package(PNG REQUIRED)
add_library(LibVitre32Import STATIC
    Bytes.cpp
    Image.cpp
    Importer.cpp
    PortableExecutable.cpp
    Scheme.cpp
    SetupInf.cpp
    SevenZip.cpp)
set_target_properties(LibVitre32Import PROPERTIES OUTPUT_NAME Vitre32Import)
target_link_libraries(LibVitre32Import PUBLIC LibVitre32Core PRIVATE PNG::PNG)
