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
find_package(glm CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)

function(td_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    elseif(MINGW)
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

# 与 OpenGL 无关的纯数学/数据模块，测试目标也复用它们。
set(TD_CORE_SOURCES
    src/Camera.cpp
    src/MapGrid.cpp
    src/Picking.cpp
)

add_executable(tower_defense
    src/main.cpp
    ${TD_CORE_SOURCES}
    src/GameUi.cpp
    src/Mesh.cpp
    src/Primitives.cpp
    src/Shader.cpp
    src/TowerRenderer.cpp
    src/TowerSystem.cpp
)

target_include_directories(tower_defense PRIVATE src)
target_compile_definitions(tower_defense PRIVATE
    GLFW_INCLUDE_NONE
    TD_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders"
)
target_link_libraries(tower_defense PRIVATE
    glfw
    glad::glad
    glm::glm
    imgui::imgui
    OpenGL::GL
)
td_set_warnings(tower_defense)

enable_testing()

add_executable(camera_picking_test
    tests/camera_picking_test.cpp
    ${TD_CORE_SOURCES}
)
target_include_directories(camera_picking_test PRIVATE src)
target_link_libraries(camera_picking_test PRIVATE glm::glm)
td_set_warnings(camera_picking_test)
add_test(NAME camera_picking_test COMMAND camera_picking_test)

add_executable(tower_system_test
    tests/tower_system_test.cpp
    src/MapGrid.cpp
    src/TowerSystem.cpp
)
target_include_directories(tower_system_test PRIVATE src)
target_link_libraries(tower_system_test PRIVATE glm::glm)
td_set_warnings(tower_system_test)
add_test(NAME tower_system_test COMMAND tower_system_test)
