add_executable(voices examples/Voices.cpp)
target_include_directories(voices PRIVATE ${JSON_INCLUDE})
target_link_libraries(voices PRIVATE KeepItClean)
target_compile_definitions(voices PRIVATE PROFILE_DIR="${PROJECT_SOURCE_DIR}/examples/prompts/")

if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_executable(checks tests/Checks.cpp)
    target_link_libraries(checks PRIVATE KeepItClean)
    add_test(NAME offline COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/Fixture.py
             $<TARGET_FILE:checks> $<TARGET_FILE:voices>)
    set_tests_properties(offline PROPERTIES TIMEOUT 30)
endif()

# Separate diagnostic executable keeps private matching details out of the embedding API.
add_executable(screen tests/Screen.cpp)
target_include_directories(screen PRIVATE include/private)
target_link_libraries(screen PRIVATE KeepItClean)
if(BUILD_TESTING)
    add_test(NAME detector COMMAND screen)
    add_test(NAME report COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/Report.py $<TARGET_FILE_DIR:screen>)
endif()
