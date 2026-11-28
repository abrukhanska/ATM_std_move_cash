cmake_minimum_required(VERSION 3.20)
project(ATM_std_move_cash C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(picosha2 INTERFACE)
target_include_directories(picosha2 INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/deps/picosha2")

add_library(sqlite3 STATIC "${CMAKE_CURRENT_SOURCE_DIR}/deps/sqlite3/sqlite3.c")
target_include_directories(sqlite3 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/deps/sqlite3")

enable_testing()

add_subdirectory(src)
add_subdirectory(tests)