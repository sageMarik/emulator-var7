cmake_minimum_required(VERSION 3.16)
project(emulator_var7 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(emulator_core STATIC
    src/mem.cpp
    src/CPU.cpp
    src/parser.cpp
)

target_include_directories(emulator_core PUBLIC include)

add_executable(emulator main.cpp)
target_link_libraries(emulator PRIVATE emulator_core)

add_executable(emulator_web web_main.cpp)
target_link_libraries(emulator_web PRIVATE emulator_core)
if (WIN32)
    target_link_libraries(emulator_web PRIVATE ws2_32 shell32)
endif()

enable_testing()
add_executable(emulator_tests tests/test_emulator.cpp)
target_link_libraries(emulator_tests PRIVATE emulator_core)
add_test(NAME emulator_unit_tests COMMAND emulator_tests WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
