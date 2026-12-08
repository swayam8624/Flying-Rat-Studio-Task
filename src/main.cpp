#include "Maze.hpp"
#include "Renderer.hpp"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <numbers>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace {
struct Options { int size=15; std::uint32_t seed=std::random_device{}(); unsigned frames=0; };
template<class T> T number(std::string_view s) {
    T v{};const auto result=std::from_chars(s.data(),s.data()+s.size(),v);
    if(result.ec!=std::errc{} || result.ptr!=s.data()+s.size()) throw std::invalid_argument("Invalid number: "+std::string(s));
    return v;
}
Options options(int argc,char** argv) {
    Options o;
    for(int i=1;i<argc;++i) {
        const std::string_view arg=argv[i];
        if(arg=="--help") {
            std::cout<<"Usage: labyrinth [--size odd 5..127] [--seed uint32] [--frames count]\n";
            std::exit(EXIT_SUCCESS);
        }
        if(i+1==argc) throw std::invalid_argument("Missing value for "+std::string(arg));
        const std::string_view value=argv[++i];
        if(arg=="--size") o.size=number<int>(value);
        else if(arg=="--seed") o.seed=number<std::uint32_t>(value);
        else if(arg=="--frames") o.frames=number<unsigned>(value);
        else throw std::invalid_argument("Unknown option: "+std::string(arg));
    }
    return o;
}
struct Glfw {
    Glfw() {
        glfwSetErrorCallback([](int code,const char* text){std::cerr<<"GLFW "<<code<<": "<<text<<'\n';});
        // Use the same loader as the Vulkan renderer (GLFW 3.4+).
        glfwInitVulkanLoader(vkGetInstanceProcAddr);
        if(!glfwInit()) throw std::runtime_error("GLFW initialization failed.");
    }
    ~Glfw(){glfwTerminate();}
    Glfw(const Glfw&)=delete;
    Glfw& operator=(const Glfw&)=delete;
};
}
int main(int argc,char** argv) {
    try {
        const auto config=options(argc,argv);
        const maze::Grid grid(config.size,config.seed);
        const auto vertices=maze::buildMesh(grid);
        std::cout<<"Maze "<<grid.size()<<"x"<<grid.size()<<", seed "<<config.seed
                 <<", "<<vertices.size()/3<<" triangles, one draw call per frame\n";
        Glfw glfw;
        if(!glfwVulkanSupported()) throw std::runtime_error("Vulkan loader/driver not available.");
        glfwWindowHint(GLFW_CLIENT_API,GLFW_NO_API);
        glfwWindowHint(GLFW_RESIZABLE,GLFW_TRUE);
        std::unique_ptr<GLFWwindow,decltype(&glfwDestroyWindow)> window(
            glfwCreateWindow(1280,720,"Labyrinth - Procedural Maze",nullptr,nullptr),glfwDestroyWindow);
        if(!window) throw std::runtime_error("Window creation failed.");
        maze::Renderer renderer(window.get(),vertices);
        auto position=grid.center(grid.spawn());
        const auto goal=grid.center(grid.exit());
        // Face the first open corridor on startup rather than a solid wall.
        float yaw=grid.solid(2,1)?std::numbers::pi_v<float>/2.f:0.f;
        float pitch=0.f;
        bool captured=true,reached=false,tabWasDown=false,firstMouse=true;
        glfwSetInputMode(window.get(),GLFW_CURSOR,GLFW_CURSOR_DISABLED);
        if(glfwRawMouseMotionSupported()) glfwSetInputMode(window.get(),GLFW_RAW_MOUSE_MOTION,GLFW_TRUE);
        double previousX=0,previousY=0;
        auto previous=std::chrono::steady_clock::now();
        unsigned frames=0;
        const auto down=[&](int key){return glfwGetKey(window.get(),key)==GLFW_PRESS;};
        while(!glfwWindowShouldClose(window.get())) {
            glfwPollEvents();
            if(down(GLFW_KEY_ESCAPE)) break;
            const bool focused=glfwGetWindowAttrib(window.get(),GLFW_FOCUSED)==GLFW_TRUE;
            const bool tab=down(GLFW_KEY_TAB);
            if(tab && !tabWasDown && focused) {
                captured=!captured;
                glfwSetInputMode(window.get(),GLFW_CURSOR,captured?GLFW_CURSOR_DISABLED:GLFW_CURSOR_NORMAL);
                firstMouse=true;
            }
            tabWasDown=tab;
            int width=0,height=0;glfwGetFramebufferSize(window.get(),&width,&height);
            if(!width || !height) {glfwWaitEventsTimeout(0.1);previous=std::chrono::steady_clock::now();firstMouse=true;continue;}
            const auto now=std::chrono::steady_clock::now();
            // Clamp after stalls; collision substeps handle normal movement.
            const float dt=std::clamp(std::chrono::duration<float>(now-previous).count(),0.f,0.05f);
            previous=now;
            double x=0,y=0;glfwGetCursorPos(window.get(),&x,&y);
            if(focused && captured) {
                if(!firstMouse) {
                    constexpr float sensitivity=0.0022f;
                    yaw=std::remainder(yaw+static_cast<float>(x-previousX)*sensitivity,2.f*std::numbers::pi_v<float>);
                    pitch=std::clamp(pitch-static_cast<float>(y-previousY)*sensitivity,-1.54f,1.54f);
                }
                firstMouse=false;
                const float forward=static_cast<float>(down(GLFW_KEY_W))-static_cast<float>(down(GLFW_KEY_S));
                const float strafe=static_cast<float>(down(GLFW_KEY_D))-static_cast<float>(down(GLFW_KEY_A));
                const float magnitude=std::hypot(forward,strafe);
                if(magnitude>0.f) {
                    const float speed=3.2f*dt/magnitude;
                    // Horizontal camera basis: pitch must not affect walking.
                    position=maze::move(grid,position,{
                        speed*(forward*std::cos(yaw)-strafe*std::sin(yaw)),
                        speed*(forward*std::sin(yaw)+strafe*std::cos(yaw))});
                }
            } else firstMouse=true;
            previousX=x;previousY=y;
            if(!reached && std::hypot(position.x-goal.x,position.z-goal.z)<0.65f) {
                reached=true;
                glfwSetWindowTitle(window.get(),"Labyrinth - Exit reached!");
                std::cout<<"Exit reached.\n";
            }
            renderer.draw(position,yaw,pitch,reached);
            if(config.frames && ++frames>=config.frames) break;
        }
        return EXIT_SUCCESS;
    } catch(const std::exception& error) {
        std::cerr<<"Error: "<<error.what()<<'\n';return EXIT_FAILURE;
    }
}
