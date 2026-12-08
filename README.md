# Labyrinth

A small first-person procedural maze explorer in C++20 and Vulkan 1.2. Built for the Flying Rat Studio C/C++ graphics developer assignment.

The environment is a simple enclosed industrial corridor maze with procedural panel and tile materials, a camera-mounted point light, distance fog and a marked exit. No UI, engine framework or external art assets are required.

## Build and run

Requirements: C++20 compiler, CMake 3.24+, Ninja, GLFW 3.4+, a recent Vulkan SDK (headers, loader and `glslc`), and a Vulkan 1.2-capable driver. Install the SDK from [LunarG](https://vulkan.lunarg.com/sdk/home). On macOS the SDK's MoltenVK runtime is supported through Vulkan portability enumeration. On Windows install GLFW 3.4 via a package manager such as vcpkg (`vcpkg install glfw3:x64-windows`) and pass its CMake toolchain file when configuring. On Linux use the equivalent development packages, with GLFW 3.4 or newer.

macOS example:

```sh
brew install cmake ninja glfw
# If necessary, source your installed Vulkan SDK's setup-env.sh first.
cmake --preset debug -DCMAKE_PREFIX_PATH="$(brew --prefix)"
cmake --build --preset debug
ctest --preset debug
./build/debug/labyrinth
```

For other platforms, configure with `cmake --preset debug` (add your GLFW package prefix/toolchain if necessary), then build and run `build/debug/labyrinth` or `build/debug/labyrinth.exe`. For an optimized build use the `release` preset instead. CMake compiles GLSL to SPIR-V automatically; shader paths are resolved from the build directory, so launch from any working directory while keeping the build tree intact.

```sh
./build/debug/labyrinth --size 21 --seed 42
./build/debug/labyrinth --seed 42 --frames 120
```

`--size` sets an odd grid dimension between 5 and 127 (default 15). Without `--seed`, the seed is sampled from `std::random_device` and printed to the terminal. `--frames` optionally exits after the given number of render-loop iterations for a smoke test. Use `--help` for arguments.

## Controls

| Input | Action |
| --- | --- |
| W / S | Move forward / backward |
| A / D | Strafe left / right |
| Mouse | Look around |
| Tab | Release / recapture mouse |
| Escape | Quit |

The teal floor marker is the exit. Enter its center to trigger a green color wash and a completion message in the window title. The outer wall ring remains closed, including at the exit.

## Implementation

- `src/main.cpp`: configuration, GLFW lifetime and window, input, frame timing, player state and application loop.
- `src/Maze.hpp`, `src/Maze.cpp`: independent grid generation, exit selection, mesh generation, collision and camera mathematics.
- `src/Renderer.hpp`, `src/Renderer.cpp`: Vulkan instance/device/surface, swapchain, graphics pipeline, depth buffer, static vertex upload, synchronization and presentation.
- `shaders/maze.vert`, `shaders/maze.frag`: transformation and procedural surface shading.
- `tests/MazeTests.cpp`: CPU-only correctness tests.

A randomized iterative depth-first search visits odd-coordinate logical cells and removes intervening walls. It produces a connected, acyclic maze in O(n²) time and space for an n-by-n grid. A breadth-first search identifies an exit farthest from the spawn in shortest-path distance. The grid is the single source of truth for both geometry and collision.

The mesh emits only floor and ceiling quads for corridor cells and wall quads bordering corridors. Each quad is two triangles. The complete static mesh is uploaded once to a host-visible coherent vertex buffer and rendered with one non-indexed draw call. For this small workload, explicit batching is simpler than instancing or a general asset system.

Movement uses a horizontal yaw-based basis, normalized diagonal input and a bounded frame delta. A player circle is checked against nearby wall AABBs using the closest point on each box; small movement substeps and separate X/Z resolution allow sliding while avoiding wall tunnelling at normal speeds. Out-of-range cells are solid.

The Vulkan renderer uses one frame in flight, a single depth attachment, a command buffer and an acquire semaphore protected by a fence, plus one presentation-wait semaphore per swapchain image. A render pass transitions the color attachment to the presentation layout. Frame-specific camera data is passed via an 80-byte push constant block. The swapchain and dependent objects are rebuilt when the framebuffer changes or Vulkan reports an out-of-date/suboptimal swapchain. Debug builds enable Khronos validation when installed.

The shaders implement procedural surface patterns, Lambertian diffuse lighting, attenuation, ambient light, emissive accents, exponential fog and simple tone mapping. No sampled image textures, real shadows, minimap or post-processing pipeline are included. The point light can illuminate nearby geometry through walls; collision is a discrete approximation, not a general continuous physics solver. The single-frame design prioritizes straightforward synchronization over maximum throughput.

## Tests

Run without any Vulkan, GLFW or graphics driver dependency:

```sh
cmake -S . -B build/cpu-tests -G Ninja -DBUILD_APP=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build/cpu-tests
ctest --test-dir build/cpu-tests --output-on-failure
```

The suite covers 32 seeds at each of five sizes (5, 15, 31, 63 and 127), deterministic generation, closed boundaries, graph connectivity and tree structure, farthest exit, geometry count and winding, collision safety, camera projection, and invalid sizes. CPU tests passed on Linux with GCC 14.2 in Release and Debug with AddressSanitizer and UndefinedBehaviorSanitizer. The Vulkan application and shaders still require a local SDK build and runtime check on a supported machine; no measured GPU performance claim is made.

## References

Standard Vulkan initialization and rendering patterns follow these public references; the maze-specific implementation and shaders are written for this project. GLFW is linked as an external dependency under its own license; no third-party tutorial source is vendored.

- [Khronos Vulkan Tutorial: rendering and presentation](https://docs.vulkan.org/tutorial/latest/03_Drawing_a_triangle/03_Drawing/02_Rendering_and_presentation.html)
- [Khronos Vulkan Guide: swapchain semaphore reuse](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html)
- [GLFW Vulkan guide](https://www.glfw.org/docs/latest/vulkan_guide.html)
- [Vulkan Tutorial: swapchain recreation](https://vulkan-tutorial.com/Drawing_a_triangle/Swap_chain_recreation)

The repository's existing LICENSE applies to project source. Review the assignment's assistance/disclosure requirements before submitting.
