cmake_minimum_required(VERSION 3.24)

project(
    Labyrinth
    VERSION 0.1.0
    DESCRIPTION "A procedural maze explorer built with Vulkan"
    LANGUAGES CXX
)

# Keep third-party dependencies external to the source tree.
# Imported targets provide the necessary include directories,
# libraries and platform-specific linker requirements.
find_package(Vulkan 1.2 REQUIRED)
find_package(glfw3 3.4 CONFIG REQUIRED)

# Explicitly list source files so changes to the build graph
# remain intentional and visible during code review.
add_executable(labyrinth
    src/main.cpp
    src/platform/Window.cpp
    src/platform/Window.hpp
)

# Use modern, standard C++ without compiler-specific extensions.
set_target_properties(labyrinth PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
)

# Allow source files to include headers relative to src/.
target_include_directories(labyrinth PRIVATE
    "${PROJECT_SOURCE_DIR}/src"
)

# GLFW is responsible for window management only.
# Prevent its headers from implicitly including OpenGL headers.
target_compile_definitions(labyrinth PRIVATE
    GLFW_INCLUDE_NONE
)

target_link_libraries(labyrinth PRIVATE
    Vulkan::Vulkan
    glfw
)

# Enable useful compiler diagnostics without imposing flags
# on third-party dependencies.
if(MSVC)
    target_compile_options(labyrinth PRIVATE
        /W4
        /permissive-
    )
else()
    target_compile_options(labyrinth PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wshadow
        -Wconversion
    )
endif()

message(STATUS "Labyrinth version: ${PROJECT_VERSION}")
message(STATUS "Vulkan SDK version: ${Vulkan_VERSION}")
message(STATUS "C++ compiler: ${CMAKE_CXX_COMPILER_ID}")
message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")