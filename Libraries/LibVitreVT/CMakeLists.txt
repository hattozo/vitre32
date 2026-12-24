# The emulation of a terminal, without any user interface.
add_library(LibVitreVT STATIC CharacterWidth.cpp Input.cpp Parser.cpp Terminal.cpp)
set_target_properties(LibVitreVT PROPERTIES OUTPUT_NAME Vitre32VT)
target_include_directories(LibVitreVT PUBLIC "${PROJECT_SOURCE_DIR}/Libraries")
