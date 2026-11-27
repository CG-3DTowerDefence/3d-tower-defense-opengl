cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    message(FATAL_ERROR "请使用 CMake Preset 配置项目；Preset 会在 project() 前加载 vcpkg toolchain。")
endif()

project(TowerDefense LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(OpenGL REQUIRED)
find_package(glfw3 CONFIG REQUIRED)
find_package(glad CONFIG REQUIRED)

add_executable(tower_defense
    src/main.cpp
)

target_compile_definitions(tower_defense PRIVATE GLFW_INCLUDE_NONE)
target_link_libraries(tower_defense PRIVATE
    glfw
    glad::glad
    OpenGL::GL
)

if(MSVC)
    target_compile_options(tower_defense PRIVATE /W4 /permissive-)
elseif(MINGW)
    target_compile_options(tower_defense PRIVATE -Wall -Wextra -Wpedantic)
endif()
