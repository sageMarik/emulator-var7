cmake_minimum_required(VERSION 3.16)
project(emulator_var7 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(emulator
    main.cpp
    src/mem.cpp
    src/CPU.cpp
    src/parser.cpp
)

target_include_directories(emulator PRIVATE include)
