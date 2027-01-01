cmake_minimum_required(VERSION 3.16)
project(voxel_heights LANGUAGES CXX)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
find_package(OpenGL REQUIRED)

add_executable(voxel_heights main.cpp)
target_compile_features(voxel_heights PRIVATE cxx_std_17)
target_link_libraries(voxel_heights PRIVATE PkgConfig::SDL2 OpenGL::GL OpenGL::GLU)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(voxel_heights PRIVATE -Wall -Wextra -Wpedantic)
endif()
