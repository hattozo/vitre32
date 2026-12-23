function(serene_add_test name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "SOURCES;LIBRARIES")
    add_executable(${name} ${arg_SOURCES})
    target_include_directories(${name} PRIVATE "${PROJECT_SOURCE_DIR}/Tests")
    target_link_libraries(${name} PRIVATE ${arg_LIBRARIES})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 60
        ENVIRONMENT "SERENE_RES_DIR=${PROJECT_SOURCE_DIR}/Base/Res")
endfunction()

serene_add_test(TestCore SOURCES Core/TestCore.cpp LIBRARIES LibSereneCore)
serene_add_test(TestTheme SOURCES Theme/TestTheme.cpp LIBRARIES LibSereneTheme)
