#include "Maze.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <stdexcept>

namespace maze {
namespace {
constexpr Cell directions[] = {{1,0},{-1,0},{0,1},{0,-1}};
float dot(Vec3 a, Vec3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
Vec3 unit(Vec3 a) {
    const float l = std::sqrt(dot(a,a));
    return {a.x/l,a.y/l,a.z/l};
}
Mat4 multiply(const Mat4& a, const Mat4& b) {
    Mat4 out{};
    for (int c=0;c<4;++c) for (int r=0;r<4;++r)
        for (int k=0;k<4;++k) out[c*4+r] += a[k*4+r]*b[c*4+k];
    return out;
}
}

Grid::Grid(int size, std::uint32_t seed) : size_(size) {
    if (size < 5 || size > 127 || size % 2 == 0)
        throw std::invalid_argument("Maze size must be odd, between 5 and 127.");
    cells_.assign(static_cast<std::size_t>(size*size), 1);
    std::mt19937 rng(seed);
    std::vector<Cell> stack{spawn()};
    cells_[index(spawn())] = 0;
    // Randomized DFS carves logical cells two tiles apart and opens the wall
    // between them. The outermost ring is never visited.
    while (!stack.empty()) {
        const Cell p = stack.back();
        std::array<Cell,4> candidates{};
        int count = 0;
        for (Cell d : directions) {
            Cell q{p.x+2*d.x,p.z+2*d.z};
            if (q.x>0 && q.z>0 && q.x<size-1 && q.z<size-1 && solid(q.x,q.z))
                candidates[count++] = q;
        }
        if (count == 0) { stack.pop_back(); continue; }
        // mt19937 output is specified by C++; the small modulo bias is
        // irrelevant to this non-statistical maze generator.
        const Cell q = candidates[rng() % static_cast<unsigned>(count)];
        cells_[index({(p.x+q.x)/2,(p.z+q.z)/2})] = 0;
        cells_[index(q)] = 0;
        stack.push_back(q);
    }
    // BFS visits cells in nondecreasing shortest-path distance. The last
    // visited cell is therefore a farthest reachable exit.
    std::vector<int> distance(cells_.size(),-1);
    std::vector<Cell> queue{spawn()};
    distance[index(spawn())] = 0;
    for (std::size_t head=0;head<queue.size();++head) {
        const Cell p=queue[head];
        exit_=p;
        for (Cell d:directions) {
            Cell q{p.x+d.x,p.z+d.z};
            if (solid(q.x,q.z) || distance[index(q)]!=-1) continue;
            distance[index(q)]=distance[index(p)]+1;
            queue.push_back(q);
        }
    }
}

bool Grid::solid(int x,int z) const {
    // Treat the exterior as solid even if a caller queries outside the grid.
    return x<0 || z<0 || x>=size_ || z>=size_ || cells_[index({x,z})]!=0;
}
Vec2 Grid::center(Cell c) const {
    return {(static_cast<float>(c.x)+0.5f)*cellSize,
            (static_cast<float>(c.z)+0.5f)*cellSize};
}

std::vector<Vertex> buildMesh(const Grid& grid) {
    std::vector<Vertex> vertices;
    // Six non-indexed vertices per quad keep the mesh builder simple. Faces
    // between solid cells never enter the buffer. One draw covers the maze.
    auto quad = [&](Vec3 a,Vec3 b,Vec3 c,Vec3 d,Vec3 n,float m) {
        const Vertex va{a,n,m}, vb{b,n,m}, vc{c,n,m}, vd{d,n,m};
        vertices.insert(vertices.end(),{va,vb,vc,va,vc,vd});
    };
    for (int z=0;z<grid.size();++z) for (int x=0;x<grid.size();++x) {
        if (grid.solid(x,z)) continue;
        const float a=static_cast<float>(x)*cellSize,b=a+cellSize;
        const float c=static_cast<float>(z)*cellSize,d=c+cellSize,h=wallHeight;
        const bool exit = Cell{x,z}==grid.exit();
        quad({a,0,c},{a,0,d},{b,0,d},{b,0,c},{0,1,0},exit?3.f:1.f);
        quad({a,h,c},{b,h,c},{b,h,d},{a,h,d},{0,-1,0},2.f);
        const float wall=exit?4.f:0.f;
        if (grid.solid(x-1,z)) quad({a,0,c},{a,h,c},{a,h,d},{a,0,d},{1,0,0},wall);
        if (grid.solid(x+1,z)) quad({b,0,d},{b,h,d},{b,h,c},{b,0,c},{-1,0,0},wall);
        if (grid.solid(x,z-1)) quad({b,0,c},{b,h,c},{a,h,c},{a,0,c},{0,0,1},wall);
        if (grid.solid(x,z+1)) quad({a,0,d},{a,h,d},{b,h,d},{b,0,d},{0,0,-1},wall);
    }
    return vertices;
}

bool blocked(const Grid& grid, Vec2 p, float radius) {
    const float extent=static_cast<float>(grid.size())*cellSize;
    if (!std::isfinite(p.x) || !std::isfinite(p.z) || !std::isfinite(radius) || radius<=0 ||
        p.x-radius<0 || p.z-radius<0 || p.x+radius>=extent || p.z+radius>=extent) return true;
    const auto tile=[](float x){return static_cast<int>(std::floor(x/cellSize));};
    for(int z=tile(p.z-radius);z<=tile(p.z+radius);++z)
        for(int x=tile(p.x-radius);x<=tile(p.x+radius);++x) {
            if (!grid.solid(x,z)) continue;
            const float l=static_cast<float>(x)*cellSize,t=static_cast<float>(z)*cellSize;
            const float dx=p.x-std::clamp(p.x,l,l+cellSize);
            const float dz=p.z-std::clamp(p.z,t,t+cellSize);
            if (dx*dx+dz*dz<radius*radius) return true;
        }
    return false;
}

Vec2 move(const Grid& grid, Vec2 p, Vec2 displacement) {
    // Split large movements into small increments; resolve X then Z to slide
    // along walls instead of stopping the entire movement at a collision.
    const float length=std::hypot(displacement.x,displacement.z);
    if (!std::isfinite(length) || length>cellSize*static_cast<float>(grid.size())) return p;
    const int steps=std::max(1,static_cast<int>(std::ceil(length/(playerRadius*0.5f))));
    const float dx=displacement.x/static_cast<float>(steps),dz=displacement.z/static_cast<float>(steps);
    for(int i=0;i<steps;++i) {
        if (!blocked(grid,{p.x+dx,p.z})) p.x+=dx;
        if (!blocked(grid,{p.x,p.z+dz})) p.z+=dz;
    }
    return p;
}

Mat4 viewProjection(Vec2 p,float yaw,float pitch,float aspect) {
    // Right-handed camera; the Vulkan clip volume uses Z in [0,1]. Flip Y
    // in projection rather than using a negative viewport height.
    const Vec3 eye{p.x,eyeHeight,p.z};
    const Vec3 f{std::cos(pitch)*std::cos(yaw),std::sin(pitch),std::cos(pitch)*std::sin(yaw)};
    const Vec3 s=unit(cross(f,{0,1,0})),u=cross(s,f);
    const Mat4 view{s.x,u.x,-f.x,0, s.y,u.y,-f.y,0, s.z,u.z,-f.z,0,
                    -dot(s,eye),-dot(u,eye),dot(f,eye),1};
    constexpr float near=0.05f,far=120.f;
    const float scale=1.f/std::tan(70.f*std::numbers::pi_v<float>/360.f);
    Mat4 projection{};
    projection[0]=scale/aspect; projection[5]=-scale;
    projection[10]=far/(near-far); projection[11]=-1;
    projection[14]=far*near/(near-far);
    return multiply(projection,view);
}
} // namespace maze
