# The emulation of a terminal, without any user interface.
add_library(LibVitre32VT STATIC CharacterWidth.cpp Input.cpp Parser.cpp Terminal.cpp)
set_target_properties(LibVitre32VT PROPERTIES OUTPUT_NAME Vitre32VT)
target_include_directories(LibVitre32VT PUBLIC "${PROJECT_SOURCE_DIR}/Libraries")
