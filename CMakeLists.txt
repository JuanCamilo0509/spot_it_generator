cmake_minimum_required(VERSION 3.16)
project(spot_it C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_executable(spot_it src/main.c)
target_link_libraries(spot_it PRIVATE m)
target_compile_options(spot_it PRIVATE -Wall -Wextra)
target_include_directories(spot_it PRIVATE include)
