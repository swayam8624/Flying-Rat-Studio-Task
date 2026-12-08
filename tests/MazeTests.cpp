#include "Maze.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace {
void require(bool condition,const char* message) {
    // Unlike assert(), this also checks Release builds.
    if(!condition) throw std::runtime_error(message);
}
void testGrid(int size,std::uint32_t seed) {
    const maze::Grid g(size,seed),copy(size,seed);
    int count=0,edges=0,faces=0;
    constexpr maze::Cell dirs[]={{1,0},{-1,0},{0,1},{0,-1}};
    for(int z=0;z<size;++z) for(int x=0;x<size;++x) {
        const bool wall=g.solid(x,z);
        require(wall==copy.solid(x,z),"Seed not reproducible");
        if(x==0 || z==0 || x==size-1 || z==size-1) require(wall,"Open boundary");
        if(wall) continue;
        ++count;
        if(!g.solid(x+1,z)) ++edges;
        if(!g.solid(x,z+1)) ++edges;
        for(auto d:dirs) if(g.solid(x+d.x,z+d.z)) ++faces;
        require(!maze::blocked(g,g.center({x,z})),"Blocked corridor center");
    }
    require(edges==count-1,"Maze is not a tree");
    const auto index=[size](maze::Cell c){return c.z*size+c.x;};
    std::vector<int> distance(static_cast<std::size_t>(size*size),-1);
    std::vector<maze::Cell> queue{g.spawn()};distance[index(g.spawn())]=0;
    int maxDistance=0;
    for(std::size_t i=0;i<queue.size();++i) {
        auto p=queue[i];maxDistance=distance[index(p)];
        for(auto d:dirs) {
            maze::Cell q{p.x+d.x,p.z+d.z};
            if(g.solid(q.x,q.z) || distance[index(q)]!=-1) continue;
            distance[index(q)]=distance[index(p)]+1;queue.push_back(q);
        }
    }
    require(static_cast<int>(queue.size())==count,"Disconnected corridor");
    require(distance[index(g.exit())]==maxDistance,"Exit is not farthest");
    require(g.exit()==copy.exit(),"Exit not reproducible");
    const auto mesh=maze::buildMesh(g);
    require(mesh.size()==static_cast<std::size_t>(6*(2*count+faces)),"Incorrect exposed face count");
    int exitFloor=0;
    for(std::size_t i=0;i<mesh.size();i+=3) {
        const auto a=mesh[i],b=mesh[i+1],c=mesh[i+2];
        const maze::Vec3 u{b.position.x-a.position.x,b.position.y-a.position.y,b.position.z-a.position.z};
        const maze::Vec3 v{c.position.x-a.position.x,c.position.y-a.position.y,c.position.z-a.position.z};
        const maze::Vec3 cross{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};
        require(cross.x*a.normal.x+cross.y*a.normal.y+cross.z*a.normal.z>0,"Wrong triangle winding or degenerate triangle");
        if(a.material==3.f) ++exitFloor;
    }
    require(exitFloor==2,"Missing exit floor");
    const auto p=g.center(g.spawn());
    require(maze::blocked(g,{-1,p.z}),"Outside not blocked");
    require(maze::blocked(g,{std::numeric_limits<float>::infinity(),p.z}),"Nonfinite position accepted");
    const auto left=maze::move(g,p,{-10,0});
    require(!maze::blocked(g,left) && left.x>=maze::cellSize+maze::playerRadius-0.001f,"Wall tunnelling");
    auto position=p;
    for(int i=0;i<100;++i) {
        position=maze::move(g,position,{std::sin(static_cast<float>(i))*0.8f,std::cos(static_cast<float>(i))*0.8f});
        require(!maze::blocked(g,position),"Movement penetrated a wall");
    }
}
void testCamera() {
    const maze::Vec2 p{3,3};
    const auto m=maze::viewProjection(p,0,0,16.f/9.f);
    auto transform=[&](float x,float y,float z){
        std::array<float,4> out{};
        for(int r=0;r<4;++r) out[r]=m[r]*x+m[4+r]*y+m[8+r]*z+m[12+r];
        return out;
    };
    const auto near=transform(3.05f,maze::eyeHeight,3),far=transform(123.f,maze::eyeHeight,3);
    require(near[3]>0 && std::abs(near[2]/near[3])<0.0001f,"Incorrect Vulkan near depth");
    require(std::abs(far[2]/far[3]-1)<0.0001f,"Incorrect Vulkan far depth");
    const auto right=transform(5,maze::eyeHeight,4),up=transform(5,maze::eyeHeight+0.5f,3);
    require(right[0]>0 && up[1]<0,"Incorrect camera axes / Y flip");
}
}
int main() {
    try {
        int cases=0;
        for(int size:{5,15,31,63,127}) for(std::uint32_t seed=0;seed<32;++seed) {testGrid(size,seed);++cases;}
        testCamera();
        bool invalidRejected=false;
        try { const maze::Grid invalid(10,1); } catch(const std::invalid_argument&) {invalidRejected=true;}
        require(invalidRejected,"Even grid size accepted");
        std::cout<<cases<<" maze cases, camera and invalid-size checks passed.\n";
        return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
