#pragma once
#include <array>
#include <cstdint>
#include <vector>

namespace maze {
struct Cell { int x, z; bool operator==(const Cell&) const = default; };
struct Vec2 { float x, z; };
struct Vec3 { float x, y, z; };
using Mat4 = std::array<float, 16>; // Column-major, matching GLSL.

constexpr float cellSize = 2.0f;
constexpr float wallHeight = 2.8f;
constexpr float playerRadius = 0.28f;
constexpr float eyeHeight = 1.65f;

class Grid {
public:
    Grid(int size, std::uint32_t seed);
    int size() const { return size_; }
    bool solid(int x, int z) const;
    Cell spawn() const { return {1, 1}; }
    Cell exit() const { return exit_; }
    Vec2 center(Cell c) const;
private:
    int size_;
    std::vector<std::uint8_t> cells_;
    Cell exit_{};
    int index(Cell c) const { return c.z * size_ + c.x; }
};

// The vertex layout is also used by the Vulkan pipeline. No alignment-dependent
// vector types are embedded in it.
struct Vertex { Vec3 position, normal; float material; };
std::vector<Vertex> buildMesh(const Grid& grid);
bool blocked(const Grid& grid, Vec2 p, float radius = playerRadius);
Vec2 move(const Grid& grid, Vec2 p, Vec2 displacement);
Mat4 viewProjection(Vec2 p, float yaw, float pitch, float aspect);
} // namespace maze
