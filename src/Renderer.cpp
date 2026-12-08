#include "Renderer.hpp"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace maze {
namespace {
void check(VkResult result, const char* operation) {
    if (result != VK_SUCCESS)
        throw std::runtime_error(std::string(operation)+" failed: VkResult "+std::to_string(result));
}
// Value-initialize Vulkan structures and set the required type tag.
template<class T> T info(VkStructureType type) { T value{}; value.sType=type; return value; }

template<class T> bool hasExtension(const std::vector<T>& extensions,const char* name) {
    return std::any_of(extensions.begin(),extensions.end(),[&](const auto& e){return std::strcmp(e.extensionName,name)==0;});
}
std::vector<VkExtensionProperties> deviceExtensions(VkPhysicalDevice device) {
    uint32_t count=0;
    check(vkEnumerateDeviceExtensionProperties(device,nullptr,&count,nullptr),"Enumerate device extensions");
    std::vector<VkExtensionProperties> result(count);
    check(vkEnumerateDeviceExtensionProperties(device,nullptr,&count,result.data()),"Read device extensions");
    result.resize(count);
    return result;
}
VKAPI_ATTR VkBool32 VKAPI_CALL validation(VkDebugUtilsMessageSeverityFlagBitsEXT,
    VkDebugUtilsMessageTypeFlagsEXT,const VkDebugUtilsMessengerCallbackDataEXT* data,void*) {
    std::cerr << "[Vulkan] " << data->pMessage << '\n';
    return VK_FALSE;
}
VkDebugUtilsMessengerCreateInfoEXT debugInfo() {
    auto ci=info<VkDebugUtilsMessengerCreateInfoEXT>(VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT);
    ci.messageSeverity=VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT|VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    ci.messageType=VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT|VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT|VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    ci.pfnUserCallback=validation;
    return ci;
}
std::vector<uint32_t> readShader(const char* name) {
    const std::string path=std::string(MAZE_SHADER_DIR)+"/"+name;
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    if (!file) throw std::runtime_error("Cannot open shader: "+path);
    const auto size=static_cast<std::streamoff>(file.tellg());
    if (size<=0 || size%4!=0) throw std::runtime_error("Invalid SPIR-V file: "+path);
    std::vector<uint32_t> code(static_cast<std::size_t>(size/4));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(code.data()),static_cast<std::streamsize>(size)))
        throw std::runtime_error("Cannot read shader: "+path);
    return code;
}
struct PushConstants { Mat4 viewProjection; std::array<float,4> eye; };
static_assert(sizeof(PushConstants)==80);
static_assert(sizeof(Vertex)==28);
} // namespace

Renderer::Renderer(GLFWwindow* window,const std::vector<Vertex>& vertices):window_(window) {
    try {
        createInstance();
        check(glfwCreateWindowSurface(instance_,window_,nullptr,&surface_),"Create window surface");
        createDevice();
        createCommands();
        upload(vertices);
        createSwapchain();
    } catch (...) {
        // The destructor is not invoked when a constructor throws.
        cleanup();
        throw;
    }
}
Renderer::~Renderer() { cleanup(); }

void Renderer::createInstance() {
    uint32_t count=0;
    check(vkEnumerateInstanceExtensionProperties(nullptr,&count,nullptr),"Enumerate instance extensions");
    std::vector<VkExtensionProperties> available(count);
    check(vkEnumerateInstanceExtensionProperties(nullptr,&count,available.data()),"Read instance extensions");
    const char** required=glfwGetRequiredInstanceExtensions(&count);
    if (!required || count==0) throw std::runtime_error("GLFW cannot provide Vulkan surface extensions.");
    std::vector<const char*> extensions(required,required+count);
    auto ci=info<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
    // MoltenVK devices are not enumerated unless portability is opted into.
    if (hasExtension(available,VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) {
        extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        ci.flags|=VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
    std::vector<const char*> layers;
    auto debugCI=debugInfo();
#ifndef NDEBUG
    check(vkEnumerateInstanceLayerProperties(&count,nullptr),"Enumerate layers");
    std::vector<VkLayerProperties> availableLayers(count);
    check(vkEnumerateInstanceLayerProperties(&count,availableLayers.data()),"Read layers");
    if (std::any_of(availableLayers.begin(),availableLayers.end(),[](const auto& l){return std::strcmp(l.layerName,"VK_LAYER_KHRONOS_validation")==0;}))
        layers.push_back("VK_LAYER_KHRONOS_validation");
    else std::cerr<<"Validation layer not installed.\n";
    if (hasExtension(available,VK_EXT_DEBUG_UTILS_EXTENSION_NAME)) {
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        ci.pNext=&debugCI;
    }
#endif
    auto app=info<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
    app.pApplicationName="Labyrinth";
    app.applicationVersion=VK_MAKE_VERSION(1,0,0);
    app.apiVersion=VK_API_VERSION_1_2;
    ci.pApplicationInfo=&app;
    ci.enabledExtensionCount=static_cast<uint32_t>(extensions.size());
    ci.ppEnabledExtensionNames=extensions.data();
    ci.enabledLayerCount=static_cast<uint32_t>(layers.size());
    ci.ppEnabledLayerNames=layers.data();
    check(vkCreateInstance(&ci,nullptr,&instance_),"Create Vulkan instance");
    if (ci.pNext) {
        auto create=reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance_,"vkCreateDebugUtilsMessengerEXT"));
        if (create) check(create(instance_,&debugCI,nullptr,&debug_),"Create debug messenger");
    }
}

void Renderer::createDevice() {
    uint32_t count=0;
    check(vkEnumeratePhysicalDevices(instance_,&count,nullptr),"Enumerate GPUs");
    std::vector<VkPhysicalDevice> devices(count);
    check(vkEnumeratePhysicalDevices(instance_,&count,devices.data()),"Read GPUs");
    // Prefer a single queue family that can render and present. Separate
    // families are supported using concurrent swapchain image sharing.
    int bestScore=-1;
    for (auto gpu:devices) {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(gpu,&props);
        if (props.apiVersion<VK_API_VERSION_1_2 || !hasExtension(deviceExtensions(gpu),VK_KHR_SWAPCHAIN_EXTENSION_NAME)) continue;
        uint32_t n=0;
        vkGetPhysicalDeviceQueueFamilyProperties(gpu,&n,nullptr);
        std::vector<VkQueueFamilyProperties> queues(n);
        vkGetPhysicalDeviceQueueFamilyProperties(gpu,&n,queues.data());
        int g=-1,p=-1;
        for (uint32_t i=0;i<n;++i) {
            if (queues[i].queueCount==0) continue;
            VkBool32 supports=VK_FALSE;
            check(vkGetPhysicalDeviceSurfaceSupportKHR(gpu,i,surface_,&supports),"Query presentation support");
            const bool graphics=(queues[i].queueFlags&VK_QUEUE_GRAPHICS_BIT)!=0;
            if (graphics && supports) {g=p=static_cast<int>(i);break;}
            if (graphics && g<0) g=static_cast<int>(i);
            if (supports && p<0) p=static_cast<int>(i);
        }
        uint32_t formats=0,modes=0;
        check(vkGetPhysicalDeviceSurfaceFormatsKHR(gpu,surface_,&formats,nullptr),"Query surface formats");
        check(vkGetPhysicalDeviceSurfacePresentModesKHR(gpu,surface_,&modes,nullptr),"Query present modes");
        if (g<0 || p<0 || formats==0 || modes==0) continue;
        VkFormat depth=VK_FORMAT_UNDEFINED;
        for (VkFormat candidate:{VK_FORMAT_D32_SFLOAT,VK_FORMAT_D16_UNORM}) {
            VkFormatProperties fp{};vkGetPhysicalDeviceFormatProperties(gpu,candidate,&fp);
            if (fp.optimalTilingFeatures&VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {depth=candidate;break;}
        }
        if (depth==VK_FORMAT_UNDEFINED) continue;
        const int score=(props.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU?100:0)+(g==p?10:0);
        if (score>bestScore) {
            bestScore=score;physical_=gpu;graphicsFamily_=static_cast<uint32_t>(g);presentFamily_=static_cast<uint32_t>(p);depthFormat_=depth;
        }
    }
    if (!physical_) throw std::runtime_error("No Vulkan 1.2 graphics device with presentation support.");
    VkPhysicalDeviceProperties properties{};vkGetPhysicalDeviceProperties(physical_,&properties);
    std::cout<<"GPU: "<<properties.deviceName<<'\n';
    float priority=1.f;
    std::vector<VkDeviceQueueCreateInfo> queues;
    for (uint32_t family:{graphicsFamily_,presentFamily_}) {
        if (!queues.empty() && queues.front().queueFamilyIndex==family) continue;
        auto q=info<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
        q.queueFamilyIndex=family;q.queueCount=1;q.pQueuePriorities=&priority;queues.push_back(q);
    }
    std::vector<const char*> extensions{VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    // This extension is mandatory if advertised by a portability device.
    if (hasExtension(deviceExtensions(physical_),"VK_KHR_portability_subset"))
        extensions.push_back("VK_KHR_portability_subset");
    auto ci=info<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
    ci.queueCreateInfoCount=static_cast<uint32_t>(queues.size());ci.pQueueCreateInfos=queues.data();
    ci.enabledExtensionCount=static_cast<uint32_t>(extensions.size());ci.ppEnabledExtensionNames=extensions.data();
    check(vkCreateDevice(physical_,&ci,nullptr,&device_),"Create logical device");
    vkGetDeviceQueue(device_,graphicsFamily_,0,&graphics_);
    vkGetDeviceQueue(device_,presentFamily_,0,&present_);
}

void Renderer::createCommands() {
    auto pool=info<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    pool.queueFamilyIndex=graphicsFamily_;pool.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    check(vkCreateCommandPool(device_,&pool,nullptr,&commandPool_),"Create command pool");
    auto alloc=info<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
    alloc.commandPool=commandPool_;alloc.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;alloc.commandBufferCount=1;
    check(vkAllocateCommandBuffers(device_,&alloc,&command_),"Allocate command buffer");
    auto fence=info<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
    fence.flags=VK_FENCE_CREATE_SIGNALED_BIT;
    check(vkCreateFence(device_,&fence,nullptr,&fence_),"Create frame fence");
    auto sem=info<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
    check(vkCreateSemaphore(device_,&sem,nullptr,&acquired_),"Create acquire semaphore");
}

uint32_t Renderer::memoryType(uint32_t bits,VkMemoryPropertyFlags flags) const {
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(physical_,&memory);
    for (uint32_t i=0;i<memory.memoryTypeCount;++i)
        if ((bits&(1u<<i)) && (memory.memoryTypes[i].propertyFlags&flags)==flags) return i;
    throw std::runtime_error("No suitable Vulkan memory type.");
}
void Renderer::upload(const std::vector<Vertex>& vertices) {
    if (vertices.empty()) throw std::runtime_error("Maze mesh is empty.");
    vertexCount_=static_cast<uint32_t>(vertices.size());
    const auto bytes=static_cast<VkDeviceSize>(vertices.size()*sizeof(Vertex));
    auto buffer=info<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    buffer.size=bytes;buffer.usage=VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;buffer.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
    check(vkCreateBuffer(device_,&buffer,nullptr,&vertexBuffer_),"Create vertex buffer");
    VkMemoryRequirements requirements{};vkGetBufferMemoryRequirements(device_,vertexBuffer_,&requirements);
    auto alloc=info<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    alloc.allocationSize=requirements.size;
    // The mesh is small and uploaded once. Host-visible coherent memory avoids
    // a staging path and is a reasonable compromise for this assignment.
    alloc.memoryTypeIndex=memoryType(requirements.memoryTypeBits,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    check(vkAllocateMemory(device_,&alloc,nullptr,&vertexMemory_),"Allocate vertex memory");
    check(vkBindBufferMemory(device_,vertexBuffer_,vertexMemory_,0),"Bind vertex memory");
    void* mapped=nullptr;
    check(vkMapMemory(device_,vertexMemory_,0,bytes,0,&mapped),"Map vertex memory");
    std::memcpy(mapped,vertices.data(),static_cast<std::size_t>(bytes));
    vkUnmapMemory(device_,vertexMemory_);
}
VkImageView Renderer::imageView(VkImage image,VkFormat format,VkImageAspectFlags aspect) {
    auto ci=info<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
    ci.image=image;ci.viewType=VK_IMAGE_VIEW_TYPE_2D;ci.format=format;
    ci.subresourceRange={aspect,0,1,0,1};
    VkImageView view{};
    check(vkCreateImageView(device_,&ci,nullptr,&view),"Create image view");return view;
}

void Renderer::createSwapchain() {
    glfwGetFramebufferSize(window_,&framebufferWidth_,&framebufferHeight_);
    if (framebufferWidth_==0 || framebufferHeight_==0) return;
    VkSurfaceCapabilitiesKHR caps{};
    check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_,surface_,&caps),"Query surface capabilities");
    uint32_t count=0;
    check(vkGetPhysicalDeviceSurfaceFormatsKHR(physical_,surface_,&count,nullptr),"Enumerate surface formats");
    if (!count) throw std::runtime_error("Surface has no formats.");
    std::vector<VkSurfaceFormatKHR> formats(count);
    check(vkGetPhysicalDeviceSurfaceFormatsKHR(physical_,surface_,&count,formats.data()),"Read surface formats");
    VkSurfaceFormatKHR chosen=formats.front();
    for (auto format:formats) {
        if ((format.format==VK_FORMAT_B8G8R8A8_SRGB || format.format==VK_FORMAT_R8G8B8A8_SRGB) && format.colorSpace==VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {chosen=format;break;}
    }
    if (chosen.format==VK_FORMAT_UNDEFINED) chosen.format=VK_FORMAT_B8G8R8A8_SRGB;
    colorFormat_=chosen.format;
    extent_=caps.currentExtent;
    if (extent_.width==std::numeric_limits<uint32_t>::max()) {
        extent_.width=std::clamp(static_cast<uint32_t>(framebufferWidth_),caps.minImageExtent.width,caps.maxImageExtent.width);
        extent_.height=std::clamp(static_cast<uint32_t>(framebufferHeight_),caps.minImageExtent.height,caps.maxImageExtent.height);
    }
    if (!extent_.width || !extent_.height) return;
    if (!(caps.supportedUsageFlags&VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)) throw std::runtime_error("Surface cannot be a color attachment.");
    uint32_t imageCount=caps.minImageCount+1;
    if (caps.maxImageCount && imageCount>caps.maxImageCount) imageCount=caps.maxImageCount;
    auto ci=info<VkSwapchainCreateInfoKHR>(VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR);
    ci.surface=surface_;ci.minImageCount=imageCount;ci.imageFormat=colorFormat_;ci.imageColorSpace=chosen.colorSpace;
    ci.imageExtent=extent_;ci.imageArrayLayers=1;ci.imageUsage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    const uint32_t families[]={graphicsFamily_,presentFamily_};
    if (graphicsFamily_!=presentFamily_) {
        ci.imageSharingMode=VK_SHARING_MODE_CONCURRENT;ci.queueFamilyIndexCount=2;ci.pQueueFamilyIndices=families;
    } else ci.imageSharingMode=VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform=caps.currentTransform;
    for (auto alpha:{VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR})
        if (caps.supportedCompositeAlpha&alpha) {ci.compositeAlpha=alpha;break;}
    ci.presentMode=VK_PRESENT_MODE_FIFO_KHR; // Guaranteed support; VSync.
    ci.clipped=VK_TRUE;
    check(vkCreateSwapchainKHR(device_,&ci,nullptr,&swapchain_),"Create swapchain");
    check(vkGetSwapchainImagesKHR(device_,swapchain_,&count,nullptr),"Count swapchain images");
    std::vector<VkImage> images(count);
    check(vkGetSwapchainImagesKHR(device_,swapchain_,&count,images.data()),"Get swapchain images");
    images.resize(count);views_.reserve(count);framebuffers_.reserve(count);rendered_.reserve(count);
    for (auto image:images) views_.push_back(imageView(image,colorFormat_,VK_IMAGE_ASPECT_COLOR_BIT));
    createRenderPass();createDepth();createPipeline();
    auto sem=info<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
    for (auto view:views_) {
        const VkImageView attachments[]={view,depthView_};
        auto fb=info<VkFramebufferCreateInfo>(VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO);
        fb.renderPass=renderPass_;fb.attachmentCount=2;fb.pAttachments=attachments;
        fb.width=extent_.width;fb.height=extent_.height;fb.layers=1;
        VkFramebuffer framebuffer{};check(vkCreateFramebuffer(device_,&fb,nullptr,&framebuffer),"Create framebuffer");
        framebuffers_.push_back(framebuffer);
        VkSemaphore finished{};check(vkCreateSemaphore(device_,&sem,nullptr,&finished),"Create present semaphore");
        rendered_.push_back(finished);
    }
}

void Renderer::createRenderPass() {
    VkAttachmentDescription attachments[2]{};
    auto& color=attachments[0];color.format=colorFormat_;color.samples=VK_SAMPLE_COUNT_1_BIT;
    color.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;color.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
    color.stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;color.stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;color.finalLayout=VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    auto& depth=attachments[1];depth.format=depthFormat_;depth.samples=VK_SAMPLE_COUNT_1_BIT;
    depth.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;depth.storeOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;depth.stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;depth.finalLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    VkAttachmentReference colorRef{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference depthRef{1,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};subpass.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount=1;subpass.pColorAttachments=&colorRef;subpass.pDepthStencilAttachment=&depthRef;
    VkSubpassDependency dependency{};dependency.srcSubpass=VK_SUBPASS_EXTERNAL;dependency.dstSubpass=0;
    dependency.srcStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT|VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dependency.dstStageMask=dependency.srcStageMask;
    dependency.srcAccessMask=VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dependency.dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    auto ci=info<VkRenderPassCreateInfo>(VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO);
    ci.attachmentCount=2;ci.pAttachments=attachments;ci.subpassCount=1;ci.pSubpasses=&subpass;
    ci.dependencyCount=1;ci.pDependencies=&dependency;
    check(vkCreateRenderPass(device_,&ci,nullptr,&renderPass_),"Create render pass");
}
void Renderer::createDepth() {
    auto image=info<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
    image.imageType=VK_IMAGE_TYPE_2D;image.format=depthFormat_;image.extent={extent_.width,extent_.height,1};
    image.mipLevels=1;image.arrayLayers=1;image.samples=VK_SAMPLE_COUNT_1_BIT;image.tiling=VK_IMAGE_TILING_OPTIMAL;
    image.usage=VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;image.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
    image.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
    check(vkCreateImage(device_,&image,nullptr,&depth_),"Create depth image");
    VkMemoryRequirements req{};vkGetImageMemoryRequirements(device_,depth_,&req);
    auto alloc=info<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    alloc.allocationSize=req.size;alloc.memoryTypeIndex=memoryType(req.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    check(vkAllocateMemory(device_,&alloc,nullptr,&depthMemory_),"Allocate depth memory");
    check(vkBindImageMemory(device_,depth_,depthMemory_,0),"Bind depth memory");
    depthView_=imageView(depth_,depthFormat_,VK_IMAGE_ASPECT_DEPTH_BIT);
}

void Renderer::createPipeline() {
    VkShaderModule vert{},frag{};
    auto makeShader=[&](const char* name,VkShaderModule& module) {
        const auto code=readShader(name);
        auto ci=info<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
        ci.codeSize=code.size()*sizeof(uint32_t);ci.pCode=code.data();
        check(vkCreateShaderModule(device_,&ci,nullptr,&module),"Create shader module");
    };
    try {
        makeShader("maze.vert.spv",vert);makeShader("maze.frag.spv",frag);
        auto vertex=info<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO);
        vertex.stage=VK_SHADER_STAGE_VERTEX_BIT;vertex.module=vert;vertex.pName="main";
        auto fragment=vertex;fragment.stage=VK_SHADER_STAGE_FRAGMENT_BIT;fragment.module=frag;
        // sRGB attachments encode linear fragment output automatically. For
        // the common UNORM fallback, perform the conversion in the shader.
        VkBool32 manualGamma=(colorFormat_!=VK_FORMAT_B8G8R8A8_SRGB && colorFormat_!=VK_FORMAT_R8G8B8A8_SRGB)?VK_TRUE:VK_FALSE;
        VkSpecializationMapEntry gammaEntry{0,0,sizeof(manualGamma)};
        VkSpecializationInfo gamma{1,&gammaEntry,sizeof(manualGamma),&manualGamma};
        fragment.pSpecializationInfo=&gamma;
        const VkPipelineShaderStageCreateInfo stages[]={vertex,fragment};
        const VkVertexInputBindingDescription binding{0,sizeof(Vertex),VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attributes[]={
            {0,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(Vertex,position)},
            {1,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(Vertex,normal)},
            {2,0,VK_FORMAT_R32_SFLOAT,offsetof(Vertex,material)}
        };
        auto input=info<VkPipelineVertexInputStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO);
        input.vertexBindingDescriptionCount=1;input.pVertexBindingDescriptions=&binding;
        input.vertexAttributeDescriptionCount=3;input.pVertexAttributeDescriptions=attributes;
        auto assembly=info<VkPipelineInputAssemblyStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO);
        assembly.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        auto viewport=info<VkPipelineViewportStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO);
        viewport.viewportCount=1;viewport.scissorCount=1;
        auto raster=info<VkPipelineRasterizationStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO);
        raster.polygonMode=VK_POLYGON_MODE_FILL;raster.cullMode=VK_CULL_MODE_BACK_BIT;
        raster.frontFace=VK_FRONT_FACE_COUNTER_CLOCKWISE;raster.lineWidth=1.f;
        auto samples=info<VkPipelineMultisampleStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO);
        samples.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        auto depth=info<VkPipelineDepthStencilStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO);
        depth.depthTestEnable=VK_TRUE;depth.depthWriteEnable=VK_TRUE;depth.depthCompareOp=VK_COMPARE_OP_LESS;
        VkPipelineColorBlendAttachmentState attachment{};
        attachment.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
        auto blend=info<VkPipelineColorBlendStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO);
        blend.attachmentCount=1;blend.pAttachments=&attachment;
        const VkDynamicState dynamicStates[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
        auto dynamic=info<VkPipelineDynamicStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO);
        dynamic.dynamicStateCount=2;dynamic.pDynamicStates=dynamicStates;
        // 80 bytes fits Vulkan's guaranteed 128-byte push constant minimum.
        // A descriptor set and uniform buffer would add complexity here.
        VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,0,sizeof(PushConstants)};
        auto layout=info<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
        layout.pushConstantRangeCount=1;layout.pPushConstantRanges=&range;
        check(vkCreatePipelineLayout(device_,&layout,nullptr,&layout_),"Create pipeline layout");
        auto ci=info<VkGraphicsPipelineCreateInfo>(VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO);
        ci.stageCount=2;ci.pStages=stages;ci.pVertexInputState=&input;ci.pInputAssemblyState=&assembly;
        ci.pViewportState=&viewport;ci.pRasterizationState=&raster;ci.pMultisampleState=&samples;
        ci.pDepthStencilState=&depth;ci.pColorBlendState=&blend;ci.pDynamicState=&dynamic;
        ci.layout=layout_;ci.renderPass=renderPass_;ci.subpass=0;
        check(vkCreateGraphicsPipelines(device_,VK_NULL_HANDLE,1,&ci,nullptr,&pipeline_),"Create graphics pipeline");
    } catch (...) {
        if (vert) vkDestroyShaderModule(device_,vert,nullptr);
        if (frag) vkDestroyShaderModule(device_,frag,nullptr);
        throw;
    }
    vkDestroyShaderModule(device_,vert,nullptr);vkDestroyShaderModule(device_,frag,nullptr);
}

void Renderer::draw(Vec2 position,float yaw,float pitch,bool reached) {
    int w=0,h=0;glfwGetFramebufferSize(window_,&w,&h);
    if (!w || !h) return;
    if (!swapchain_ || w!=framebufferWidth_ || h!=framebufferHeight_) {
        check(vkDeviceWaitIdle(device_),"Wait before resize");
        destroySwapchain();createSwapchain();
        if (!swapchain_) return;
    }
    check(vkWaitForFences(device_,1,&fence_,VK_TRUE,UINT64_MAX),"Wait for frame");
    uint32_t index=0;
    VkResult result=vkAcquireNextImageKHR(device_,swapchain_,UINT64_MAX,acquired_,VK_NULL_HANDLE,&index);
    // Do not reset the fence before acquisition: an out-of-date swapchain
    // would return without submitting anything to signal that fence.
    if (result==VK_ERROR_OUT_OF_DATE_KHR) {
        check(vkDeviceWaitIdle(device_),"Wait before swapchain recreation");
        destroySwapchain();createSwapchain();return;
    }
    const bool suboptimal=result==VK_SUBOPTIMAL_KHR;
    if (!suboptimal) check(result,"Acquire image");
    check(vkResetCommandBuffer(command_,0),"Reset command buffer");
    auto begin=info<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(command_,&begin),"Begin command buffer");
    VkClearValue clear[2]{};
    clear[0].color={{0.015f,0.022f,0.027f,1.f}};clear[1].depthStencil={1.f,0};
    auto render=info<VkRenderPassBeginInfo>(VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO);
    render.renderPass=renderPass_;render.framebuffer=framebuffers_[index];render.renderArea={{0,0},extent_};
    render.clearValueCount=2;render.pClearValues=clear;
    vkCmdBeginRenderPass(command_,&render,VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(command_,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline_);
    VkViewport viewport{0,0,static_cast<float>(extent_.width),static_cast<float>(extent_.height),0,1};
    VkRect2D scissor{{0,0},extent_};
    vkCmdSetViewport(command_,0,1,&viewport);vkCmdSetScissor(command_,0,1,&scissor);
    const VkDeviceSize offset=0;
    vkCmdBindVertexBuffers(command_,0,1,&vertexBuffer_,&offset);
    PushConstants push{viewProjection(position,yaw,pitch,viewport.width/viewport.height),{position.x,eyeHeight,position.z,reached?1.f:0.f}};
    vkCmdPushConstants(command_,layout_,VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,0,sizeof(push),&push);
    vkCmdDraw(command_,vertexCount_,1,0,0);
    vkCmdEndRenderPass(command_);
    check(vkEndCommandBuffer(command_),"End command buffer");
    check(vkResetFences(device_,1,&fence_),"Reset frame fence");
    const VkPipelineStageFlags waitStage=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    auto submit=info<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
    submit.waitSemaphoreCount=1;submit.pWaitSemaphores=&acquired_;submit.pWaitDstStageMask=&waitStage;
    submit.commandBufferCount=1;submit.pCommandBuffers=&command_;
    submit.signalSemaphoreCount=1;submit.pSignalSemaphores=&rendered_[index];
    check(vkQueueSubmit(graphics_,1,&submit,fence_),"Submit frame");
    auto present=info<VkPresentInfoKHR>(VK_STRUCTURE_TYPE_PRESENT_INFO_KHR);
    present.waitSemaphoreCount=1;present.pWaitSemaphores=&rendered_[index];
    present.swapchainCount=1;present.pSwapchains=&swapchain_;present.pImageIndices=&index;
    result=vkQueuePresentKHR(present_,&present);
    if (result!=VK_ERROR_OUT_OF_DATE_KHR && result!=VK_SUBOPTIMAL_KHR) check(result,"Present frame");
    if (suboptimal || result==VK_ERROR_OUT_OF_DATE_KHR || result==VK_SUBOPTIMAL_KHR) {
        check(vkDeviceWaitIdle(device_),"Wait before swapchain recreation");
        destroySwapchain();createSwapchain();
    }
}

void Renderer::destroySwapchain() noexcept {
    // Framebuffers reference image views; pipelines reference the render
    // pass and layout. Destroy dependants before their backing resources.
    for (auto fb:framebuffers_) vkDestroyFramebuffer(device_,fb,nullptr);
    framebuffers_.clear();
    for (auto sem:rendered_) vkDestroySemaphore(device_,sem,nullptr);
    rendered_.clear();
    if (pipeline_) vkDestroyPipeline(device_,pipeline_,nullptr);
    if (layout_) vkDestroyPipelineLayout(device_,layout_,nullptr);
    if (renderPass_) vkDestroyRenderPass(device_,renderPass_,nullptr);
    if (depthView_) vkDestroyImageView(device_,depthView_,nullptr);
    if (depth_) vkDestroyImage(device_,depth_,nullptr);
    if (depthMemory_) vkFreeMemory(device_,depthMemory_,nullptr);
    for (auto view:views_) vkDestroyImageView(device_,view,nullptr);
    views_.clear();
    if (swapchain_) vkDestroySwapchainKHR(device_,swapchain_,nullptr);
    pipeline_={};layout_={};renderPass_={};depthView_={};depth_={};depthMemory_={};swapchain_={};
}
void Renderer::cleanup() noexcept {
    if (device_) {
        vkDeviceWaitIdle(device_);
        // Free the recorded command buffer before destroying referenced resources.
        if (commandPool_) vkDestroyCommandPool(device_,commandPool_,nullptr);
        destroySwapchain();
        if (acquired_) vkDestroySemaphore(device_,acquired_,nullptr);
        if (fence_) vkDestroyFence(device_,fence_,nullptr);
        if (vertexBuffer_) vkDestroyBuffer(device_,vertexBuffer_,nullptr);
        if (vertexMemory_) vkFreeMemory(device_,vertexMemory_,nullptr);
        vkDestroyDevice(device_,nullptr);
    }
    if (surface_) vkDestroySurfaceKHR(instance_,surface_,nullptr);
    if (debug_) {
        auto destroy=reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance_,"vkDestroyDebugUtilsMessengerEXT"));
        if (destroy) destroy(instance_,debug_,nullptr);
    }
    if (instance_) vkDestroyInstance(instance_,nullptr);
}
} // namespace maze
