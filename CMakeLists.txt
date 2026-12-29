cmake_minimum_required(VERSION 3.20)
project(ChessEngine VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(ENGINE_NATIVE "Tune for the build machine (-march=native)" ON)

find_package(Threads REQUIRED)

# Phần lõi dùng chung cho engine và test.
add_library(chess_core STATIC
    src/bitboard.cpp
    src/position.cpp
    src/movegen.cpp
    src/perft.cpp
    src/eval.cpp
    src/search.cpp
)
target_include_directories(chess_core PUBLIC src)
target_link_libraries(chess_core PUBLIC Threads::Threads)

if(MSVC)
    target_compile_options(chess_core PUBLIC /W4 /permissive- /utf-8 $<$<CONFIG:Release>:/O2>)
else()
    target_compile_options(chess_core PUBLIC -Wall -Wextra -Wpedantic $<$<CONFIG:Release>:-O3>)
    if(ENGINE_NATIVE)
        target_compile_options(chess_core PUBLIC $<$<CONFIG:Release>:-march=native>)
    endif()
endif()

add_executable(engine src/main.cpp src/uci.cpp)
target_link_libraries(engine PRIVATE chess_core Threads::Threads)

add_executable(perft_suite tests/perft_suite.cpp)
target_link_libraries(perft_suite PRIVATE chess_core)

enable_testing()
add_test(NAME perft COMMAND perft_suite)

add_executable(search_suite tests/search_suite.cpp)
target_link_libraries(search_suite PRIVATE chess_core Threads::Threads)
add_test(NAME search COMMAND search_suite)
