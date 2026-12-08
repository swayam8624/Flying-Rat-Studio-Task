#pragma once
#include "Maze.hpp"
#include <vulkan/vulkan.h>
#include <vector>
struct GLFWwindow;

namespace maze {
// One frame in flight: a single command buffer, fence and depth attachment.
// Present semaphores belong to swapchain images, not to CPU frames.
class Renderer {
public:
    Renderer(GLFWwindow* window, const std::vector<Vertex>& vertices);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    void draw(Vec2 position, float yaw, float pitch, bool reached);
private:
    GLFWwindow* window_;
    VkInstance instance_{};
    VkDebugUtilsMessengerEXT debug_{};
    VkSurfaceKHR surface_{};
    VkPhysicalDevice physical_{};
    VkDevice device_{};
    std::uint32_t graphicsFamily_{}, presentFamily_{};
    VkQueue graphics_{}, present_{};
    VkSwapchainKHR swapchain_{};
    VkFormat colorFormat_{}, depthFormat_{};
    VkExtent2D extent_{};
    std::vector<VkImageView> views_;
    std::vector<VkFramebuffer> framebuffers_;
    std::vector<VkSemaphore> rendered_;
    VkImage depth_{};
    VkDeviceMemory depthMemory_{};
    VkImageView depthView_{};
    VkRenderPass renderPass_{};
    VkPipelineLayout layout_{};
    VkPipeline pipeline_{};
    VkBuffer vertexBuffer_{};
    VkDeviceMemory vertexMemory_{};
    std::uint32_t vertexCount_{};
    VkCommandPool commandPool_{};
    VkCommandBuffer command_{};
    VkFence fence_{};
    VkSemaphore acquired_{};
    int framebufferWidth_{}, framebufferHeight_{};

    void createInstance();
    void createDevice();
    void createCommands();
    void upload(const std::vector<Vertex>& vertices);
    void createSwapchain();
    void createRenderPass();
    void createDepth();
    void createPipeline();
    void destroySwapchain() noexcept;
    void cleanup() noexcept;
    std::uint32_t memoryType(std::uint32_t bits, VkMemoryPropertyFlags flags) const;
    VkImageView imageView(VkImage image, VkFormat format, VkImageAspectFlags aspect);
};
} // namespace maze
