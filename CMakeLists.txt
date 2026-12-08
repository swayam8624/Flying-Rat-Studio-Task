cmake_minimum_required(VERSION 3.24)
project(Labyrinth VERSION 1.0 LANGUAGES CXX)
option(BUILD_APP "Build the Vulkan application (requires GLFW and Vulkan SDK)" ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(maze_core STATIC src/Maze.cpp)
target_include_directories(maze_core PUBLIC src)
if(MSVC)
    target_compile_options(maze_core PRIVATE /W4)
else()
    target_compile_options(maze_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(BUILD_APP)
    find_package(Vulkan 1.2 REQUIRED)
    find_package(glfw3 3.4 CONFIG REQUIRED)
    find_program(GLSLC glslc HINTS "$ENV{VULKAN_SDK}/bin" REQUIRED)
    set(SHADER_DIR "${CMAKE_CURRENT_BINARY_DIR}/shaders")
    foreach(SHADER maze.vert maze.frag)
        add_custom_command(OUTPUT "${SHADER_DIR}/${SHADER}.spv"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${SHADER_DIR}"
            COMMAND "${GLSLC}" --target-env=vulkan1.2
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${SHADER}"
                    -o "${SHADER_DIR}/${SHADER}.spv"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${SHADER}"
            VERBATIM)
        list(APPEND SHADER_OUTPUTS "${SHADER_DIR}/${SHADER}.spv")
    endforeach()
    add_custom_target(maze_shaders DEPENDS ${SHADER_OUTPUTS})
    add_executable(labyrinth src/main.cpp src/Renderer.cpp)
    add_dependencies(labyrinth maze_shaders)
    target_compile_definitions(labyrinth PRIVATE GLFW_INCLUDE_NONE MAZE_SHADER_DIR="${SHADER_DIR}")
    target_link_libraries(labyrinth PRIVATE maze_core Vulkan::Vulkan glfw)
    if(MSVC)
        target_compile_options(labyrinth PRIVATE /W4 /permissive-)
    else()
        target_compile_options(labyrinth PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(maze_tests tests/MazeTests.cpp)
    target_link_libraries(maze_tests PRIVATE maze_core)
    add_test(NAME maze_tests COMMAND maze_tests)
endif()
