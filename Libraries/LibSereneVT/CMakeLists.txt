# The emulation of a terminal, without any user interface.
add_library(LibSereneVT STATIC CharacterWidth.cpp Input.cpp Parser.cpp Terminal.cpp)
set_target_properties(LibSereneVT PROPERTIES OUTPUT_NAME SereneVT)
target_include_directories(LibSereneVT PUBLIC "${PROJECT_SOURCE_DIR}/Libraries")
