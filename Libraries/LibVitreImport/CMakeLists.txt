find_package(PNG REQUIRED)
add_library(LibVitreImport STATIC
    BinaryStyle.cpp
    BitmapFont.cpp
    Bytes.cpp
    Character.cpp
    FontWidths.cpp
    Image.cpp
    Importer.cpp
    OldStyle.cpp
    PackedTexture.cpp
    PortableExecutable.cpp
    ProgramDetails.cpp
    RegistryHive.cpp
    ResourcePatcher.cpp
    ResourceWriter.cpp
    Scheme.cpp
    SetupInf.cpp
    SevenZip.cpp
    Share.cpp
    Shortcut.cpp
    Texts.cpp
    VisualStyle.cpp)
set_target_properties(LibVitreImport PROPERTIES OUTPUT_NAME Vitre32Import)
target_link_libraries(LibVitreImport PUBLIC LibVitreCore PRIVATE PNG::PNG)
