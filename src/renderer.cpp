#include "renderer.hpp"
#include "shipwreck_mesh.hpp"
#include "voyage_mesh.hpp"
#include "voyage_reef.hpp"
#include "voyage_surface.hpp"
#include "storage.hpp"
#include "whale_mesh.hpp"
#include "wayland_desktop.hpp"
#include "x11_desktop.hpp"
#include <SDL.h>
#include <SDL_vulkan.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vulkan/vulkan.h>
namespace tank {
static void check(VkResult r, const char *what) {
    if (r != VK_SUCCESS)
        throw std::runtime_error(std::string(what) + " (Vulkan result " + std::to_string(r) + ")");
}
struct Buffer {
    VkBuffer handle{};
    VkDeviceMemory memory{};
    void *mapped{};
    VkDeviceSize size{};
};
struct Image {
    VkImage handle{};
    VkImageView view{};
    VkDeviceMemory memory{};
    VkFramebuffer fb{};
};
struct Push {
    std::array<float, 4> screen{}, camera{}, settings{}, biome{};
};
struct PlumeUniforms {
    static constexpr int cols = 31, rows = 20;
    std::array<float, 4> meta{};
    std::array<float, 4> tap{};
    std::array<std::array<float, 4>, 12> vents{};
    std::array<std::array<float, 4>, cols * rows> flow{};
};
struct BioLightUniforms {
    std::array<float, 4> meta{}; // x = count
    std::array<std::array<float, 4>, 16> posRad{};
    std::array<std::array<float, 4>, 16> colInt{};
};
struct SedimentUniforms {
    std::array<float, 4> domain{};
    std::array<float, 4> params{};
    std::array<std::array<float, 4>, 16> flow{};
    std::array<std::array<float, 4>, 48> impPos{};
    std::array<std::array<float, 4>, 48> impVel{};
    std::array<std::array<float, 4>, 48> impMeta{};
};
struct Renderer::Impl {
    SDL_Window *window{};
    WaylandDesktop *waylandDesktop{};
    X11Embedded *x11Embedded{};
    int width{}, height{};
    bool dirty{};
    bool headless{};
    uint32_t errors{};
    VkInstance instance{};
    VkDebugUtilsMessengerEXT messenger{};
    PFN_vkSetDebugUtilsObjectNameEXT setDebugNameFn{};
    PFN_vkCmdBeginDebugUtilsLabelEXT beginLabelFn{};
    PFN_vkCmdEndDebugUtilsLabelEXT endLabelFn{};
    VkSurfaceKHR surface{};
    VkPhysicalDevice physical{};
    VkPhysicalDeviceProperties properties{};
    VkDevice device{};
    VkQueue queue{};
    VkQueue computeQueue{};
    VkBool32 anisotropy{};
    VkBool32 bcCompression{};
    bool computeSupported = false, timestampsSupported = false, timingAvailable = false;
    unsigned queuesRequested = 1, timestampBits = 0;
    enum TimingPass : uint32_t {
        TP_Frame = 0,
        TP_Bake,
        TP_Plume,
        TP_Sediment,
        TP_Background,
        TP_World,
        TP_Voyage,
        TP_Blur,
        TP_Composite,
        TP_UI,
        TP_Count
    };
    double gpuMs{};
    double lastFieldMs{};
    GpuPassTimings passTimings{};
    uint32_t timingWrittenMask = 0;
    VkQueryPool timingPool{};
    VkQueryPool fieldTimingPool{};
    uint32_t family{};
    VkSwapchainKHR swapchain{};
    VkFormat outputFormat = VK_FORMAT_R8G8B8A8_UNORM;
    std::vector<VkImage> swapImages;
    std::vector<VkImageView> swapViews;
    std::vector<VkFramebuffer> swapFrames;
    std::vector<VkSemaphore> finished;
    VkSemaphore available{};
    VkFence fence{};
    VkCommandPool pool{};
    VkCommandBuffer cmd{};
    VkRenderPass hdrPass{}, outputPass{};
    VkDescriptorSetLayout sampleLayout{}, composeLayout{}, worldLayout{};
    VkDescriptorPool descriptors{};
    VkDescriptorSet sceneSet{}, blurSet{}, composeSet{}, fontSet{}, worldSetA{}, worldSetB{};
    VkPipelineLayout samplePipelineLayout{}, composePipelineLayout{}, worldPipelineLayout{};
    VkPipelineCache pipelineCache{};
    bool hadPipelineCache = false, pipelineCacheDirty = false;
    size_t loadedCacheBytes = 0;
    static constexpr int biomeCount = int(biomes.size());
    VkPipeline schoolPipeline{}, shoalPipeline{};
    Buffer schoolInstances, schoolIndices;
    std::array<VkPipeline, biomeCount> backgroundPipelines{};
    std::array<VkPipeline, biomeCount> worldPipelines{};
    std::array<VkPipeline, biomeCount> composePipelines{};
    VkPipeline vaultCopyPipeline{}, blurPipeline{}, uiPipeline{};
    VkSampler sampler{}, noiseSampler{};
    Image smokeNoise, gradients, sharedNoise3D;
    Image scene, bloomA, bloomB, font, output, plumeA, plumeB;
    Image sedimentA, sedimentB, sedimentTmp;
    Image rockGeo, rockNorm, rockMat, rockBg;
    struct BonePush {
        std::array<float, 4> camera, eye;
        std::array<std::array<float, 4>, 3> rows;
    };
    Image boneDepth;
    Buffer boneBuffer, boneStaging;
    VkFramebuffer boneFrames[2]{};
    VkRenderPass boneBakePass{};
    VkPipelineLayout boneLayout{};
    VkPipeline bonePipeline{};
    Buffer vertices, uiVertices, bioLightsUbo;
    Buffer staticVertices, staticStaging;
    std::weak_ptr<const std::vector<Vertex>> uploadedStatic;
    int sceneW{}, sceneH{}, bloomW{}, bloomH{};
    float currentRenderScale = 1.f;
    bool bloomReady = false;
    static constexpr int plumeW = 256, plumeH = 160;
    VkDescriptorSetLayout plumeLayout{};
    VkDescriptorPool plumePool{};
    VkDescriptorSet plumeSetAB{}, plumeSetBA{};
    VkPipelineLayout plumePipelineLayout{};
    VkPipeline plumePipeline{};
    Buffer plumeUbo;
    int plumeIndex = 0, lastPlumeBiome = -1;
    uint32_t lastPlumeSeed = 0;
    float plumeSimTime = 0.f;
    static constexpr int sedW = 160, sedH = 32, sedD = 56;
    VkDescriptorSetLayout sedimentLayout{};
    VkDescriptorPool sedimentPool{};
    VkDescriptorSet sedPredA{}, sedCorrAB{}, sedPredB{}, sedCorrBA{};
    VkPipelineLayout sedimentPipelineLayout{};
    VkPipeline sedimentPipeline{};
    Buffer sedimentUbo;
    int sedimentIndex = 0, lastSedimentBiome = -1;
    uint32_t lastSedimentSeed = 0;
    float sedimentSimTime = 0.f;
    float sedimentWidth = 0.f;
    VkDescriptorSetLayout rockBakeLayout{};
    VkDescriptorPool rockBakePool{};
    VkDescriptorSet rockBakeSet{};
    VkPipelineLayout rockBakePipelineLayout{};
    std::array<VkPipeline, 3> rockBakePipelines{};
    struct RockCacheKey {
        int biome{-1}, quality{-1}, w{}, h{};
        float camX{}, camY{}, camW{}, camH{};
        float p0{}, p1{}, p2{}, extentX{};
        bool valid = false;
    } rockCacheKey;
    VkDescriptorSetLayout fieldLayout{};
    VkDescriptorPool fieldPool{};
    VkDescriptorSet fieldSet{};
    VkPipelineLayout fieldPipelineLayout{};
    VkPipeline fieldPipeline{};
    VkCommandBuffer fieldCmd{};
    VkFence fieldFence{};
    Buffer fieldInput, fieldOutput, fieldSource;
    static VKAPI_ATTR VkBool32 VKAPI_CALL debug(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                VkDebugUtilsMessageTypeFlagsEXT,
                                                const VkDebugUtilsMessengerCallbackDataEXT *d, void *data) {
        if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
            static_cast<Impl *>(data)->errors++;
        std::cerr << "Vulkan validation: " << d->pMessage << '\n';
        return VK_FALSE;
    }
    template <typename Handle>
    void nameObject(VkObjectType type, Handle handle, const char *name) const {
        if (!setDebugNameFn || !device || !handle || !name)
            return;
        VkDebugUtilsObjectNameInfoEXT info{VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT};
        info.objectType = type;
        info.objectHandle = reinterpret_cast<uint64_t>(handle);
        info.pObjectName = name;
        setDebugNameFn(device, &info);
    }
    struct DebugScope {
        const Impl *self{};
        VkCommandBuffer cb{};
        DebugScope(const Impl *s, VkCommandBuffer c, const char *name, float r = 0.25f, float g = 0.65f,
                   float b = 0.85f)
            : self(s), cb(c) {
            if (self && self->beginLabelFn && cb && name) {
                VkDebugUtilsLabelEXT label{VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT};
                label.pLabelName = name;
                label.color[0] = r;
                label.color[1] = g;
                label.color[2] = b;
                label.color[3] = 1.f;
                self->beginLabelFn(cb, &label);
            }
        }
        ~DebugScope() {
            if (self && self->endLabelFn && cb)
                self->endLabelFn(cb);
        }
        DebugScope(const DebugScope &) = delete;
        DebugScope &operator=(const DebugScope &) = delete;
    };
    double timestampDeltaMs(uint64_t startTick, uint64_t endTick) const {
        uint64_t mask = timestampBits >= 64 ? ~uint64_t(0) : (uint64_t(1) << timestampBits) - 1;
        return double((endTick - startTick) & mask) * properties.limits.timestampPeriod / 1e6;
    }
    void beginTiming(TimingPass pass, VkPipelineStageFlagBits stage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT) {
        if (timingPool)
            vkCmdWriteTimestamp(cmd, stage, timingPool, pass * 2);
    }
    void endTiming(TimingPass pass, VkPipelineStageFlagBits stage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT) {
        if (timingPool) {
            vkCmdWriteTimestamp(cmd, stage, timingPool, pass * 2 + 1);
            timingWrittenMask |= (1u << uint32_t(pass));
        }
    }
    int tryMemoryType(uint32_t bits, VkMemoryPropertyFlags flags) {
        VkPhysicalDeviceMemoryProperties p;
        vkGetPhysicalDeviceMemoryProperties(physical, &p);
        for (uint32_t i = 0; i < p.memoryTypeCount; i++)
            if ((bits & (1u << i)) && (p.memoryTypes[i].propertyFlags & flags) == flags)
                return int(i);
        return -1;
    }
    uint32_t memoryType(uint32_t bits, VkMemoryPropertyFlags flags) {
        int idx = tryMemoryType(bits, flags);
        if (idx >= 0)
            return uint32_t(idx);
        throw std::runtime_error("No suitable Vulkan memory type");
    }
    Buffer buffer(VkDeviceSize size, VkBufferUsageFlags usage, bool map = true, bool hostReadback = false) {
        Buffer b;
        b.size = size;
        VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        ci.size = size;
        ci.usage = usage;
        ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateBuffer(device, &ci, nullptr, &b.handle), "create buffer");
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device, b.handle, &req);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = req.size;
        VkResult allocRes = VK_ERROR_OUT_OF_DEVICE_MEMORY;
        if (!map) {
            ai.memoryTypeIndex = memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            allocRes = vkAllocateMemory(device, &ai, nullptr, &b.memory);
        } else {
            // Prefer cached host memory for CPU readback; prefer host-visible VRAM (BAR) for
            // GPU-read dynamic vertex/uniform/storage buffers so draw calls avoid PCIe reads.
            const VkMemoryPropertyFlags hostCoherent =
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            int preferred = -1;
            if (hostReadback || (usage & VK_BUFFER_USAGE_TRANSFER_DST_BIT))
                preferred = tryMemoryType(req.memoryTypeBits, hostCoherent | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
            else if (usage & (VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
                              VK_BUFFER_USAGE_STORAGE_BUFFER_BIT))
                preferred = tryMemoryType(req.memoryTypeBits, hostCoherent | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            if (preferred >= 0) {
                ai.memoryTypeIndex = uint32_t(preferred);
                allocRes = vkAllocateMemory(device, &ai, nullptr, &b.memory);
            }
            if (allocRes != VK_SUCCESS) {
                ai.memoryTypeIndex = memoryType(req.memoryTypeBits, hostCoherent);
                allocRes = vkAllocateMemory(device, &ai, nullptr, &b.memory);
            }
        }
        check(allocRes, "allocate buffer memory");
        check(vkBindBufferMemory(device, b.handle, b.memory, 0), "bind buffer memory");
        if (map)
            check(vkMapMemory(device, b.memory, 0, size, 0, &b.mapped), "map buffer");
        return b;
    }
    void destroy(Buffer &b) {
        if (b.mapped)
            vkUnmapMemory(device, b.memory);
        if (b.handle)
            vkDestroyBuffer(device, b.handle, nullptr);
        if (b.memory)
            vkFreeMemory(device, b.memory, nullptr);
        b = {};
    }
    void destroy(Image &i) {
        if (i.fb)
            vkDestroyFramebuffer(device, i.fb, nullptr);
        if (i.view)
            vkDestroyImageView(device, i.view, nullptr);
        if (i.handle)
            vkDestroyImage(device, i.handle, nullptr);
        if (i.memory)
            vkFreeMemory(device, i.memory, nullptr);
        i = {};
    }
    VkImageView imageView(VkImage image, VkFormat format, VkImageViewType type = VK_IMAGE_VIEW_TYPE_2D, uint32_t levels = 1) {
        VkImageViewCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        ci.image = image;
        ci.viewType = type;
        ci.format = format;
        bool isDepth = format == VK_FORMAT_D32_SFLOAT || format == VK_FORMAT_D16_UNORM;
        ci.subresourceRange = {isDepth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT,
                               0, levels, 0, 1};
        VkImageView v;
        check(vkCreateImageView(device, &ci, nullptr, &v), "create image view");
        return v;
    }
    Image image(int w, int h, VkFormat format, VkImageUsageFlags usage, uint32_t levels = 1,
                VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT) {
        Image i;
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = format;
        ci.extent = {uint32_t(w), uint32_t(h), 1};
        ci.mipLevels = levels;
        ci.arrayLayers = 1;
        ci.samples = samples;
        ci.tiling = VK_IMAGE_TILING_OPTIMAL;
        ci.usage = usage;
        ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateImage(device, &ci, nullptr, &i.handle), "create image");
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(device, i.handle, &req);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = req.size;
        ai.memoryTypeIndex = memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        check(vkAllocateMemory(device, &ai, nullptr, &i.memory), "allocate image memory");
        check(vkBindImageMemory(device, i.handle, i.memory, 0), "bind image memory");
        i.view = imageView(i.handle, format, VK_IMAGE_VIEW_TYPE_2D, levels);
        return i;
    }
    Image image3D(int w, int h, int d, VkFormat format, VkImageUsageFlags usage) {
        Image i;
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_3D;
        ci.format = format;
        ci.extent = {uint32_t(w), uint32_t(h), uint32_t(d)};
        ci.mipLevels = 1;
        ci.arrayLayers = 1;
        ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.tiling = VK_IMAGE_TILING_OPTIMAL;
        ci.usage = usage;
        ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateImage(device, &ci, nullptr, &i.handle), "create 3D image");
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(device, i.handle, &req);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = req.size;
        ai.memoryTypeIndex = memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        check(vkAllocateMemory(device, &ai, nullptr, &i.memory), "allocate 3D image memory");
        check(vkBindImageMemory(device, i.handle, i.memory, 0), "bind 3D image memory");
        i.view = imageView(i.handle, format, VK_IMAGE_VIEW_TYPE_3D);
        return i;
    }
    VkFramebuffer framebuffer(VkImageView view, VkRenderPass pass, int w, int h) {
        VkFramebufferCreateInfo ci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        ci.renderPass = pass;
        ci.attachmentCount = 1;
        ci.pAttachments = &view;
        ci.width = w;
        ci.height = h;
        ci.layers = 1;
        VkFramebuffer f;
        check(vkCreateFramebuffer(device, &ci, nullptr, &f), "create framebuffer");
        return f;
    }
    void beginCommand() {
        check(vkResetCommandBuffer(cmd, 0), "reset command buffer");
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(cmd, &bi), "begin command buffer");
    }
    void submitImmediate() {
        check(vkEndCommandBuffer(cmd), "end command buffer");
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmd;
        check(vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE), "submit upload");
        check(vkQueueWaitIdle(queue), "wait for upload");
    }
    void barrier(VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout, VkAccessFlags srcAccess,
                 VkAccessFlags dstAccess, VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage, uint32_t levels = 1) {
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.srcAccessMask = srcAccess;
        b.dstAccessMask = dstAccess;
        b.oldLayout = oldLayout;
        b.newLayout = newLayout;
        b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image;
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1};
        vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &b);
    }
    void createInstance(bool validation) {
        std::vector<const char *> extensions, layers;
        if (waylandDesktop) {
            extensions = {VK_KHR_SURFACE_EXTENSION_NAME, "VK_KHR_wayland_surface"};
        } else if (x11Embedded) {
            extensions = {VK_KHR_SURFACE_EXTENSION_NAME, "VK_KHR_xlib_surface"};
        } else if (window) {
            unsigned n = 0;
            if (!SDL_Vulkan_GetInstanceExtensions(window, &n, nullptr))
                throw std::runtime_error(SDL_GetError());
            extensions.resize(n);
            SDL_Vulkan_GetInstanceExtensions(window, &n, extensions.data());
        }
        if (validation) {
            uint32_t n = 0;
            check(vkEnumerateInstanceLayerProperties(&n, nullptr), "enumerate validation layers");
            std::vector<VkLayerProperties> all(n);
            check(vkEnumerateInstanceLayerProperties(&n, all.data()), "enumerate validation layers");
            for (auto &l : all)
                if (std::strcmp(l.layerName, "VK_LAYER_KHRONOS_validation") == 0)
                    layers.push_back("VK_LAYER_KHRONOS_validation");
            if (layers.empty())
                std::cerr
                    << "Validation layer is unavailable; install vulkan-validation-layers to enable it.\n";
        }
        bool hasDebugUtils = false;
        {
            uint32_t extCount = 0;
            if (vkEnumerateInstanceExtensionProperties(nullptr, &extCount, nullptr) == VK_SUCCESS && extCount) {
                std::vector<VkExtensionProperties> availableExt(extCount);
                if (vkEnumerateInstanceExtensionProperties(nullptr, &extCount, availableExt.data()) == VK_SUCCESS) {
                    for (const auto &e : availableExt) {
                        if (std::strcmp(e.extensionName, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) == 0) {
                            hasDebugUtils = true;
                            break;
                        }
                    }
                }
            }
            if (hasDebugUtils || !layers.empty()) {
                bool alreadyListed = false;
                for (const char *ext : extensions)
                    if (std::strcmp(ext, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) == 0)
                        alreadyListed = true;
                if (!alreadyListed)
                    extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
                hasDebugUtils = true;
            }
        }
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName = "Digital Fish Tank";
        app.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
        app.pEngineName = "Abyss";
        app.apiVersion = VK_API_VERSION_1_1;
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ci.pApplicationInfo = &app;
        ci.enabledExtensionCount = uint32_t(extensions.size());
        ci.ppEnabledExtensionNames = extensions.data();
        ci.enabledLayerCount = uint32_t(layers.size());
        ci.ppEnabledLayerNames = layers.data();
        check(vkCreateInstance(&ci, nullptr, &instance), "create Vulkan instance");
        if (hasDebugUtils) {
            setDebugNameFn = reinterpret_cast<PFN_vkSetDebugUtilsObjectNameEXT>(
                vkGetInstanceProcAddr(instance, "vkSetDebugUtilsObjectNameEXT"));
            beginLabelFn = reinterpret_cast<PFN_vkCmdBeginDebugUtilsLabelEXT>(
                vkGetInstanceProcAddr(instance, "vkCmdBeginDebugUtilsLabelEXT"));
            endLabelFn = reinterpret_cast<PFN_vkCmdEndDebugUtilsLabelEXT>(
                vkGetInstanceProcAddr(instance, "vkCmdEndDebugUtilsLabelEXT"));
        }
        if (!layers.empty()) {
            VkDebugUtilsMessengerCreateInfoEXT d{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
            d.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                                VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
            d.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                            VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
            d.pfnUserCallback = debug;
            d.pUserData = this;
            auto fn = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
            if (fn)
                check(fn(instance, &d, nullptr, &messenger), "create validation messenger");
        }
        if (waylandDesktop)
            surface = waylandDesktop->createVulkanSurface(instance);
        else if (x11Embedded)
            surface = x11Embedded->createVulkanSurface(instance);
        else if (window && !SDL_Vulkan_CreateSurface(window, instance, &surface))
            throw std::runtime_error(SDL_GetError());
    }
    void selectDevice() {
        uint32_t n = 0;
        VkResult result = vkEnumeratePhysicalDevices(instance, &n, nullptr);
        if (result != VK_SUCCESS || !n)
            throw std::runtime_error(
                "No Vulkan device is accessible. Check the NVIDIA driver and access to /dev/nvidia* or "
                "/dev/dri. Use --preview for a CPU image or --simulate for the ecosystem alone.");
        std::vector<VkPhysicalDevice> all(n);
        check(vkEnumeratePhysicalDevices(instance, &n, all.data()), "enumerate GPUs");
        int best = -1;
        for (auto gpu : all) {
            VkPhysicalDeviceProperties p;
            vkGetPhysicalDeviceProperties(gpu, &p);
            uint32_t count = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, nullptr);
            std::vector<VkQueueFamilyProperties> queues(count);
            vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, queues.data());
            for (uint32_t i = 0; i < count; i++) {
                VkBool32 present = VK_TRUE;
                if (surface)
                    check(vkGetPhysicalDeviceSurfaceSupportKHR(gpu, i, surface, &present),
                          "query presentation support");
                if (!(queues[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) || !present)
                    continue;
                VkFormatProperties fp;
                vkGetPhysicalDeviceFormatProperties(gpu, VK_FORMAT_R16G16B16A16_SFLOAT, &fp);
                VkFormatFeatureFlags needed = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
                                              VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT |
                                              VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
                if ((fp.optimalTilingFeatures & needed) != needed)
                    continue;
                int score = (p.vendorID == 0x10de ? 10000 : 0) +
                            (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 1000 : 0) +
                            int(p.limits.maxImageDimension2D / 1024);
                if (score > best) {
                    best = score;
                    physical = gpu;
                    properties = p;
                    family = i;
                    computeSupported = (queues[i].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0;
                    timestampsSupported = queues[i].timestampValidBits > 0;
                    timestampBits = queues[i].timestampValidBits;
                    queuesRequested = computeSupported && queues[i].queueCount > 1 ? 2 : 1;
                }
            }
        }
        if (!physical)
            throw std::runtime_error(
                "No Vulkan graphics queue supports the required HDR rendering and presentation.");
        std::cout << "Vulkan device: " << properties.deviceName << "\n";
        std::array<float, 2> priority = {1, 1};
        VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        qi.queueFamilyIndex = family;
        qi.queueCount = queuesRequested;
        qi.pQueuePriorities = priority.data();
        const char *extension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        VkPhysicalDeviceFeatures availableFeatures{}, features{};
        vkGetPhysicalDeviceFeatures(physical, &availableFeatures);
        anisotropy = features.samplerAnisotropy = availableFeatures.samplerAnisotropy;
        bcCompression = features.textureCompressionBC = availableFeatures.textureCompressionBC;
        di.pEnabledFeatures = &features;
        di.queueCreateInfoCount = 1;
        di.pQueueCreateInfos = &qi;
        if (surface) {
            di.enabledExtensionCount = 1;
            di.ppEnabledExtensionNames = &extension;
        }
        check(vkCreateDevice(physical, &di, nullptr, &device), "create logical device");
        vkGetDeviceQueue(device, family, 0, &queue);
        vkGetDeviceQueue(device, family, queuesRequested == 2 ? 1 : 0, &computeQueue);
    }
    VkSampleCountFlagBits resolveMsaaSamples(int requested) const {
        VkSampleCountFlags supported =
            properties.limits.framebufferColorSampleCounts & properties.limits.framebufferDepthSampleCounts &
            properties.limits.sampledImageDepthSampleCounts;
        if (requested >= 4 && (supported & VK_SAMPLE_COUNT_4_BIT))
            return VK_SAMPLE_COUNT_4_BIT;
        if (requested >= 2 && (supported & VK_SAMPLE_COUNT_2_BIT))
            return VK_SAMPLE_COUNT_2_BIT;
        return VK_SAMPLE_COUNT_1_BIT;
    }
    VkRenderPass renderPass(VkFormat format, VkImageLayout finalLayout, bool depth = false,
                            VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT,
                            bool storeDepth = false) {
        const bool msaa = samples != VK_SAMPLE_COUNT_1_BIT;
        VkAttachmentDescription attachments[3]{};
        auto &a = attachments[0];
        a.format = format;
        a.samples = samples;
        a.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        a.storeOp = msaa ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
        a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        a.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        a.finalLayout = msaa ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : finalLayout;
        VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference resolveRef{2, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1;
        sub.pColorAttachments = &ref;
        if (msaa)
            sub.pResolveAttachments = &resolveRef;
        std::array<VkSubpassDependency, 2> deps{};
        deps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
        deps[0].dstSubpass = 0;
        deps[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        deps[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        deps[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
        deps[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        deps[0].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
        deps[1].srcSubpass = 0;
        deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
        deps[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        deps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        deps[1].dstStageMask = finalLayout == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                                   ? VK_PIPELINE_STAGE_TRANSFER_BIT
                                   : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        deps[1].dstAccessMask = finalLayout == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                                    ? VK_ACCESS_TRANSFER_READ_BIT
                                    : VK_ACCESS_SHADER_READ_BIT;
        deps[1].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
        VkRenderPassCreateInfo ci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        VkAttachmentReference z{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        if (depth) {
            attachments[1] = a;
            attachments[1].format = VK_FORMAT_D32_SFLOAT;
            attachments[1].samples = samples;
            attachments[1].storeOp = storeDepth ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
            attachments[1].finalLayout = storeDepth ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : z.layout;
            sub.pDepthStencilAttachment = &z;
            deps[0].dstStageMask |= VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
            deps[0].dstAccessMask |= VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            if (storeDepth) {
                deps[1].srcStageMask |= VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
                deps[1].srcAccessMask |= VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
                deps[1].dstStageMask |= VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
                deps[1].dstAccessMask |= VK_ACCESS_SHADER_READ_BIT;
            }
        }
        if (msaa) {
            auto &r = attachments[2];
            r.format = format;
            r.samples = VK_SAMPLE_COUNT_1_BIT;
            r.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            r.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            r.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            r.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            r.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            r.finalLayout = finalLayout;
        }
        ci.attachmentCount = msaa ? 3u : (depth ? 2u : 1u);
        ci.pAttachments = attachments;
        ci.subpassCount = 1;
        ci.pSubpasses = &sub;
        ci.dependencyCount = uint32_t(deps.size());
        ci.pDependencies = deps.data();
        VkRenderPass pass;
        check(vkCreateRenderPass(device, &ci, nullptr, &pass), "create render pass");
        return pass;
    }
    VkShaderModule shader(const char *name) {
        auto filename = std::string(name) + ".spv";
        auto base = resourceDirectory() / "shaders";
        if (const char *dir = std::getenv("TANK_SHADER_DIR"))
            base = dir;
#ifndef _WIN32
        else if (!base.is_absolute() || !std::filesystem::exists(base / filename))
            base = std::filesystem::exists(std::filesystem::path(TANK_SHADER_DIR) / filename)
                       ? TANK_SHADER_DIR
                       : TANK_INSTALL_SHADER_DIR;
#endif
        std::ifstream file(base / filename, std::ios::binary | std::ios::ate);
        if (!file)
            throw std::runtime_error("Cannot load shader " + (base / filename).string() +
                                     ". Build with CMake or set TANK_SHADER_DIR.");
        size_t size = size_t(file.tellg());
        if (size % 4 || size == 0)
            throw std::runtime_error("Invalid SPIR-V shader size");
        std::vector<uint32_t> code(size / 4);
        file.seekg(0);
        file.read(reinterpret_cast<char *>(code.data()), std::streamsize(size));
        VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        ci.codeSize = size;
        ci.pCode = code.data();
        VkShaderModule module;
        check(vkCreateShaderModule(device, &ci, nullptr, &module), "create shader module");
        nameObject(VK_OBJECT_TYPE_SHADER_MODULE, module, name);
        return module;
    }
    VkPipeline pipeline(const char *vert, const char *frag, VkRenderPass pass, VkPipelineLayout layout,
                        bool geometry, bool blend, bool bones = false, int biomeSpec = -1,
                        bool hasRockBake = false, bool school = false) {
        VkVertexInputBindingDescription binding{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
        std::array<VkVertexInputAttributeDescription, 3> attrs = {
            VkVertexInputAttributeDescription{0, 0, VK_FORMAT_R32G32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R32G32_SFLOAT, 8},
            {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16}};
        if (school) {
            binding = {0, sizeof(SardineInstance), VK_VERTEX_INPUT_RATE_INSTANCE};
            for (uint32_t i = 0; i < attrs.size(); ++i)
                attrs[i] = {i, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16 * i};
        }
        if (bones) {
            binding.stride = sizeof(BoneVertex);
            attrs[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};
            attrs[1] = {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12};
            attrs[2] = {2, 0, VK_FORMAT_R32G32_SFLOAT, 24};
        }
        return graphicsPipeline(vert, frag, pass, layout, binding,
                                geometry ? std::span(attrs) : std::span<VkVertexInputAttributeDescription>{},
                                bones ? Depth::Write : Depth::None, blend, school, biomeSpec, hasRockBake, bones);
    }
    enum class Depth { None, Backdrop, Read, Write, Shadow, Prepass, Equal };
    VkPipeline graphicsPipeline(const char *vert, const char *frag, VkRenderPass pass, VkPipelineLayout layout,
                                VkVertexInputBindingDescription binding,
                                std::span<const VkVertexInputAttributeDescription> attrs, Depth mode,
                                bool blend = false, bool school = false, int biomeSpec = -1,
                                bool hasRockBake = false, bool bones = false, bool cullBackCCW = false,
                                VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT) {
        const bool shadow = mode == Depth::Shadow;
        const bool depthOnly = shadow || mode == Depth::Prepass;
        VkShaderModule vs = shader(vert), fs = depthOnly ? VK_NULL_HANDLE : shader(frag);
        std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
        for (auto &s : stages) {
            s.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            s.pName = "main";
        }
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vs;
        // Use the same vertex transform (including shark skinning) for both passes.
        const VkBool32 fromSun = VK_TRUE;
        const VkSpecializationMapEntry sunEntry{0, 0, sizeof(fromSun)};
        const VkSpecializationInfo sunView{1, &sunEntry, sizeof(fromSun), &fromSun};
        if (shadow)
            stages[0].pSpecializationInfo = &sunView;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = fs;
        struct SpecData {
            int32_t biome;
            VkBool32 rockBake;
        } specData{int32_t(biomeSpec), hasRockBake ? VK_TRUE : VK_FALSE};
        std::array<VkSpecializationMapEntry, 2> entries = {
            VkSpecializationMapEntry{0, offsetof(SpecData, biome), sizeof(specData.biome)},
            VkSpecializationMapEntry{1, offsetof(SpecData, rockBake), sizeof(specData.rockBake)}};
        VkSpecializationInfo specialize{};
        if (biomeSpec >= 0) {
            specialize.mapEntryCount = hasRockBake ? 2u : 1u;
            specialize.pMapEntries = entries.data();
            specialize.dataSize = sizeof(specData);
            specialize.pData = &specData;
            stages[1].pSpecializationInfo = &specialize;
        }
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        if (!attrs.empty()) {
            vi.vertexBindingDescriptionCount = 1;
            vi.pVertexBindingDescriptions = &binding;
            vi.vertexAttributeDescriptionCount = uint32_t(attrs.size());
            vi.pVertexAttributeDescriptions = attrs.data();
        }
        VkPipelineInputAssemblyStateCreateInfo ia{
            VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = 1;
        vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = (school || cullBackCCW) ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
        rs.frontFace = school ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rs.lineWidth = 1;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = samples;
        VkPipelineColorBlendAttachmentState attachment{};
        attachment.blendEnable = blend;
        attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        attachment.colorBlendOp = VK_BLEND_OP_ADD;
        attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        attachment.alphaBlendOp = VK_BLEND_OP_ADD;
        attachment.colorWriteMask = mode == Depth::Prepass ? 0u : 15u;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        VkPipelineColorBlendAttachmentState outputs[] = {attachment, attachment, attachment};
        cb.attachmentCount = shadow ? 0 : (bones ? 3 : 1);
        cb.pAttachments = outputs;
        VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        depth.depthTestEnable = mode != Depth::None;
        depth.depthWriteEnable = shadow || mode == Depth::Write || mode == Depth::Prepass;
        // A far-plane backdrop fills only pixels still at the clear depth.
        depth.depthCompareOp = mode == Depth::Backdrop ? VK_COMPARE_OP_LESS_OR_EQUAL
                             : mode == Depth::Equal    ? VK_COMPARE_OP_EQUAL
                                                       : VK_COMPARE_OP_LESS;
        std::array<VkDynamicState, 2> dynamic = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        ds.dynamicStateCount = uint32_t(dynamic.size());
        ds.pDynamicStates = dynamic.data();
        VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        ci.stageCount = depthOnly ? 1u : uint32_t(stages.size());
        ci.pStages = stages.data();
        ci.pVertexInputState = &vi;
        ci.pInputAssemblyState = &ia;
        ci.pViewportState = &vp;
        ci.pRasterizationState = &rs;
        ci.pMultisampleState = &ms;
        ci.pColorBlendState = &cb;
        ci.pDepthStencilState = mode == Depth::None ? nullptr : &depth;
        ci.pDynamicState = &ds;
        ci.layout = layout;
        ci.renderPass = pass;
        VkPipeline out;
        VkResult result = vkCreateGraphicsPipelines(device, pipelineCache, 1, &ci, nullptr, &out);
        vkDestroyShaderModule(device, vs, nullptr);
        vkDestroyShaderModule(device, fs, nullptr);
        check(result, "create graphics pipeline");
        std::string pipeName = std::string(vert) +
                               (depthOnly ? (shadow ? " shadow" : " prepass") : "+" + std::string(frag));
        if (biomeSpec >= 0)
            pipeName += "[b" + std::to_string(biomeSpec) + "]";
        nameObject(VK_OBJECT_TYPE_PIPELINE, out, pipeName.c_str());
        pipelineCacheDirty = true;
        return out;
    }
    void loadPipelineCache() {
        std::vector<char> initialData;
        std::error_code ec;
        auto path = cacheDirectory() / "pipeline_cache.bin";
        if (std::filesystem::is_regular_file(path, ec)) {
            std::ifstream in(path, std::ios::binary | std::ios::ate);
            if (in) {
                auto size = in.tellg();
                if (size > 0 && size < 64 * 1024 * 1024) {
                    initialData.resize(size_t(size));
                    in.seekg(0);
                    if (!in.read(initialData.data(), size))
                        initialData.clear();
                }
            }
        }
        hadPipelineCache = !initialData.empty();
        loadedCacheBytes = initialData.size();
        VkPipelineCacheCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
        ci.initialDataSize = initialData.size();
        ci.pInitialData = initialData.empty() ? nullptr : initialData.data();
        if (vkCreatePipelineCache(device, &ci, nullptr, &pipelineCache) != VK_SUCCESS && !initialData.empty()) {
            hadPipelineCache = false;
            loadedCacheBytes = 0;
            ci.initialDataSize = 0;
            ci.pInitialData = nullptr;
            check(vkCreatePipelineCache(device, &ci, nullptr, &pipelineCache), "create pipeline cache");
        }
    }
    void savePipelineCache() {
        if (!pipelineCache || !pipelineCacheDirty)
            return;
        size_t size = 0;
        if (vkGetPipelineCacheData(device, pipelineCache, &size, nullptr) != VK_SUCCESS || size == 0)
            return;
        if (hadPipelineCache && size == loadedCacheBytes) {
            pipelineCacheDirty = false;
            return;
        }
        std::vector<char> data(size);
        if (vkGetPipelineCacheData(device, pipelineCache, &size, data.data()) != VK_SUCCESS || size == 0)
            return;
        std::error_code ec;
        auto dir = cacheDirectory();
        std::filesystem::create_directories(dir, ec);
        if (ec)
            return;
        auto path = dir / "pipeline_cache.bin";
        auto tmp = dir / "pipeline_cache.bin.tmp";
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            if (!out)
                return;
            out.write(data.data(), std::streamsize(size));
            out.flush();
            if (!out.good())
                return;
        }
        std::filesystem::rename(tmp, path, ec);
        if (ec)
            std::filesystem::remove(tmp, ec);
        else {
            hadPipelineCache = true;
            loadedCacheBytes = size;
            pipelineCacheDirty = false;
        }
    }
    VkDescriptorSetLayout descriptorLayout(int count) {
        std::vector<VkDescriptorSetLayoutBinding> b;
        for (int i = 0; i < count; i++)
            b.push_back({uint32_t(i), VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                         VK_SHADER_STAGE_FRAGMENT_BIT, nullptr});
        VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        ci.bindingCount = uint32_t(b.size());
        ci.pBindings = b.data();
        VkDescriptorSetLayout l;
        check(vkCreateDescriptorSetLayout(device, &ci, nullptr, &l), "create descriptor layout");
        return l;
    }
    VkPipelineLayout pipelineLayout(VkDescriptorSetLayout l) {
        VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Push)};
        VkPipelineLayoutCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        ci.setLayoutCount = 1;
        ci.pSetLayouts = &l;
        ci.pushConstantRangeCount = 1;
        ci.pPushConstantRanges = &range;
        VkPipelineLayout out;
        check(vkCreatePipelineLayout(device, &ci, nullptr, &out), "create pipeline layout");
        return out;
    }
    VkDescriptorSet descriptorSet(VkDescriptorSetLayout l) {
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = descriptors;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &l;
        VkDescriptorSet s;
        check(vkAllocateDescriptorSets(device, &ai, &s), "allocate descriptor set");
        return s;
    }
    void bindImage(VkDescriptorSet set, int binding, VkImageView view, VkSampler custom = {}) {
        VkDescriptorImageInfo imageInfo{custom ? custom : sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet = set;
        w.dstBinding = binding;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        w.pImageInfo = &imageInfo;
        vkUpdateDescriptorSets(device, 1, &w, 0, nullptr);
    }
    void bindRockDescriptors() {
        auto bindWorldRock = [&](VkDescriptorSet set) {
            if (!set || !rockGeo.view)
                return;
            std::array<VkDescriptorImageInfo, 4> infos = {
                VkDescriptorImageInfo{sampler, rockGeo.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {sampler, rockNorm.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {sampler, rockMat.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {sampler, rockBg.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
            std::array<VkWriteDescriptorSet, 4> w{};
            for (uint32_t i = 0; i < 4; i++)
                w[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr,   set,     3u + i,  0, 1,
                        VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &infos[i], nullptr, nullptr};
            vkUpdateDescriptorSets(device, 4, w.data(), 0, nullptr);
        };
        bindWorldRock(worldSetA);
        bindWorldRock(worldSetB);
        if (rockBakeSet && rockGeo.view) {
            std::array<VkDescriptorImageInfo, 4> infos = {
                VkDescriptorImageInfo{VK_NULL_HANDLE, rockGeo.view, VK_IMAGE_LAYOUT_GENERAL},
                {VK_NULL_HANDLE, rockNorm.view, VK_IMAGE_LAYOUT_GENERAL},
                {VK_NULL_HANDLE, rockMat.view, VK_IMAGE_LAYOUT_GENERAL},
                {VK_NULL_HANDLE, rockBg.view, VK_IMAGE_LAYOUT_GENERAL}};
            std::array<VkWriteDescriptorSet, 4> w{};
            for (uint32_t i = 0; i < 4; i++)
                w[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr,   rockBakeSet, i,       0, 1,
                        VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,      &infos[i], nullptr,     nullptr};
            vkUpdateDescriptorSets(device, 4, w.data(), 0, nullptr);
        }
    }
    void createSceneTargets(int sw, int sh) {
        sceneW = std::max(1, sw);
        sceneH = std::max(1, sh);
        bloomW = std::max(1, sceneW / 2);
        bloomH = std::max(1, sceneH / 2);
        bloomReady = false;
        constexpr auto usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        scene = image(sceneW, sceneH, VK_FORMAT_R16G16B16A16_SFLOAT, usage);
        scene.fb = framebuffer(scene.view, hdrPass, sceneW, sceneH);
        bloomA = image(bloomW, bloomH, VK_FORMAT_R16G16B16A16_SFLOAT, usage);
        bloomA.fb = framebuffer(bloomA.view, hdrPass, bloomW, bloomH);
        bloomB = image(bloomW, bloomH, VK_FORMAT_R16G16B16A16_SFLOAT, usage);
        bloomB.fb = framebuffer(bloomB.view, hdrPass, bloomW, bloomH);
        constexpr auto rockUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
            VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        rockGeo = image(sceneW, sceneH, VK_FORMAT_R16G16B16A16_SFLOAT, rockUsage);
        rockNorm = image(sceneW, sceneH, VK_FORMAT_R16G16B16A16_SFLOAT, rockUsage);
        rockMat = image(sceneW, sceneH, VK_FORMAT_R16G16B16A16_SFLOAT, rockUsage);
        rockBg = image(sceneW, sceneH, VK_FORMAT_R16G16B16A16_SFLOAT, rockUsage);
        beginCommand();
        VkClearColorValue zero{};
        VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        for (VkImage img : {rockGeo.handle, rockNorm.handle, rockMat.handle, rockBg.handle}) {
            barrier(img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT);
            vkCmdClearColorImage(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
            barrier(img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        }
        submitImmediate();
        rockCacheKey.valid = false;
        bindImage(sceneSet, 0, scene.view);
        bindImage(blurSet, 0, bloomA.view);
        bindImage(composeSet, 0, scene.view);
        bindImage(composeSet, 1, bloomB.view);
        bindRockDescriptors();
    }
    void drawableSize(int &w, int &h) const {
        if (waylandDesktop) {
            w = waylandDesktop->width();
            h = waylandDesktop->height();
        } else if (x11Embedded) {
            w = x11Embedded->width();
            h = x11Embedded->height();
        } else {
            SDL_Vulkan_GetDrawableSize(window, &w, &h);
        }
    }
    void createOutput() {
        if (surface) {
            VkSurfaceCapabilitiesKHR caps;
            check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical, surface, &caps),
                  "query surface capabilities");
            uint32_t n = 0;
            check(vkGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &n, nullptr),
                  "query surface formats");
            std::vector<VkSurfaceFormatKHR> formats(n);
            check(vkGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &n, formats.data()),
                  "query surface formats");
            if (formats.empty())
                throw std::runtime_error("The window surface has no Vulkan formats");
            VkSurfaceFormatKHR chosen = formats[0];
            bool found = false;
            for (auto f : formats)
                if ((f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) &&
                    f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                    chosen = f;
                    found = true;
                    break;
                }
            if (!found)
                throw std::runtime_error("The display requires a UNORM Vulkan swapchain format");
            outputFormat = chosen.format;
            VkExtent2D extent = caps.currentExtent;
            if (extent.width == UINT32_MAX) {
                int w, h;
                drawableSize(w, h);
                extent = {std::clamp(uint32_t(w), caps.minImageExtent.width, caps.maxImageExtent.width),
                          std::clamp(uint32_t(h), caps.minImageExtent.height, caps.maxImageExtent.height)};
            }
            width = int(extent.width);
            height = int(extent.height);
            uint32_t count = caps.minImageCount + 1;
            if (caps.maxImageCount)
                count = std::min(count, caps.maxImageCount);
            VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
            ci.surface = surface;
            ci.minImageCount = count;
            ci.imageFormat = outputFormat;
            ci.imageColorSpace = chosen.colorSpace;
            ci.imageExtent = extent;
            ci.imageArrayLayers = 1;
            ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
            ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
            ci.preTransform = caps.currentTransform;
            for (auto alpha :
                 {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
                  VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR})
                if (caps.supportedCompositeAlpha & alpha) {
                    ci.compositeAlpha = alpha;
                    break;
                }
            ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
            uint32_t modeCount = 0;
            check(vkGetPhysicalDeviceSurfacePresentModesKHR(physical, surface, &modeCount, nullptr),
                  "query present modes");
            std::vector<VkPresentModeKHR> modes(modeCount);
            check(vkGetPhysicalDeviceSurfacePresentModesKHR(physical, surface, &modeCount, modes.data()),
                  "query present modes");
            if (std::find(modes.begin(), modes.end(), VK_PRESENT_MODE_MAILBOX_KHR) != modes.end())
                ci.presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
            ci.clipped = VK_TRUE;
            check(vkCreateSwapchainKHR(device, &ci, nullptr, &swapchain), "create swapchain");
            check(vkGetSwapchainImagesKHR(device, swapchain, &n, nullptr), "query swapchain images");
            swapImages.resize(n);
            check(vkGetSwapchainImagesKHR(device, swapchain, &n, swapImages.data()),
                  "query swapchain images");
            for (auto image : swapImages) {
                swapViews.push_back(imageView(image, outputFormat));
                VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
                VkSemaphore sem;
                check(vkCreateSemaphore(device, &si, nullptr, &sem), "create presentation semaphore");
                finished.push_back(sem);
            }
        }
        if (!outputPass)
            outputPass = renderPass(outputFormat, surface ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
                                                          : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        if (surface)
            for (auto v : swapViews)
                swapFrames.push_back(framebuffer(v, outputPass, width, height));
        else {
            output = image(width, height, outputFormat,
                           VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
            output.fb = framebuffer(output.view, outputPass, width, height);
        }
        int sw = std::clamp(int(std::lround(width * currentRenderScale)), std::min(320, width), width);
        int sh = std::clamp(int(std::lround(height * currentRenderScale)), std::min(180, height), height);
        createSceneTargets(sw, sh);
    }
    void destroyOutput() {
        destroyBoneTargets();
        destroy(sea.colorMsaa);
        destroy(sea.depth);
        destroy(wreck.colorMsaa);
        destroy(wreck.depth);
        destroyShipwreckTaaTargets();
        destroy(scene);
        destroy(bloomA);
        destroy(bloomB);
        destroy(rockGeo);
        destroy(rockNorm);
        destroy(rockMat);
        destroy(rockBg);
        rockCacheKey.valid = false;
        destroy(output);
        for (auto f : swapFrames)
            vkDestroyFramebuffer(device, f, nullptr);
        swapFrames.clear();
        for (auto v : swapViews)
            vkDestroyImageView(device, v, nullptr);
        swapViews.clear();
        for (auto s : finished)
            vkDestroySemaphore(device, s, nullptr);
        finished.clear();
        swapImages.clear();
        if (swapchain)
            vkDestroySwapchainKHR(device, swapchain, nullptr);
        swapchain = {};
    }
    void initializeFieldCompute() {
        if (!computeSupported)
            return;
        constexpr VkDeviceSize bytes = fieldW * fieldH * sizeof(FieldCell);
        static_assert(sizeof(FieldCell) == 8);
        fieldInput = buffer(2 * bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        fieldOutput = buffer(bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true, true);
        fieldSource = buffer(fieldW * fieldH * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        std::array<VkDescriptorSetLayoutBinding, 3> bindings = {
            VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT,
                                         nullptr},
            {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}};
        VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dl.bindingCount = 3;
        dl.pBindings = bindings.data();
        check(vkCreateDescriptorSetLayout(device, &dl, nullptr, &fieldLayout), "create field layout");
        VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3};
        VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dp.maxSets = 1;
        dp.poolSizeCount = 1;
        dp.pPoolSizes = &size;
        check(vkCreateDescriptorPool(device, &dp, nullptr, &fieldPool), "create field descriptor pool");
        VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        da.descriptorPool = fieldPool;
        da.descriptorSetCount = 1;
        da.pSetLayouts = &fieldLayout;
        check(vkAllocateDescriptorSets(device, &da, &fieldSet), "allocate field descriptors");
        std::array<VkDescriptorBufferInfo, 3> info = {VkDescriptorBufferInfo{fieldInput.handle, 0, 2 * bytes},
                                                      {fieldOutput.handle, 0, bytes},
                                                      {fieldSource.handle, 0, fieldW * fieldH * sizeof(float)}};
        std::array<VkWriteDescriptorSet, 3> writes{};
        for (uint32_t i = 0; i < 3; i++) {
            writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet = fieldSet;
            writes[i].dstBinding = i;
            writes[i].descriptorCount = 1;
            writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            writes[i].pBufferInfo = &info[i];
        }
        vkUpdateDescriptorSets(device, 3, writes.data(), 0, nullptr);
        VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, 8};
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pl.setLayoutCount = 1;
        pl.pSetLayouts = &fieldLayout;
        pl.pushConstantRangeCount = 1;
        pl.pPushConstantRanges = &range;
        check(vkCreatePipelineLayout(device, &pl, nullptr, &fieldPipelineLayout),
              "create field pipeline layout");
        VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ca.commandPool = pool;
        ca.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ca.commandBufferCount = 1;
        check(vkAllocateCommandBuffers(device, &ca, &fieldCmd), "allocate field command buffer");
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        check(vkCreateFence(device, &fi, nullptr, &fieldFence), "create field fence");
    }
    void compileFieldPipeline() {
        if (!computeSupported || !fieldPipelineLayout)
            return;
        VkShaderModule module = shader("field.comp");
        VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        cp.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        cp.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        cp.stage.module = module;
        cp.stage.pName = "main";
        cp.layout = fieldPipelineLayout;
        VkResult result = vkCreateComputePipelines(device, pipelineCache, 1, &cp, nullptr, &fieldPipeline);
        vkDestroyShaderModule(device, module, nullptr);
        check(result, "create field compute pipeline");
        nameObject(VK_OBJECT_TYPE_PIPELINE, fieldPipeline, "FieldCompute");
        pipelineCacheDirty = true;
    }
    bool computeField(Simulation &sim, float dt) {
        if (!fieldPipeline)
            return false;
        check(vkWaitForFences(device, 1, &fieldFence, VK_TRUE, UINT64_MAX), "wait for field compute");
        // Pack the exact CPU transport velocity and replenishment rate per cell.
        // The shader handles advection, diffusion and decay in a single dispatch.
        sim.prepareFieldCompute(static_cast<std::array<float, 4> *>(fieldInput.mapped),
                                static_cast<float *>(fieldSource.mapped));
        check(vkResetCommandBuffer(fieldCmd, 0), "reset field command buffer");
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(fieldCmd, &bi), "begin field compute");
        if (fieldTimingPool)
            vkCmdResetQueryPool(fieldCmd, fieldTimingPool, 0, 2);
        {
            DebugScope scope(this, fieldCmd, "FieldCompute", 0.25f, 0.78f, 0.55f);
            if (fieldTimingPool)
                vkCmdWriteTimestamp(fieldCmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, fieldTimingPool, 0);
            VkBufferMemoryBarrier input{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
            input.srcAccessMask = VK_ACCESS_HOST_WRITE_BIT;
            input.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            input.srcQueueFamilyIndex = input.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            input.buffer = fieldInput.handle;
            input.size = VK_WHOLE_SIZE;
            std::array<VkBufferMemoryBarrier, 2> inputs = {input, input};
            inputs[1].buffer = fieldSource.handle;
            vkCmdPipelineBarrier(fieldCmd, VK_PIPELINE_STAGE_HOST_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
                                 0, nullptr, 2, inputs.data(), 0, nullptr);
            vkCmdBindPipeline(fieldCmd, VK_PIPELINE_BIND_POINT_COMPUTE, fieldPipeline);
            vkCmdBindDescriptorSets(fieldCmd, VK_PIPELINE_BIND_POINT_COMPUTE, fieldPipelineLayout, 0, 1,
                                    &fieldSet, 0, nullptr);
            std::array<float, 2> params = {dt, sim.width};
            vkCmdPushConstants(fieldCmd, fieldPipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(params),
                               params.data());
            vkCmdDispatch(fieldCmd, (fieldW * fieldH + 63) / 64, 1, 1);
            VkBufferMemoryBarrier output{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
            output.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
            output.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
            output.srcQueueFamilyIndex = output.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            output.buffer = fieldOutput.handle;
            output.size = VK_WHOLE_SIZE;
            vkCmdPipelineBarrier(fieldCmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0,
                                 0, nullptr, 1, &output, 0, nullptr);
            if (fieldTimingPool)
                vkCmdWriteTimestamp(fieldCmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, fieldTimingPool, 1);
        }
        check(vkEndCommandBuffer(fieldCmd), "end field compute");
        check(vkResetFences(device, 1, &fieldFence), "reset field fence");
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &fieldCmd;
        check(vkQueueSubmit(computeQueue, 1, &si, fieldFence), "submit field compute");
        check(vkWaitForFences(device, 1, &fieldFence, VK_TRUE, UINT64_MAX), "read field compute");
        if (fieldTimingPool) {
            std::array<uint64_t, 2> ticks{};
            if (vkGetQueryPoolResults(device, fieldTimingPool, 0, 2, sizeof(ticks), ticks.data(),
                                      sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
                double ms = timestampDeltaMs(ticks[0], ticks[1]);
                lastFieldMs += ms;
                passTimings.fieldMs = ms;
            }
        }
        std::memcpy(sim.field.data(), fieldOutput.mapped, sizeof(sim.field));
        return true;
    }
    void initializeGradients() {
        // Generate the same gradients on this GPU once, at full shader precision.
        // Devices without a usable RG32F target keep the procedural path.
        constexpr int size = 512;
        constexpr auto format = VK_FORMAT_R32G32_SFLOAT;
        constexpr auto required = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
                                  VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                                  VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        VkFormatProperties fp{};
        vkGetPhysicalDeviceFormatProperties(physical, format, &fp);
        if ((fp.optimalTilingFeatures & required) != required)
            return;
        gradients = image(size, size, format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        auto pass = renderPass(format, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        gradients.fb = framebuffer(gradients.view, pass, size, size);
        auto bake = pipeline("fullscreen.vert", "gradients.frag", pass, samplePipelineLayout, false, false);
        beginCommand();
        beginPass(pass, gradients.fb, size, size);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, bake);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRenderPass(cmd);
        submitImmediate();
        vkDestroyPipeline(device, bake, nullptr);
        vkDestroyFramebuffer(device, gradients.fb, nullptr);
        gradients.fb = VK_NULL_HANDLE;
        vkDestroyRenderPass(device, pass, nullptr);
    }
    // Bake the two-octave texture once. The live plume still supplies density and velocity.
    void initializeSmokeNoise() {
        smokeNoise = image(256, 256, VK_FORMAT_R16_UNORM,
                           VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        auto noiseStaging = buffer(256 * 256 * sizeof(uint16_t), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        auto hashNoise = [](int x, int y, int period, unsigned salt) {
            x = (x % period + period) % period;
            y = (y % period + period) % period;
            uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + salt;
            h = (h ^ (h >> 13)) * 1274126177u;
            h ^= h >> 16;
            return float(h & 0x00ffffffu) / float(0x00ffffffu);
        };
        auto valueNoise = [&](float x, float y, int period, unsigned salt) {
            int ix = int(x), iy = int(y);
            float fx = x - ix, fy = y - iy;
            fx = fx * fx * (3.f - 2.f * fx);
            fy = fy * fy * (3.f - 2.f * fy);
            float a = hashNoise(ix, iy, period, salt), b = hashNoise(ix + 1, iy, period, salt);
            float c = hashNoise(ix, iy + 1, period, salt), d = hashNoise(ix + 1, iy + 1, period, salt);
            return (a + (b - a) * fx) * (1.f - fy) + (c + (d - c) * fx) * fy;
        };
        auto *noisePixels = static_cast<uint16_t *>(noiseStaging.mapped);
        for (int y = 0; y < 256; y++)
            for (int x = 0; x < 256; x++) {
                float qx = (float(x) + .5f) / 16.f, qy = (float(y) + .5f) / 16.f;
                float n = .64f * valueNoise(qx, qy, 16, 42u) +
                          .36f * valueNoise(qx * 2.f + 13.f, qy * 2.f + 7.f, 32, 79u);
                noisePixels[y * 256 + x] = uint16_t(clamp(n) * 65535.f + .5f);
            }
        beginCommand();
        barrier(smokeNoise.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkBufferImageCopy noiseCopy{};
        noiseCopy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        noiseCopy.imageExtent = {256, 256, 1};
        vkCmdCopyBufferToImage(cmd, noiseStaging.handle, smokeNoise.handle,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &noiseCopy);
        barrier(smokeNoise.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        submitImmediate();
        destroy(noiseStaging);
    }
    void initializePlumeCompute() {
        constexpr auto plumeUsage =
            VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        plumeA = image(plumeW, plumeH, VK_FORMAT_R16G16B16A16_SFLOAT, plumeUsage);
        plumeB = image(plumeW, plumeH, VK_FORMAT_R16G16B16A16_SFLOAT, plumeUsage);
        beginCommand();
        VkClearColorValue zero{};
        VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        for (auto &img : {plumeA.handle, plumeB.handle}) {
            barrier(img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT);
            vkCmdClearColorImage(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
            barrier(img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        }
        submitImmediate();
        initializeSmokeNoise();
        initializeGradients();
        auto bindWorldSet = [&](VkDescriptorSet set, VkImageView plumeView) {
            VkDescriptorImageInfo imgInfo{sampler, plumeView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            VkDescriptorBufferInfo bufInfo{bioLightsUbo.handle, 0, sizeof(BioLightUniforms)};
            VkDescriptorImageInfo noiseInfo{noiseSampler, smokeNoise.view,
                                            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            VkDescriptorImageInfo gradientInfo{sampler, gradients.view ? gradients.view : smokeNoise.view,
                                               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            std::array<VkWriteDescriptorSet, 4> w{};
            w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1,
                    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &imgInfo, nullptr, nullptr};
            w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1,
                    VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &bufInfo, nullptr};
            w[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,    nullptr,    set,     2,      0, 1,
                    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &noiseInfo, nullptr, nullptr};
            w[3] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 8, 0, 1,
                    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &gradientInfo, nullptr, nullptr};
            vkUpdateDescriptorSets(device, uint32_t(w.size()), w.data(), 0, nullptr);
        };
        bindWorldSet(worldSetA, plumeA.view);
        bindWorldSet(worldSetB, plumeB.view);
        if (!computeSupported)
            return;
        plumeUbo = buffer(sizeof(PlumeUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        std::array<VkDescriptorSetLayoutBinding, 3> bindings = {
            VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                         VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}};
        VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dl.bindingCount = 3;
        dl.pBindings = bindings.data();
        check(vkCreateDescriptorSetLayout(device, &dl, nullptr, &plumeLayout), "create plume layout");
        std::array<VkDescriptorPoolSize, 3> poolSizes = {
            VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2},
            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 2},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2}};
        VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dp.maxSets = 2;
        dp.poolSizeCount = uint32_t(poolSizes.size());
        dp.pPoolSizes = poolSizes.data();
        check(vkCreateDescriptorPool(device, &dp, nullptr, &plumePool), "create plume descriptor pool");
        std::array<VkDescriptorSetLayout, 2> layouts = {plumeLayout, plumeLayout};
        VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        da.descriptorPool = plumePool;
        da.descriptorSetCount = 2;
        da.pSetLayouts = layouts.data();
        std::array<VkDescriptorSet, 2> sets{};
        check(vkAllocateDescriptorSets(device, &da, sets.data()), "allocate plume descriptor sets");
        plumeSetAB = sets[0];
        plumeSetBA = sets[1];
        auto bindPlumePair = [&](VkDescriptorSet set, VkImageView srcView, VkImageView dstView) {
            VkDescriptorImageInfo srcInfo{sampler, srcView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            VkDescriptorImageInfo dstInfo{VK_NULL_HANDLE, dstView, VK_IMAGE_LAYOUT_GENERAL};
            VkDescriptorBufferInfo uboInfo{plumeUbo.handle, 0, sizeof(PlumeUniforms)};
            std::array<VkWriteDescriptorSet, 3> w{};
            w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1,
                    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &srcInfo, nullptr, nullptr};
            w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1,
                    VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &dstInfo, nullptr, nullptr};
            w[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 2, 0, 1,
                    VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
            vkUpdateDescriptorSets(device, 3, w.data(), 0, nullptr);
        };
        bindPlumePair(plumeSetAB, plumeA.view, plumeB.view);
        bindPlumePair(plumeSetBA, plumeB.view, plumeA.view);
        VkPushConstantRange pr{VK_SHADER_STAGE_COMPUTE_BIT, 0, 16};
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pl.setLayoutCount = 1;
        pl.pSetLayouts = &plumeLayout;
        pl.pushConstantRangeCount = 1;
        pl.pPushConstantRanges = &pr;
        check(vkCreatePipelineLayout(device, &pl, nullptr, &plumePipelineLayout), "create plume pipeline layout");
    }
    void compilePlumePipeline() {
        if (!computeSupported || !plumePipelineLayout)
            return;
        VkShaderModule mod = shader("plume.comp");
        VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        cp.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
                    VK_SHADER_STAGE_COMPUTE_BIT, mod, "main", nullptr};
        cp.layout = plumePipelineLayout;
        VkResult res = vkCreateComputePipelines(device, pipelineCache, 1, &cp, nullptr, &plumePipeline);
        vkDestroyShaderModule(device, mod, nullptr);
        check(res, "create plume compute pipeline");
        nameObject(VK_OBJECT_TYPE_PIPELINE, plumePipeline, "PlumeCompute");
        pipelineCacheDirty = true;
    }
    void stepPlume(const RenderSettings &settings) {
        if (settings.biome != 2 || !plumePipeline)
            return;
        bool resetNeeded = lastPlumeBiome != 2 || lastPlumeSeed != settings.plumeSeed ||
                           settings.time < plumeSimTime;
        if (resetNeeded) {
            VkClearColorValue zero{};
            VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            for (auto &img : {plumeA.handle, plumeB.handle}) {
                barrier(img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT);
                vkCmdClearColorImage(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
                barrier(img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
            }
            plumeIndex = 0;
            lastPlumeBiome = 2;
            lastPlumeSeed = settings.plumeSeed;
        }
        if (!resetNeeded && (settings.paused || settings.time == plumeSimTime))
            return;
        // Integrate only elapsed simulation time, including on high-refresh displays.
        float elapsed = resetNeeded ? 24.f : std::min(.25f, settings.time - plumeSimTime);
        int subSteps = resetNeeded ? 480 : std::max(2, int(std::ceil(elapsed / .025f)));
        float stepDt = elapsed / subSteps;
        float baseTime = settings.time - elapsed;
        plumeSimTime = settings.time;
        PlumeUniforms u{};
        u.meta = {stepDt, u.cols, u.rows, 0};
        if (const auto *water = settings.plumeWater) {
            for (int y = 0; y < u.rows; ++y)
                for (int x = 0; x < u.cols; ++x) {
                    V2 v = water->current({x * water->width / (u.cols - 1), y * worldH / (u.rows - 1)});
                    u.flow[y * u.cols + x] = {v.x / water->width, v.y / worldH, 0, 0};
                }
        }
        u.tap = {settings.tapU, settings.tapV, settings.tapStrength, float(std::clamp(settings.ventCount, 0, 12))};
        for (int i = 0; i < std::clamp(settings.ventCount, 0, 12); i++)
            u.vents[size_t(i)] = {settings.vents[size_t(i)].u, settings.vents[size_t(i)].v,
                                  settings.vents[size_t(i)].radiusU, settings.vents[size_t(i)].strength};
        std::memcpy(plumeUbo.mapped, &u, sizeof(u));
        DebugScope scope(this, cmd, "PlumeCompute", 0.90f, 0.55f, 0.25f);
        beginTiming(TP_Plume);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, plumePipeline);
        for (int s = 0; s < subSteps; s++) {
            std::array<float, 4> pc{baseTime + float(s + 1) * stepDt, 0.f, 0.f, 0.f};
            vkCmdPushConstants(cmd, plumePipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), pc.data());
            VkImage dstImg = plumeIndex == 0 ? plumeB.handle : plumeA.handle;
            VkDescriptorSet set = plumeIndex == 0 ? plumeSetAB : plumeSetBA;
            barrier(dstImg, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                    VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, plumePipelineLayout, 0, 1, &set, 0,
                                    nullptr);
            vkCmdDispatch(cmd, (plumeW + 15) / 16, (plumeH + 15) / 16, 1);
            barrier(dstImg, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
            plumeIndex = 1 - plumeIndex;
        }
        endTiming(TP_Plume);
    }
    void initializeSedimentCompute() {
        constexpr auto sedUsage =
            VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        sedimentA = image3D(sedW, sedH, sedD, VK_FORMAT_R16G16B16A16_SFLOAT, sedUsage);
        sedimentB = image3D(sedW, sedH, sedD, VK_FORMAT_R16G16B16A16_SFLOAT, sedUsage);
        sedimentTmp = image3D(sedW, sedH, sedD, VK_FORMAT_R16G16B16A16_SFLOAT, sedUsage);
        beginCommand();
        VkClearColorValue zero{};
        VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        for (auto &img : {sedimentA.handle, sedimentB.handle, sedimentTmp.handle}) {
            barrier(img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT);
            vkCmdClearColorImage(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
            barrier(img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        }
        submitImmediate();
        auto bindWorldSediment = [&](VkDescriptorSet set, VkImageView view) {
            VkDescriptorImageInfo info{sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 7, 0, 1,
                                   VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &info, nullptr, nullptr};
            vkUpdateDescriptorSets(device, 1, &w, 0, nullptr);
        };
        bindWorldSediment(worldSetA, sedimentA.view);
        bindWorldSediment(worldSetB, sedimentB.view);
        if (!computeSupported)
            return;
        sedimentUbo = buffer(sizeof(SedimentUniforms),
                             VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false);
        std::array<VkDescriptorSetLayoutBinding, 4> bindings = {
            VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                         VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
            {3, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}};
        VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dl.bindingCount = uint32_t(bindings.size());
        dl.pBindings = bindings.data();
        check(vkCreateDescriptorSetLayout(device, &dl, nullptr, &sedimentLayout), "create sediment layout");
        std::array<VkDescriptorPoolSize, 3> poolSizes = {
            VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 8},
            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 4},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 4}};
        VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dp.maxSets = 4;
        dp.poolSizeCount = uint32_t(poolSizes.size());
        dp.pPoolSizes = poolSizes.data();
        check(vkCreateDescriptorPool(device, &dp, nullptr, &sedimentPool), "create sediment descriptor pool");
        std::array<VkDescriptorSetLayout, 4> layouts = {sedimentLayout, sedimentLayout, sedimentLayout,
                                                        sedimentLayout};
        VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        da.descriptorPool = sedimentPool;
        da.descriptorSetCount = 4;
        da.pSetLayouts = layouts.data();
        std::array<VkDescriptorSet, 4> sets{};
        check(vkAllocateDescriptorSets(device, &da, sets.data()), "allocate sediment descriptor sets");
        sedPredA = sets[0];
        sedCorrAB = sets[1];
        sedPredB = sets[2];
        sedCorrBA = sets[3];
        auto bindSed = [&](VkDescriptorSet set, VkImageView srcView, VkImageView predView, VkImageView dstView) {
            VkDescriptorImageInfo srcInfo{sampler, srcView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            VkDescriptorImageInfo predInfo{sampler, predView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            VkDescriptorImageInfo dstInfo{VK_NULL_HANDLE, dstView, VK_IMAGE_LAYOUT_GENERAL};
            VkDescriptorBufferInfo uboInfo{sedimentUbo.handle, 0, sizeof(SedimentUniforms)};
            std::array<VkWriteDescriptorSet, 4> w{};
            w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1,
                    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &srcInfo, nullptr, nullptr};
            w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1,
                    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &predInfo, nullptr, nullptr};
            w[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 2, 0, 1,
                    VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &dstInfo, nullptr, nullptr};
            w[3] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 3, 0, 1,
                    VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
            vkUpdateDescriptorSets(device, uint32_t(w.size()), w.data(), 0, nullptr);
        };
        bindSed(sedPredA, sedimentA.view, sedimentA.view, sedimentTmp.view);
        bindSed(sedCorrAB, sedimentA.view, sedimentTmp.view, sedimentB.view);
        bindSed(sedPredB, sedimentB.view, sedimentB.view, sedimentTmp.view);
        bindSed(sedCorrBA, sedimentB.view, sedimentTmp.view, sedimentA.view);
        VkPushConstantRange pr{VK_SHADER_STAGE_COMPUTE_BIT, 0, 16};
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pl.setLayoutCount = 1;
        pl.pSetLayouts = &sedimentLayout;
        pl.pushConstantRangeCount = 1;
        pl.pPushConstantRanges = &pr;
        check(vkCreatePipelineLayout(device, &pl, nullptr, &sedimentPipelineLayout),
              "create sediment pipeline layout");
    }
    void compileSedimentPipeline() {
        if (!computeSupported || !sedimentPipelineLayout)
            return;
        VkShaderModule mod = shader("sediment.comp");
        VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        cp.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
                    VK_SHADER_STAGE_COMPUTE_BIT, mod, "main", nullptr};
        cp.layout = sedimentPipelineLayout;
        VkResult res = vkCreateComputePipelines(device, pipelineCache, 1, &cp, nullptr, &sedimentPipeline);
        vkDestroyShaderModule(device, mod, nullptr);
        check(res, "create sediment compute pipeline");
        nameObject(VK_OBJECT_TYPE_PIPELINE, sedimentPipeline, "SedimentCompute");
        pipelineCacheDirty = true;
    }
    void stepSediment(const RenderSettings &settings) {
        if (settings.biome != 6 || !sedimentPipeline)
            return;
        const auto *water = settings.plumeWater;
        float tankW = water ? water->width : settings.camera.extent.x;
        bool resetNeeded = lastSedimentBiome != 6 || lastSedimentSeed != settings.plumeSeed ||
                           settings.time < sedimentSimTime || std::abs(sedimentWidth - tankW) > 1.f;
        if (resetNeeded) {
            VkClearColorValue zero{};
            VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            for (auto &img : {sedimentA.handle, sedimentB.handle, sedimentTmp.handle}) {
                barrier(img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT);
                vkCmdClearColorImage(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
                barrier(img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT,
                        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
            }
            sedimentIndex = 0;
            lastSedimentBiome = 6;
            lastSedimentSeed = settings.plumeSeed;
            sedimentWidth = tankW;
        }
        if (!water || !water->hasActiveSediment()) {
            sedimentSimTime = settings.time;
            return;
        }
        if (!resetNeeded && (settings.paused || settings.time <= sedimentSimTime))
            return;

        float baseTime = settings.time;
        float elapsed = 0.f;
        int subSteps = 0;
        if (resetNeeded) {
            float windowStart = std::max(0.f, settings.time - 4.8f);
            float earliest = settings.time;
            bool any = false;
            for (const auto &imp : water->sedimentImpulses) {
                if (imp.endTime >= windowStart && imp.startTime <= settings.time) {
                    earliest = std::min(earliest, std::max(windowStart, imp.startTime));
                    any = true;
                }
            }
            if (!any) {
                sedimentSimTime = settings.time;
                return;
            }
            baseTime = std::max(0.f, std::min(earliest, settings.time - 1.f / 30.f));
            elapsed = settings.time - baseTime;
            subSteps = std::clamp(int(std::ceil(elapsed / (1.f / 30.f))), 1, 195);
        } else {
            elapsed = std::min(.20f, settings.time - sedimentSimTime);
            baseTime = settings.time - elapsed;
            subSteps = std::max(1, int(std::ceil(elapsed / .025f)));
        }
        float stepDt = elapsed / float(subSteps);
        sedimentSimTime = settings.time;

        SedimentUniforms u{};
        u.domain = {tankW, whaleSedimentHeight, whaleSedimentZMin, whaleSedimentZMax - whaleSedimentZMin};
        for (int i = 0; i < 16; ++i) {
            V2 v = water->current({(float(i) / 15.f) * tankW, whaleBed - 36.f});
            u.flow[size_t(i)] = {v.x, v.y, 0.f, 0.f};
        }

        struct SedPush {
            float stepTime;
            int32_t passIndex;
            float pad0, pad1;
        };
        DebugScope scope(this, cmd, "SedimentCompute", 0.72f, 0.62f, 0.42f);
        beginTiming(TP_Sediment);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, sedimentPipeline);
        for (int s = 0; s < subSteps; ++s) {
            float t0 = baseTime + float(s) * stepDt;
            float t1 = t0 + stepDt;
            int active = 0;
            for (auto it = water->sedimentImpulses.rbegin();
                 it != water->sedimentImpulses.rend() && active < 48; ++it) {
                const auto &imp = *it;
                if (imp.endTime < t0 - .35f)
                    break;
                float overlap = std::min(imp.endTime, t1) - std::max(imp.startTime, t0);
                if (overlap <= 1e-6f)
                    continue;
                float frac = overlap / stepDt;
                u.impPos[size_t(active)] = {imp.x, whaleBed - imp.y, imp.z, imp.radius};
                u.impVel[size_t(active)] = {imp.vx, -imp.vy, imp.vz, imp.density * frac};
                u.impMeta[size_t(active)] = {imp.swirl, frac, 0.f, 0.f};
                ++active;
            }
            u.params = {stepDt, float(active), 12.5f, 0.f};

            VkBufferMemoryBarrier toTransfer{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
            toTransfer.srcAccessMask = VK_ACCESS_UNIFORM_READ_BIT;
            toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            toTransfer.srcQueueFamilyIndex = toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toTransfer.buffer = sedimentUbo.handle;
            toTransfer.size = sizeof(SedimentUniforms);
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                                 0, nullptr, 1, &toTransfer, 0, nullptr);
            vkCmdUpdateBuffer(cmd, sedimentUbo.handle, 0, sizeof(SedimentUniforms), &u);
            VkBufferMemoryBarrier toCompute = toTransfer;
            toCompute.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            toCompute.dstAccessMask = VK_ACCESS_UNIFORM_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
                                 0, nullptr, 1, &toCompute, 0, nullptr);

            // Pass 0: semi-Lagrangian predictor -> sedimentTmp.
            barrier(sedimentTmp.handle, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                    VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
            SedPush pc0{t1, 0, 0.f, 0.f};
            vkCmdPushConstants(cmd, sedimentPipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc0), &pc0);
            VkDescriptorSet predSet = sedimentIndex == 0 ? sedPredA : sedPredB;
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, sedimentPipelineLayout, 0, 1,
                                    &predSet, 0, nullptr);
            vkCmdDispatch(cmd, (sedW + 7) / 8, (sedH + 3) / 4, (sedD + 3) / 4);
            barrier(sedimentTmp.handle, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);

            // Pass 1: MacCormack corrector + curl/settling + impulse splats -> dst.
            VkImage dstImg = sedimentIndex == 0 ? sedimentB.handle : sedimentA.handle;
            VkDescriptorSet corrSet = sedimentIndex == 0 ? sedCorrAB : sedCorrBA;
            barrier(dstImg, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                    VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
            SedPush pc1{t1, 1, 0.f, 0.f};
            vkCmdPushConstants(cmd, sedimentPipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc1), &pc1);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, sedimentPipelineLayout, 0, 1,
                                    &corrSet, 0, nullptr);
            vkCmdDispatch(cmd, (sedW + 7) / 8, (sedH + 3) / 4, (sedD + 3) / 4);
            barrier(dstImg, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
            sedimentIndex = 1 - sedimentIndex;
        }
        endTiming(TP_Sediment);
    }
    void destroyBoneTargets() {
        for (auto &fb : boneFrames) {
            if (fb)
                vkDestroyFramebuffer(device, fb, nullptr);
            fb = VK_NULL_HANDLE;
        }
        destroy(boneDepth);
    }
    struct VoyageUniforms {
        voyage::M4 viewProj, model;
        std::array<voyage::M4, voyage::TurtleJointCount> joints;
        std::array<float, 4> eye, origin, reef;
    };
    void ensureSharedNoise3D() {
        if (sharedNoise3D.handle)
            return;
        constexpr int N = 64;
        std::vector<uint16_t> data(N * N * N);
        for (int z = 0; z < N; ++z)
            for (int y = 0; y < N; ++y)
                for (int x = 0; x < N; ++x) {
                    uint32_t h = uint32_t(x) * 0x8da6b343u ^ uint32_t(y) * 0xd8163841u ^
                                 uint32_t(z) * 0xcb1ab31fu;
                    h ^= h >> 16;
                    h *= 0x7feb352du;
                    h ^= h >> 15;
                    h *= 0x846ca68bu;
                    h ^= h >> 16;
                    data[size_t((z * N + y) * N + x)] = uint16_t(h >> 16);
                }
        Buffer staging = buffer(data.size() * sizeof(uint16_t), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        std::memcpy(staging.mapped, data.data(), staging.size);
        sharedNoise3D = image3D(N, N, N, VK_FORMAT_R16_UNORM,
                                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        beginCommand();
        barrier(sharedNoise3D.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {N, N, N};
        vkCmdCopyBufferToImage(cmd, staging.handle, sharedNoise3D.handle,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        barrier(sharedNoise3D.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        submitImmediate();
        destroy(staging);
    }

    struct VoyageGpu {
        static constexpr int causticSize = 256;
        VkRenderPass pass{}, reliefPass{}, reefLightPass{}, causticPass{};
        VkSampleCountFlagBits msaaSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineLayout layout{}, coralBakePipeLayout{};
        VkDescriptorPool coralBakePool{};
        VkDescriptorSetLayout bindings{}, coralBakeLayout{};
        VkDescriptorSet set{}, coralBakeSet{};
        VkSampler sampler{};
        VkPipeline backdrop{}, snow{}, fish{};
        std::array<VkPipeline, 2> creature{}, seabed{}, coral{};
        VkPipeline coralPrepass{}, reliefPipeline{}, reefLightPipe{}, coralBakePipe{}, causticPipe{};
        Image colorMsaa, depth, albedo, material, surface, relief, reliefDepth, reefLightTex, causticMap;
        Buffer vertices, indices, uniforms, grid, rocks, bedChunks, coralDenseMap, coralVerts;
        voyage::Reef reef;
        static constexpr int bedChunkCells = 32;
        static constexpr int bedGridChunks = 12; // 12 * 32 = 384 cells = 48 m across
        static constexpr uint32_t bedIndices = bedChunkCells * bedChunkCells * 6;
        std::array<uint32_t, 3> rockVerts{};
        struct RockRange {
            uint32_t first, count;
        };
        std::array<std::array<RockRange, 3>, 3> rockLod{};
        std::vector<uint32_t> visibleRockIds;
        uint32_t indexCount{};
        std::array<V3, voyage::TurtleJointCount> pivots;
        // Fin wake: flipper tips in screen UV plus a smoothed stroke strength (composite refraction).
        std::array<V3, 2> tipRest{}, lastTip{};
        float lastTipTime = -1.f, wakeStrength = 0.f;
        std::array<float, 5> wake{-1.f, -1.f, -1.f, -1.f, 0.f};
    } sea;

    void initVoyage() {
        auto &v = sea;
        ensureSharedNoise3D();
        voyage::TurtleMesh mesh;
        v.pivots = mesh.pivots;
        // The tip bone pivots sit well inboard of the actual trailing ends.
        for (const auto &vertex : mesh.vertices) {
            auto joint = vertex.joints[0];
            if (joint == voyage::TTipL || joint == voyage::TTipR) {
                auto &tip = v.tipRest[joint == voyage::TTipR];
                if (std::abs(vertex.position.z) > std::abs(tip.z))
                    tip = vertex.position;
            }
        }
        v.indexCount = uint32_t(mesh.indices.size());
        v.vertices =
            buffer(mesh.vertices.size() * sizeof(voyage::SkinVertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        v.indices = buffer(v.indexCount * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        std::memcpy(v.vertices.mapped, mesh.vertices.data(), v.vertices.size);
        std::memcpy(v.indices.mapped, mesh.indices.data(), v.indices.size);
        v.uniforms = buffer(sizeof(VoyageUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        VkSamplerCreateInfo sc{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sc.minFilter = sc.magFilter = VK_FILTER_LINEAR;
        sc.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        sc.maxLod = VK_LOD_CLAMP_NONE;
        sc.anisotropyEnable = anisotropy;
        sc.maxAnisotropy = std::min(8.f, properties.limits.maxSamplerAnisotropy);
        check(vkCreateSampler(device, &sc, nullptr, &v.sampler), "create voyage sampler");

        auto surface = voyage::surfaceMap();
        Buffer staging = buffer(mesh.maps.size() + surface.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        std::memcpy(staging.mapped, mesh.maps.data(), mesh.maps.size());
        std::memcpy(static_cast<uint8_t *>(staging.mapped) + mesh.maps.size(), surface.data(), surface.size());
        VkDeviceSize offset = 0;
        auto uploadMap = [&](Image &dst, VkFormat format, uint32_t width) {
            std::vector<VkBufferImageCopy> regions;
            for (uint32_t d = width; d; d /= 2) {
                VkBufferImageCopy copy{};
                copy.bufferOffset = offset;
                copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, uint32_t(regions.size()), 0, 1};
                copy.imageExtent = {d, d, 1};
                regions.push_back(copy);
                offset += d * d * 4;
            }
            uint32_t levels = uint32_t(regions.size());
            dst = image(width, width, format, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                        levels);
            barrier(dst.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT, levels);
            vkCmdCopyBufferToImage(cmd, staging.handle, dst.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                   levels, regions.data());
            barrier(dst.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, levels);
        };
        beginCommand();
        uploadMap(v.albedo, VK_FORMAT_R8G8B8A8_SRGB, mesh.size);
        uploadMap(v.material, VK_FORMAT_R8G8B8A8_UNORM, mesh.size / 2);
        uploadMap(v.surface, VK_FORMAT_R8G8B8A8_UNORM, voyage::surfaceSize);
        submitImmediate();
        destroy(staging);

        VkDescriptorSetLayoutBinding bindings[] = {
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1,
             VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
             VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {5, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {6, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {7, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {8, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr},
            {9, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr}};
        VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        ci.bindingCount = std::size(bindings);
        ci.pBindings = bindings;
        check(vkCreateDescriptorSetLayout(device, &ci, nullptr, &v.bindings), "create voyage bindings");
        v.set = descriptorSet(v.bindings);
        v.layout = pipelineLayout(v.bindings);
        VkDescriptorBufferInfo info{v.uniforms.handle, 0, sizeof(VoyageUniforms)};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = v.set;
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write.descriptorCount = 1;
        write.pBufferInfo = &info;
        vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
        bindImage(v.set, 1, v.albedo.view, v.sampler);
        bindImage(v.set, 2, v.material.view, v.sampler);
        bindImage(v.set, 4, v.surface.view, v.sampler);

        v.reliefPass = renderPass(VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, true);
        v.reefLightPass = renderPass(VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        v.causticPass = renderPass(VK_FORMAT_R16_SFLOAT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        v.causticMap = image(VoyageGpu::causticSize, VoyageGpu::causticSize, VK_FORMAT_R16_SFLOAT,
                             VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        v.causticMap.fb = framebuffer(v.causticMap.view, v.causticPass, VoyageGpu::causticSize,
                                      VoyageGpu::causticSize);
        bindImage(v.set, 6, v.causticMap.view, noiseSampler);
        bindImage(v.set, 7, sharedNoise3D.view, noiseSampler);
        v.rocks =
            buffer(voyage::Reef::capacity * sizeof(voyage::Outcrop), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        v.bedChunks = buffer(size_t(VoyageGpu::bedGridChunks * VoyageGpu::bedGridChunks) * sizeof(V2),
                             VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        v.visibleRockIds.resize(voyage::Reef::capacity);
        static_assert(sizeof(voyage::Outcrop) == 28);
        VkVertexInputBindingDescription coralVertBinding{0, 9 * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription coralVertAttrs[] = {
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12},
            {2, 0, VK_FORMAT_R32G32B32_SFLOAT, 24},
        };
        v.reliefPipeline = graphicsPipeline("voyage_coral.vert", "voyage_relief.frag", v.reliefPass, v.layout,
                                            coralVertBinding, coralVertAttrs, Depth::Write);
        v.reefLightPipe = graphicsPipeline("fullscreen.vert", "voyage_reef_light.frag", v.reefLightPass,
                                           v.layout, {}, {}, Depth::None);
        v.causticPipe = graphicsPipeline("fullscreen.vert", "voyage_caustics_bake.frag", v.causticPass,
                                         v.layout, {}, {}, Depth::None);
        buildVoyageMainPipelines(VK_SAMPLE_COUNT_1_BIT);
        std::vector<uint16_t> grid;
        // 32x32-cell terrain chunk indices, instanced across frustum-visible chunks.
        constexpr int cN = VoyageGpu::bedChunkCells;
        constexpr int cStride = cN + 1;
        for (int z = 0; z < cN; ++z)
            for (int x = 0; x < cN; ++x) {
                int i = z * cStride + x;
                for (int corner : {0, cStride, 1, 1, cStride, cStride + 1})
                    grid.push_back(uint16_t(i + corner));
            }
        // Compact referenced coral vertices into dense tier-ordered indices so the
        // compute bake only evaluates and stores unique vertices per outcrop.
        std::vector<uint32_t> denseToRaw;
        std::vector<uint16_t> rawToDense(16 * 17 * 32, 0xffffu);
        auto mapVert = [&](int rawIdx) -> uint16_t {
            uint16_t &slot = rawToDense[size_t(rawIdx)];
            if (slot == 0xffffu) {
                slot = uint16_t(denseToRaw.size());
                denseToRaw.push_back(uint32_t(rawIdx));
            }
            return slot;
        };
        auto appendFan = [&](int layer, int level) {
            int step = voyage::rockGridStep(layer, level);
            for (int ring = 0; ring < 16; ring += step)
                for (int sector = 0; sector < 32; sector += step) {
                    int row = (layer * 17 + ring) * 32;
                    int i = row + sector, j = row + (sector + step) % 32, next = step * 32;
                    for (int corner : {i, i + next, j})
                        grid.push_back(mapVert(corner));
                    if (ring + step < 16)
                        for (int corner : {j, i + next, j + next})
                            grid.push_back(mapVert(corner));
                }
        };
        appendFan(0, 0);
        for (int tier = 0; tier < 3; ++tier) {
            // Retain the previous tier's mesh and add lobes and loose stones.
            for (int i = 0; i < 3; ++i)
                appendFan(1 + 3 * tier + i, 0);
            for (int i = 0; i < 2; ++i)
                appendFan(10 + 2 * tier + i, 0);
            v.rockLod[tier][0] = {v.bedIndices, uint32_t(grid.size()) - v.bedIndices};
            v.rockVerts[tier] = uint32_t(denseToRaw.size());
        }
        // Coarser grids use a subset of the same baked vertices. Keep every
        // lobe and stone so switching grid density never drops a whole colony.
        for (int tier = 0; tier < 2; ++tier) {
            for (int lod = 1; lod <= 2; ++lod) {
                uint32_t first = uint32_t(grid.size());
                appendFan(0, lod);
                for (int i = 0; i < 3 * (tier + 1); ++i)
                    appendFan(1 + i, lod);
                for (int i = 0; i < 2 * (tier + 1); ++i)
                    appendFan(10 + i, lod);
                v.rockLod[tier][lod] = {first, uint32_t(grid.size()) - first};
            }
        }
        // The bake reads the raw indices. Append two shared edge tables for
        // morphing, with two 16-bit dense indices per disappearing vertex.
        const uint32_t tableSize = v.rockVerts.back();
        for (int level = 0; level < 2; ++level) {
            for (uint32_t i = 0; i < tableSize; ++i) {
                auto [a, b] = voyage::rockMorphEdge(int(denseToRaw[i]), level);
                denseToRaw.push_back(a == b ? UINT32_MAX : rawToDense[a] | (uint32_t(rawToDense[b]) << 16));
            }
        }
        v.coralDenseMap =
            buffer(denseToRaw.size() * sizeof(uint32_t), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        std::memcpy(v.coralDenseMap.mapped, denseToRaw.data(), v.coralDenseMap.size);

        // Compute pipeline for baking static coral vertices once per reef.update().
        VkDescriptorPoolSize bakePoolSz{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3};
        VkDescriptorPoolCreateInfo bakePoolCi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        bakePoolCi.maxSets = 1;
        bakePoolCi.poolSizeCount = 1;
        bakePoolCi.pPoolSizes = &bakePoolSz;
        check(vkCreateDescriptorPool(device, &bakePoolCi, nullptr, &v.coralBakePool),
              "create coral bake pool");
        VkDescriptorSetLayoutBinding bakeBindings[3] = {
            {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        };
        VkDescriptorSetLayoutCreateInfo bakeLayoutCi{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        bakeLayoutCi.bindingCount = 3;
        bakeLayoutCi.pBindings = bakeBindings;
        check(vkCreateDescriptorSetLayout(device, &bakeLayoutCi, nullptr, &v.coralBakeLayout),
              "create coral bake layout");
        VkDescriptorSetAllocateInfo bakeAlloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        bakeAlloc.descriptorPool = v.coralBakePool;
        bakeAlloc.descriptorSetCount = 1;
        bakeAlloc.pSetLayouts = &v.coralBakeLayout;
        check(vkAllocateDescriptorSets(device, &bakeAlloc, &v.coralBakeSet), "allocate coral bake set");
        VkPushConstantRange bakePr{VK_SHADER_STAGE_COMPUTE_BIT, 0, 16};
        VkPipelineLayoutCreateInfo bakePl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        bakePl.setLayoutCount = 1;
        bakePl.pSetLayouts = &v.coralBakeLayout;
        bakePl.pushConstantRangeCount = 1;
        bakePl.pPushConstantRanges = &bakePr;
        check(vkCreatePipelineLayout(device, &bakePl, nullptr, &v.coralBakePipeLayout),
              "create coral bake pipeline layout");
        VkShaderModule bakeMod = shader("voyage_coral_bake.comp");
        VkComputePipelineCreateInfo bakeCp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        bakeCp.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
                        VK_SHADER_STAGE_COMPUTE_BIT, bakeMod, "main", nullptr};
        bakeCp.layout = v.coralBakePipeLayout;
        check(vkCreateComputePipelines(device, pipelineCache, 1, &bakeCp, nullptr, &v.coralBakePipe),
              "create coral bake pipeline");
        vkDestroyShaderModule(device, bakeMod, nullptr);
        nameObject(VK_OBJECT_TYPE_PIPELINE, v.coralBakePipe, "CoralBake");
        pipelineCacheDirty = true;

        initSchoolIndices();
        v.grid = buffer(grid.size() * sizeof(uint16_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        std::memcpy(v.grid.mapped, grid.data(), v.grid.size);
    }

    void buildVoyageMainPipelines(VkSampleCountFlagBits samples) {
        auto &v = sea;
        destroy(v.colorMsaa);
        destroy(v.depth);
        for (VkPipeline *p : {&v.backdrop, &v.creature[0], &v.creature[1], &v.seabed[0], &v.seabed[1],
                              &v.coralPrepass, &v.coral[0], &v.coral[1], &v.snow, &v.fish}) {
            if (*p)
                vkDestroyPipeline(device, *p, nullptr);
            *p = VK_NULL_HANDLE;
        }
        if (v.pass)
            vkDestroyRenderPass(device, v.pass, nullptr);
        v.msaaSamples = samples;
        v.pass = renderPass(VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, true,
                            samples);
        VkVertexInputAttributeDescription skin[] = {
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},     {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12},
            {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 24}, {3, 0, VK_FORMAT_R32G32_SFLOAT, 40},
            {4, 0, VK_FORMAT_R8G8B8A8_UINT, 48},       {5, 0, VK_FORMAT_R8G8B8A8_UNORM, 52}};
        v.backdrop = graphicsPipeline("voyage_backdrop.vert", "voyage_backdrop.frag", v.pass, v.layout, {},
                                      {}, Depth::Backdrop, false, false, -1, false, false, false, samples);
        VkVertexInputBindingDescription bedBinding{0, sizeof(V2), VK_VERTEX_INPUT_RATE_INSTANCE};
        VkVertexInputAttributeDescription bedAttr{0, 0, VK_FORMAT_R32G32_SFLOAT, 0};
        VkVertexInputBindingDescription coralVertBinding{0, 9 * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription coralVertAttrs[] = {
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12},
            {2, 0, VK_FORMAT_R32G32B32_SFLOAT, 24},
        };
        for (int fast = 0; fast < 2; ++fast) {
            v.creature[fast] = graphicsPipeline("voyage_creature.vert", "voyage_creature.frag", v.pass,
                                                v.layout,
                                                {0, sizeof(voyage::SkinVertex), VK_VERTEX_INPUT_RATE_VERTEX},
                                                skin, Depth::Write, false, false, 0, fast != 0, false, false,
                                                samples);
            v.seabed[fast] = graphicsPipeline("voyage_seabed.vert", "voyage_seabed.frag", v.pass, v.layout,
                                              bedBinding, std::span(&bedAttr, 1), Depth::Write, false, false,
                                              1, fast != 0, false, true, samples);
            v.coral[fast] = graphicsPipeline("voyage_coral.vert", "voyage_seabed.frag", v.pass, v.layout,
                                             coralVertBinding, coralVertAttrs, Depth::Equal, false, false, 2,
                                             fast != 0, false, true, samples);
        }
        v.coralPrepass = graphicsPipeline("voyage_coral.vert", nullptr, v.pass, v.layout, coralVertBinding,
                                          coralVertAttrs, Depth::Prepass, false, false, -1, false, false, true,
                                          samples);
        v.snow = graphicsPipeline("voyage_snow.vert", "voyage_snow.frag", v.pass, v.layout, {}, {},
                                  Depth::Read, true, false, -1, false, false, false, samples);
        v.fish = graphicsPipeline("voyage_fish.vert", "voyage_fish.frag", v.pass, v.layout, {}, {},
                                  Depth::Write, false, false, -1, false, false, false, samples);
    }

    void voyageFramebuffer(Image &depth, Image *colorMsaa, VkRenderPass pass, VkImageView target, int w, int h,
                           VkSampleCountFlagBits samples) {
        depth = image(w, h, VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, 1, samples);
        VkImageView views[3]{};
        uint32_t count = 2;
        if (samples != VK_SAMPLE_COUNT_1_BIT && colorMsaa) {
            *colorMsaa = image(w, h, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, 1,
                               samples);
            views[0] = colorMsaa->view;
            views[1] = depth.view;
            views[2] = target;
            count = 3;
        } else {
            views[0] = target;
            views[1] = depth.view;
        }
        VkFramebufferCreateInfo ci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        ci.renderPass = pass;
        ci.attachmentCount = count;
        ci.pAttachments = views;
        ci.width = w;
        ci.height = h;
        ci.layers = 1;
        check(vkCreateFramebuffer(device, &ci, nullptr, &depth.fb), "create voyage framebuffer");
    }

    void resizeReefMaps(int pixels) {
        auto &v = sea;
        destroy(v.reliefDepth);
        destroy(v.relief);
        destroy(v.reefLightTex);
        v.relief = image(pixels, pixels, VK_FORMAT_R16G16B16A16_SFLOAT,
                         VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        voyageFramebuffer(v.reliefDepth, nullptr, v.reliefPass, v.relief.view, pixels, pixels,
                          VK_SAMPLE_COUNT_1_BIT);
        bindImage(v.set, 3, v.relief.view);
        const int lightPixels = pixels / 2;
        v.reefLightTex = image(lightPixels, lightPixels, VK_FORMAT_R8G8B8A8_UNORM,
                               VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        v.reefLightTex.fb = framebuffer(v.reefLightTex.view, v.reefLightPass, lightPixels, lightPixels);
        bindImage(v.set, 5, v.reefLightTex.view);
    }

    void drawVoyage(const voyage::Journey &journey, int quality, int msaaRequested) {
        DebugScope scope(this, cmd, "Open Voyage");
        auto &v = sea;
        VkSampleCountFlagBits targetSamples = resolveMsaaSamples(msaaRequested);
        if (targetSamples != v.msaaSamples) {
            vkDeviceWaitIdle(device);
            buildVoyageMainPipelines(targetSamples);
        }
        if (!v.depth.handle)
            voyageFramebuffer(v.depth, &v.colorMsaa, v.pass, scene.view, sceneW, sceneH, v.msaaSamples);
        const auto &s = journey.swimmer;
        const auto &view = journey.camera;
        auto projection = view.proj;
        if (sceneW >= sceneH)
            projection.at(0, 0) *= float(sceneH) / sceneW;
        else
            projection.at(1, 1) *= float(sceneW) / sceneH;
        auto &reef = v.reef;
        const int pixels = quality < 2 ? reef.pixels / 2 : reef.pixels;
        const float lightTexel = quality < 2 ? float(reef.mapWidth) / (pixels / 2) : 0.f;
        if (!v.relief.handle || (reef.quality < 2) != (quality < 2))
            resizeReefMaps(pixels);
        bool bake = reef.update(view.eye, int(s.originX()), int(s.originZ()), quality);
        VoyageUniforms frame{projection * view.view,
                             voyage::M4::trs(s.position, s.orientation(), 1.f),
                             voyage::turtlePose(s, journey.rig, v.pivots),
                             {view.eye.x, view.eye.y, view.eye.z, s.time},
                             {s.originX(), s.originZ(), 1.f, 0.f},
                             {float(reef.x), float(reef.z), 1.f / reef.mapWidth, lightTexel}};
        std::memcpy(v.uniforms.mapped, &frame, sizeof(frame));
        {
            // Measure in model space so swimming, banking and floating-origin
            // shifts cannot create a false stroke.
            std::array<V3, 2> tip{frame.joints[voyage::TTipL].point(v.tipRest[0]),
                                  frame.joints[voyage::TTipR].point(v.tipRest[1])};
            float dt = s.time - v.lastTipTime;
            if (dt > 1e-4f && dt < .25f && v.lastTipTime >= 0) {
                float rel = 0;
                for (int i = 0; i < 2; ++i)
                    rel = std::max(rel, length(tip[size_t(i)] - v.lastTip[size_t(i)]) / dt);
                v.wakeStrength += (clamp(rel / 1.6f) - v.wakeStrength) * (1.f - std::exp(-9.f * dt));
            } else if (dt >= .25f || dt < -1e-4f) {
                v.wakeStrength = 0;
            }
            v.lastTip = tip;
            v.lastTipTime = s.time;
            auto vp = frame.viewProj * frame.model;
            for (int i = 0; i < 2; ++i) {
                auto ndc = vp.point(tip[size_t(i)]);
                bool ahead = ndc.z > 0 && ndc.z < 1;
                v.wake[size_t(i * 2)] = ahead ? ndc.x * .5f + .5f : -1.f;
                v.wake[size_t(i * 2 + 1)] = ahead ? ndc.y * .5f + .5f : -1.f;
            }
            v.wake[4] = v.wakeStrength;
        }
        // Growing the coral cache updates the graphics set. Bind it afterwards.
        auto bindSet = [&] {
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v.layout, 0, 1, &v.set, 0, nullptr);
        };
        auto bind = [&](VkPipeline p) { vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p); };
        const uint32_t vertsPerRock = v.rockVerts[quality];
        const uint32_t rockIdxCount = v.rockLod[quality][0].count;
        VkDeviceSize zero = 0;
        if (bake) {
            beginTiming(TP_Bake);
            DebugScope reliefScope(this, cmd, "Reef relief");
            const uint32_t totalRocks = uint32_t(reef.rocks.size());
            const size_t stride = size_t(vertsPerRock) * 9 * sizeof(float);
            bool grow = v.coralVerts.size < std::max<size_t>(1, totalRocks) * stride;
            if (grow) {
                // Leave room for small changes in density on the next few updates.
                size_t slots = std::min<size_t>(reef.capacity, totalRocks + 128);
                if (slots * stride > properties.limits.maxStorageBufferRange)
                    slots = std::max<size_t>(1, totalRocks);
                size_t neededBytes = slots * stride;
                destroy(v.coralVerts);
                v.coralVerts = buffer(neededBytes,
                                      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                      false);
                VkDescriptorBufferInfo bInfos[3] = {
                    {v.rocks.handle, 0, v.rocks.size},
                    {v.coralDenseMap.handle, 0, v.coralDenseMap.size},
                    {v.coralVerts.handle, 0, v.coralVerts.size},
                };
                VkWriteDescriptorSet bWrites[5]{};
                for (uint32_t i = 0; i < 3; ++i)
                    bWrites[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, v.coralBakeSet, i, 0, 1,
                                  VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &bInfos[i], nullptr};
                for (uint32_t i = 0; i < 2; ++i)
                    bWrites[3 + i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, v.set, 8 + i, 0, 1,
                                      VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &bInfos[1 + i], nullptr};
                vkUpdateDescriptorSets(device, 5, bWrites, 0, nullptr);
            }
            const auto &updates = grow ? reef.rocks : reef.dirty;
            if (!updates.empty()) {
                std::memcpy(v.rocks.mapped, updates.data(), updates.size() * sizeof(voyage::Outcrop));
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, v.coralBakePipe);
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, v.coralBakePipeLayout, 0, 1,
                                        &v.coralBakeSet, 0, nullptr);
                struct BakeParams {
                    float ox, oz;
                    uint32_t rockCount, vertsPerRock;
                } bp{s.originX(), s.originZ(), uint32_t(updates.size()), vertsPerRock};
                vkCmdPushConstants(cmd, v.coralBakePipeLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(bp),
                                   &bp);
                vkCmdDispatch(cmd, (vertsPerRock + 63u) / 64u, bp.rockCount, 1);
                VkMemoryBarrier mem{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
                mem.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
                mem.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_SHADER_READ_BIT;
                vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                     VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT,
                                     0, 1, &mem, 0, nullptr, 0, nullptr);
            }
            bindSet();
            beginPass(v.reliefPass, v.reliefDepth.fb, pixels, pixels, 2);
            if (totalRocks > 0) {
                bind(v.reliefPipeline);
                vkCmdBindVertexBuffers(cmd, 0, 1, &v.coralVerts.handle, &zero);
                vkCmdBindIndexBuffer(cmd, v.grid.handle, 0, VK_INDEX_TYPE_UINT16);
                Push params{};
                params.screen[0] = 1.f;
                push(v.layout, params);
                for (uint32_t idx = 0; idx < totalRocks; ++idx) {
                    const auto &r = reef.rocks[idx];
                    if (std::abs(r.x - reef.x) < reef.mapWidth / 2 + 2 &&
                        std::abs(r.z - reef.z) < reef.mapWidth / 2 + 2)
                        vkCmdDrawIndexed(cmd, rockIdxCount, 1, v.bedIndices, int32_t(r.slot * vertsPerRock), 0);
                }
            }
            vkCmdEndRenderPass(cmd);
            // Each bed vertex and fragment can read a neighbourhood of the map.
            barrier(v.relief.handle, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
            // Bake seabed reef lighting once per relief update (23 taps -> 1 bilinear tap).
            beginPass(v.reefLightPass, v.reefLightTex.fb, pixels / 2, pixels / 2);
            bind(v.reefLightPipe);
            vkCmdDraw(cmd, 3, 1, 0, 0);
            vkCmdEndRenderPass(cmd);
            barrier(v.reefLightTex.handle, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
            endTiming(TP_Bake);
        } else {
            bindSet();
        }
        beginTiming(TP_Voyage);
        const int fast = quality <= 1 ? 1 : 0;
        if (fast) {
            beginPass(v.causticPass, v.causticMap.fb, VoyageGpu::causticSize, VoyageGpu::causticSize);
            bind(v.causticPipe);
            vkCmdDraw(cmd, 3, 1, 0, 0);
            vkCmdEndRenderPass(cmd);
            barrier(v.causticMap.handle, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        }
        beginPass(v.pass, v.depth.fb, sceneW, sceneH, 2);
        bind(v.creature[fast]);
        vkCmdBindVertexBuffers(cmd, 0, 1, &v.vertices.handle, &zero);
        vkCmdBindIndexBuffer(cmd, v.indices.handle, 0, VK_INDEX_TYPE_UINT32);
        vkCmdDrawIndexed(cmd, v.indexCount, 1, 0, 0, 0);
        // Depth-prepass then shade cached outcrops front-to-back BEFORE the seabed so
        // every coral pixel is shaded once and covered seabed pixels fail early-Z.
        vkCmdBindIndexBuffer(cmd, v.grid.handle, 0, VK_INDEX_TYPE_UINT16);
        uint32_t rockCount = reef.visibleIndices(v.visibleRockIds.data(), frame.viewProj, view.eye);
        std::sort(v.visibleRockIds.begin(), v.visibleRockIds.begin() + rockCount,
                  [&](uint32_t ia, uint32_t ib) {
                      const auto &a = reef.rocks[ia], &b = reef.rocks[ib];
                      float dax = a.x - view.eye.x, daz = a.z - view.eye.z;
                      float dbx = b.x - view.eye.x, dbz = b.z - view.eye.z;
                      return dax * dax + daz * daz < dbx * dbx + dbz * dbz;
                  });
        if (rockCount > 0) {
            vkCmdBindVertexBuffers(cmd, 0, 1, &v.coralVerts.handle, &zero);
            // Both passes must draw exactly the same morphed positions for depth equality.
            Push params{};
            params.screen[1] = float(vertsPerRock);
            params.screen[2] = float(v.rockVerts.back());
            push(v.layout, params);
            static_assert(voyage::Reef::capacity <= 4096);
            for (auto pipeline : {v.coralPrepass, v.coral[fast]}) {
                bind(pipeline);
                for (uint32_t i = 0; i < rockCount; ++i) {
                    const auto &r = reef.rocks[v.visibleRockIds[i]];
                    float dx = r.x - view.eye.x, dz = r.z - view.eye.z;
                    auto detail = voyage::rockDetail(fast ? std::sqrt(dx * dx + dz * dz) : 0.f,
                                                     r.size, quality);
                    uint32_t base = r.slot * vertsPerRock;
                    // One instance per rock. Carry the blend in firstInstance to avoid
                    // a push constant update for each draw (slot:12, level:1, weight:16).
                    uint32_t morph = 0;
                    if (detail.morph > 0.f)
                        morph = r.slot | (uint32_t(detail.level) << 12) |
                                (uint32_t(detail.morph * 65535.f + .5f) << 13);
                    auto range = v.rockLod[quality][detail.level];
                    vkCmdDrawIndexed(cmd, range.count, 1, range.first, int32_t(base), morph);
                }
            }
        }
        // Frustum-cull and front-to-back sort 32x32-cell seabed chunks.
        struct Plane {
            V3 n;
            float d;
        };
        const auto &vp = frame.viewProj;
        std::array<Plane, 5> planes{};
        for (int i = 0; i < 4; ++i) {
            auto comp = [&](int col) { return vp.at(3, col) + (i % 2 ? 1.f : -1.f) * vp.at(i / 2, col); };
            planes[size_t(i)] = {{comp(0), comp(1), comp(2)}, comp(3)};
        }
        planes[4] = {{vp.at(2, 0), vp.at(2, 1), vp.at(2, 2)}, vp.at(2, 3)}; // Vulkan near z >= 0
        float snapX = std::round(view.eye.x * 8.f);
        float snapZ = std::round(view.eye.z * 8.f);
        struct ChunkOrder {
            V2 origin;
            float dist2;
        };
        std::array<ChunkOrder, VoyageGpu::bedGridChunks * VoyageGpu::bedGridChunks> visibleChunks{};
        uint32_t chunkCount = 0;
        constexpr int cN = VoyageGpu::bedChunkCells;
        constexpr int halfCells = VoyageGpu::bedGridChunks * cN / 2; // 192
        constexpr float minY = -4.5f, maxY = 4.5f;
        for (int cz = 0; cz < VoyageGpu::bedGridChunks; ++cz) {
            int cellZ = -halfCells + cz * cN;
            float z0 = (snapZ + float(cellZ)) * .125f;
            float z1 = z0 + float(cN) * .125f;
            for (int cx = 0; cx < VoyageGpu::bedGridChunks; ++cx) {
                int cellX = -halfCells + cx * cN;
                float x0 = (snapX + float(cellX)) * .125f;
                float x1 = x0 + float(cN) * .125f;
                if (fast) {
                    float dx = std::clamp(view.eye.x, x0, x1) - view.eye.x;
                    float dz = std::clamp(view.eye.z, z0, z1) - view.eye.z;
                    if (dx * dx + dz * dz > reef.fogEnd * reef.fogEnd)
                        continue;
                }
                bool inside = true;
                for (const auto &p : planes) {
                    float px = p.n.x >= 0.f ? x1 : x0;
                    float py = p.n.y >= 0.f ? maxY : minY;
                    float pz = p.n.z >= 0.f ? z1 : z0;
                    if (p.n.x * px + p.n.y * py + p.n.z * pz + p.d < 0.f) {
                        inside = false;
                        break;
                    }
                }
                if (inside) {
                    float dx = .5f * (x0 + x1) - view.eye.x;
                    float dz = .5f * (z0 + z1) - view.eye.z;
                    visibleChunks[chunkCount++] = {{float(cellX), float(cellZ)}, dx * dx + dz * dz};
                }
            }
        }
        std::sort(visibleChunks.begin(), visibleChunks.begin() + chunkCount,
                  [](const ChunkOrder &a, const ChunkOrder &b) { return a.dist2 < b.dist2; });
        auto *chunkOut = static_cast<V2 *>(v.bedChunks.mapped);
        for (uint32_t i = 0; i < chunkCount; ++i)
            chunkOut[i] = visibleChunks[i].origin;
        if (chunkCount > 0) {
            bind(v.seabed[fast]);
            vkCmdBindVertexBuffers(cmd, 0, 1, &v.bedChunks.handle, &zero);
            vkCmdDrawIndexed(cmd, v.bedIndices, chunkCount, 0, 0, 0);
        }
        bind(v.fish);
        vkCmdBindIndexBuffer(cmd, schoolIndices.handle, 0, VK_INDEX_TYPE_UINT16);
        vkCmdDrawIndexed(cmd, uint32_t(schoolIndices.size / sizeof(uint16_t)), 32, 0, 0, 0);
        bind(v.backdrop);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        bind(v.snow);
        vkCmdDraw(cmd, 6, 1024 * (quality + 1), 0, 0);
        vkCmdEndRenderPass(cmd);
        endTiming(TP_Voyage);
    }

    struct WreckUniforms {
        voyage::M4 viewProj;
        std::array<float, 4> eye, params, waterTint;
        std::array<uint32_t, 80> sharkMask;
        voyage::M4 invViewProj;
        std::array<float, 4> invScene;
    };
    struct SharkGpu {
        voyage::M4 model;
        std::array<float, 4> meta;
        std::array<voyage::M4, 12> joints;
    };
    struct TaaUniforms {
        voyage::M4 reproj;
        std::array<float, 4> jitterAndTexel;
        std::array<float, 4> params;
    };
    struct WreckGpu {
        // Fixed sun projection, independent of the viewing camera and window.
        static constexpr int shadowWidth = 2048, shadowHeight = 1280;
        static constexpr int sharkShadowWidth = 1024, sharkShadowHeight = 640;
        static constexpr int shadowTilesX = 64, shadowTilesY = 40;
        static constexpr int causticSize = 256;
        VkRenderPass shadowPass{}, hullMinPass{}, sandShadowPass{}, causticPass{};
        VkPipeline hullShadow{}, sharkShadow{}, hullMinPipe{}, sandShadowPipe{}, causticPipe{};
        VkSampler shadowSampler{};
        Image hullDepth, sharkDepth, hullMinDepth, sandHullVis, causticMap;
        bool hullShadowReady{}, sharkShadowInit{};
        float sharkBoundRadius = 0.75f;
        VkRenderPass pass{};
        VkSampleCountFlagBits msaaSamples = VK_SAMPLE_COUNT_1_BIT;
        VkDescriptorPool pool{}, taaPool{};
        VkDescriptorSetLayout bindings{}, taaBindings{};
        VkPipelineLayout layout{}, taaLayout{};
        VkDescriptorSet set{};
        std::array<VkDescriptorSet, 2> taaSet{}, taaSceneSet{}, taaComposeSet{};
        std::array<VkPipeline, 6> taaPipe{}; // [fast * 3 + msaaIdx (0=1x, 1=2x, 2=4x)]
        std::array<Image, 2> taaHistory{};
        Buffer taaUbo;
        voyage::M4 taaPrevUnjitteredVP{};
        V3 taaPrevEye{};
        uint32_t taaFrame = 0;
        int taaIndex = 0;
        bool taaValid = false, taaLastCut = false;
        VkSampler sampler{};
        VkPipeline hullPrepass{}, fish{}, snow{};
        std::array<VkPipeline, 2> backdrop{}, hull{}, hullSeam{}, hullSteel{}, hullStone{}, rigging{}, seabed{},
            shark{};
        Image colorMsaa, depth, wreckAlbedo, wreckMaterial, sharkAlbedo, sharkMaterial, surface;
        Buffer hullVertices, hullIndices, sharkVertices, sharkIndices, sharkShadowIndices;
        Buffer uniforms, sharkSsbo, fishInstances;
        uint32_t hullScanCount{}, hullSeamFirst{}, hullSeamCount{}, hullSteelFirst{}, hullSteelCount{};
        uint32_t hullStoneFirst{}, hullStoneCount{};
        uint32_t hullIndexCount{}, riggingIndexCount{}, sharkIndexCount{}, sharkShadowIndexCount{},
            sandIndexCount{};
        std::array<V3, shipwreck::SharkJointCount> sharkPivots{};
        std::vector<shipwreck::FishInstance> fishScratch;
    } wreck;

    void destroyShipwreckTaaTargets() {
        destroy(wreck.taaHistory[0]);
        destroy(wreck.taaHistory[1]);
        wreck.taaValid = false;
        wreck.taaLastCut = false;
    }

    void bindShipwreckTaaDescriptors() {
        auto &w = wreck;
        if (!w.taaSet[0] || !w.taaHistory[0].view || !w.depth.view)
            return;
        VkDescriptorBufferInfo uboInfo{w.taaUbo.handle, 0, sizeof(TaaUniforms)};
        for (int i = 0; i < 2; ++i) {
            VkWriteDescriptorSet wu{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, w.taaSet[size_t(i)], 0,
                                    0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
            vkUpdateDescriptorSets(device, 1, &wu, 0, nullptr);
            bindImage(w.taaSet[size_t(i)], 1, scene.view);
            bindImage(w.taaSet[size_t(i)], 2, w.taaHistory[size_t(1 - i)].view);
            bindImage(w.taaSet[size_t(i)], 3, w.depth.view, w.shadowSampler);
            bindImage(w.taaSceneSet[size_t(i)], 0, w.taaHistory[size_t(i)].view);
            bindImage(w.taaComposeSet[size_t(i)], 0, w.taaHistory[size_t(i)].view);
            bindImage(w.taaComposeSet[size_t(i)], 1, bloomB.view);
        }
    }

    void wreckFramebuffer(Image &depth, Image *colorMsaa, VkImageView target, int w, int h,
                          VkSampleCountFlagBits samples) {
        depth = image(w, h, VK_FORMAT_D32_SFLOAT,
                      VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 1, samples);
        VkImageView views[3]{};
        uint32_t count = 2;
        if (samples != VK_SAMPLE_COUNT_1_BIT && colorMsaa) {
            *colorMsaa = image(w, h, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, 1,
                               samples);
            views[0] = colorMsaa->view;
            views[1] = depth.view;
            views[2] = target;
            count = 3;
        } else {
            views[0] = target;
            views[1] = depth.view;
        }
        VkFramebufferCreateInfo ci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        ci.renderPass = wreck.pass;
        ci.attachmentCount = count;
        ci.pAttachments = views;
        ci.width = w;
        ci.height = h;
        ci.layers = 1;
        check(vkCreateFramebuffer(device, &ci, nullptr, &depth.fb), "create shipwreck framebuffer");
    }

    void buildShipwreckMainPipelines(VkSampleCountFlagBits samples) {
        auto &w = wreck;
        destroy(w.colorMsaa);
        destroy(w.depth);
        for (VkPipeline *p : {&w.backdrop[0], &w.backdrop[1], &w.hullPrepass, &w.hull[0], &w.hull[1],
                              &w.hullSeam[0], &w.hullSeam[1], &w.hullSteel[0], &w.hullSteel[1],
                              &w.hullStone[0], &w.hullStone[1], &w.rigging[0], &w.rigging[1], &w.seabed[0],
                              &w.seabed[1], &w.shark[0], &w.shark[1], &w.fish, &w.snow}) {
            if (*p)
                vkDestroyPipeline(device, *p, nullptr);
            *p = VK_NULL_HANDLE;
        }
        if (w.pass)
            vkDestroyRenderPass(device, w.pass, nullptr);
        w.msaaSamples = samples;
        w.taaValid = false;
        w.taaLastCut = false;
        w.pass = renderPass(VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, true,
                            samples, true);
        VkVertexInputAttributeDescription hullAttrs[] = {
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12},
            {2, 0, VK_FORMAT_R32G32_SFLOAT, 24},   {3, 0, VK_FORMAT_R32_SFLOAT, 32},
            {4, 0, VK_FORMAT_R32_SFLOAT, 36},      {5, 0, VK_FORMAT_R32_SFLOAT, 40},
            {6, 0, VK_FORMAT_R32_SFLOAT, 44},
        };
        w.hullPrepass = graphicsPipeline("shipwreck_hull.vert", nullptr, w.pass, w.layout,
                                         {0, sizeof(shipwreck::WreckVertex), VK_VERTEX_INPUT_RATE_VERTEX},
                                         hullAttrs, Depth::Prepass, false, false, -1, false, false, false,
                                         samples);
        VkVertexInputAttributeDescription skinAttrs[] = {
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},     {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12},
            {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 24}, {3, 0, VK_FORMAT_R32G32_SFLOAT, 40},
            {4, 0, VK_FORMAT_R8G8B8A8_UINT, 48},       {5, 0, VK_FORMAT_R8G8B8A8_UNORM, 52},
        };
        for (int fast = 0; fast < 2; ++fast) {
            w.backdrop[fast] = graphicsPipeline("shipwreck_backdrop.vert", "shipwreck_backdrop.frag", w.pass,
                                                w.layout, {}, {}, Depth::Backdrop, false, false, 0,
                                                fast != 0, false, false, samples);
            w.hull[fast] = graphicsPipeline("shipwreck_hull.vert", "shipwreck_hull.frag", w.pass, w.layout,
                                            {0, sizeof(shipwreck::WreckVertex), VK_VERTEX_INPUT_RATE_VERTEX},
                                            hullAttrs, Depth::Equal, false, false, 1, fast != 0, false, false,
                                            samples);
            w.hullSeam[fast] = graphicsPipeline(
                "shipwreck_hull.vert", "shipwreck_hull.frag", w.pass, w.layout,
                {0, sizeof(shipwreck::WreckVertex), VK_VERTEX_INPUT_RATE_VERTEX}, hullAttrs, Depth::Equal,
                false, false, 5, fast != 0, false, false, samples);
            w.hullSteel[fast] = graphicsPipeline(
                "shipwreck_hull.vert", "shipwreck_hull.frag", w.pass, w.layout,
                {0, sizeof(shipwreck::WreckVertex), VK_VERTEX_INPUT_RATE_VERTEX}, hullAttrs, Depth::Equal,
                false, false, 3, fast != 0, false, false, samples);
            w.hullStone[fast] = graphicsPipeline(
                "shipwreck_hull.vert", "shipwreck_hull.frag", w.pass, w.layout,
                {0, sizeof(shipwreck::WreckVertex), VK_VERTEX_INPUT_RATE_VERTEX}, hullAttrs, Depth::Equal,
                false, false, 4, fast != 0, false, false, samples);
            w.rigging[fast] = graphicsPipeline(
                "shipwreck_hull.vert", "shipwreck_hull.frag", w.pass, w.layout,
                {0, sizeof(shipwreck::WreckVertex), VK_VERTEX_INPUT_RATE_VERTEX}, hullAttrs, Depth::Read,
                true, false, 2, fast != 0, false, false, samples);
            w.seabed[fast] = graphicsPipeline(
                "shipwreck_seabed.vert", "shipwreck_seabed.frag", w.pass, w.layout,
                {0, sizeof(shipwreck::WreckVertex), VK_VERTEX_INPUT_RATE_VERTEX},
                std::span(hullAttrs).first(3), Depth::Write, false, false, 0, fast != 0, false, false,
                samples);
            w.shark[fast] = graphicsPipeline(
                "shipwreck_shark.vert", "shipwreck_shark.frag", w.pass, w.layout,
                {0, sizeof(voyage::SkinVertex), VK_VERTEX_INPUT_RATE_VERTEX}, skinAttrs, Depth::Write, false,
                false, 0, fast != 0, false, true, samples);
        }
        VkVertexInputAttributeDescription fishAttrs[] = {
            {0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16},
        };
        w.fish = graphicsPipeline("shipwreck_fish.vert", "shipwreck_fish.frag", w.pass, w.layout,
                                  {0, sizeof(shipwreck::FishInstance), VK_VERTEX_INPUT_RATE_INSTANCE},
                                  fishAttrs, Depth::Write, false, false, -1, false, false, false, samples);
        w.snow = graphicsPipeline("shipwreck_snow.vert", "shipwreck_snow.frag", w.pass, w.layout, {}, {},
                                  Depth::Read, true, false, -1, false, false, false, samples);
    }

    void initWreckShadows() {
        auto &w = wreck;
        VkAttachmentDescription depth{};
        depth.format = VK_FORMAT_D16_UNORM;
        depth.samples = VK_SAMPLE_COUNT_1_BIT;
        depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        depth.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        depth.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depth.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.pDepthStencilAttachment = &ref;
        // Sampling and writing use different projections, so synchronize the whole map.
        constexpr auto tests = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        VkSubpassDependency deps[] = {
            {VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, tests,
             VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, 0},
            {0, VK_SUBPASS_EXTERNAL, tests, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
             VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, 0},
        };
        VkRenderPassCreateInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        pass.attachmentCount = pass.subpassCount = 1;
        pass.pAttachments = &depth;
        pass.pSubpasses = &sub;
        pass.dependencyCount = uint32_t(std::size(deps));
        pass.pDependencies = deps;
        check(vkCreateRenderPass(device, &pass, nullptr, &w.shadowPass), "create wreck shadow pass");

        VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fb.renderPass = w.shadowPass;
        fb.attachmentCount = fb.layers = 1;
        w.hullDepth = image(w.shadowWidth, w.shadowHeight, depth.format,
                            VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        fb.width = w.shadowWidth;
        fb.height = w.shadowHeight;
        fb.pAttachments = &w.hullDepth.view;
        check(vkCreateFramebuffer(device, &fb, nullptr, &w.hullDepth.fb), "create wreck hull shadow framebuffer");

        w.sharkDepth = image(w.sharkShadowWidth, w.sharkShadowHeight, depth.format,
                             VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        fb.width = w.sharkShadowWidth;
        fb.height = w.sharkShadowHeight;
        fb.pAttachments = &w.sharkDepth.view;
        check(vkCreateFramebuffer(device, &fb, nullptr, &w.sharkDepth.fb), "create wreck shark shadow framebuffer");
        VkSamplerCreateInfo sc{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sc.addressModeU = sc.addressModeV = sc.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        check(vkCreateSampler(device, &sc, nullptr, &w.shadowSampler), "create wreck shadow sampler");

        w.hullMinPass = renderPass(VK_FORMAT_R32_SFLOAT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        w.hullMinDepth = image(w.shadowTilesX, w.shadowTilesY, VK_FORMAT_R32_SFLOAT,
                               VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        w.hullMinDepth.fb = framebuffer(w.hullMinDepth.view, w.hullMinPass, w.shadowTilesX, w.shadowTilesY);

        w.sandShadowPass = renderPass(VK_FORMAT_R8G8_UNORM, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        w.sandHullVis = image(w.shadowWidth, w.shadowHeight, VK_FORMAT_R8G8_UNORM,
                              VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        w.sandHullVis.fb = framebuffer(w.sandHullVis.view, w.sandShadowPass, w.shadowWidth, w.shadowHeight);

        w.causticPass = renderPass(VK_FORMAT_R16G16_SFLOAT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        w.causticMap = image(WreckGpu::causticSize, WreckGpu::causticSize, VK_FORMAT_R16G16_SFLOAT,
                             VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        w.causticMap.fb = framebuffer(w.causticMap.view, w.causticPass, WreckGpu::causticSize,
                                      WreckGpu::causticSize);
    }

    void initShipwreck() {
        auto &w = wreck;
        ensureSharedNoise3D();
        shipwreck::WreckMesh hullMesh(false);
        shipwreck::SharkMesh sharkMesh;
        w.sharkPivots = sharkMesh.pivots;
        float maxSharkR = 0.f;
        for (const auto &v : sharkMesh.vertices)
            maxSharkR = std::max(maxSharkR, length(v.position));
        w.sharkBoundRadius = maxSharkR * 1.25f;

        const auto ranges = shipwreck::prepareGeometry(hullMesh);
        w.hullScanCount = ranges.firstSeam;
        w.hullSeamFirst = ranges.firstSeam;
        w.hullSeamCount = ranges.firstSteel - ranges.firstSeam;
        w.hullSteelFirst = ranges.firstSteel;
        w.hullSteelCount = ranges.firstStone - ranges.firstSteel;
        w.hullStoneFirst = ranges.firstStone;
        w.hullStoneCount = ranges.firstWire - ranges.firstStone;
        w.hullIndexCount = ranges.firstWire;
        w.riggingIndexCount = ranges.firstSand - ranges.firstWire;
        w.sandIndexCount = uint32_t(hullMesh.indices.size()) - ranges.firstSand;
        w.hullVertices = buffer(hullMesh.vertices.size() * sizeof(shipwreck::WreckVertex),
                                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        w.hullIndices = buffer(hullMesh.indices.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        std::memcpy(w.hullVertices.mapped, hullMesh.vertices.data(), w.hullVertices.size);
        std::memcpy(w.hullIndices.mapped, hullMesh.indices.data(), w.hullIndices.size);

        w.sharkIndexCount = uint32_t(sharkMesh.indices.size());
        w.sharkVertices = buffer(sharkMesh.vertices.size() * sizeof(voyage::SkinVertex),
                                 VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        w.sharkIndices = buffer(w.sharkIndexCount * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        std::memcpy(w.sharkVertices.mapped, sharkMesh.vertices.data(), w.sharkVertices.size);
        std::memcpy(w.sharkIndices.mapped, sharkMesh.indices.data(), w.sharkIndices.size);

        // Build a conservative shadow-only shark LOD via 2.2cm spatial vertex clustering
        // (sub-texel vs the 6.25cm 1024x640 shadow map), picking the outermost vertex per cell
        // so dorsal, pectoral, and tail fin silhouettes never shrink.
        {
            constexpr float invCell = 1.f / 0.022f;
            auto cellKey = [&](V3 p) -> uint64_t {
                uint64_t ix = uint64_t(int64_t(std::floor(p.x * invCell)) + 32768) & 0xFFFFFu;
                uint64_t iy = uint64_t(int64_t(std::floor(p.y * invCell)) + 32768) & 0xFFFFFu;
                uint64_t iz = uint64_t(int64_t(std::floor(p.z * invCell)) + 32768) & 0xFFFFFu;
                return (ix << 40) | (iy << 20) | iz;
            };
            std::unordered_map<uint64_t, uint32_t> cellRep;
            cellRep.reserve(sharkMesh.vertices.size() / 2);
            std::vector<uint32_t> remap(sharkMesh.vertices.size());
            for (uint32_t i = 0; i < uint32_t(sharkMesh.vertices.size()); ++i) {
                V3 p = sharkMesh.vertices[i].position;
                uint64_t k = cellKey(p);
                auto [it, inserted] = cellRep.emplace(k, i);
                if (!inserted) {
                    V3 prev = sharkMesh.vertices[it->second].position;
                    float rNew = p.y * p.y + p.z * p.z;
                    float rOld = prev.y * prev.y + prev.z * prev.z;
                    if (rNew > rOld)
                        it->second = i;
                }
            }
            for (uint32_t i = 0; i < uint32_t(sharkMesh.vertices.size()); ++i)
                remap[i] = cellRep[cellKey(sharkMesh.vertices[i].position)];

            std::vector<uint32_t> shadowIdx;
            shadowIdx.reserve(sharkMesh.indices.size() / 4);
            std::unordered_map<uint64_t, bool> seenTri;
            seenTri.reserve(sharkMesh.indices.size() / 12);
            for (size_t i = 0; i + 2 < sharkMesh.indices.size(); i += 3) {
                uint32_t a = remap[sharkMesh.indices[i]];
                uint32_t b = remap[sharkMesh.indices[i + 1]];
                uint32_t c = remap[sharkMesh.indices[i + 2]];
                if (a == b || b == c || c == a)
                    continue;
                // Preserve winding while canonicalising cyclic order for deduplication.
                if (b < a && b < c) { uint32_t t = a; a = b; b = c; c = t; }
                else if (c < a && c < b) { uint32_t t = c; c = b; b = a; a = t; }
                uint64_t tk = (uint64_t(a) << 40) | (uint64_t(b) << 20) | uint64_t(c);
                if (seenTri.emplace(tk, true).second) {
                    shadowIdx.push_back(a);
                    shadowIdx.push_back(b);
                    shadowIdx.push_back(c);
                }
            }
            w.sharkShadowIndexCount = uint32_t(shadowIdx.size());
            w.sharkShadowIndices =
                buffer(shadowIdx.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
            std::memcpy(w.sharkShadowIndices.mapped, shadowIdx.data(), w.sharkShadowIndices.size);
        }

        w.uniforms = buffer(sizeof(WreckUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        w.sharkSsbo = buffer(shipwreck::kMaxSharks * sizeof(SharkGpu), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        w.fishInstances = buffer(shipwreck::kMaxFishCount * sizeof(shipwreck::FishInstance),
                                 VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);

        VkSamplerCreateInfo sc{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sc.minFilter = sc.magFilter = VK_FILTER_LINEAR;
        sc.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        sc.maxLod = VK_LOD_CLAMP_NONE;
        sc.anisotropyEnable = anisotropy;
        sc.maxAnisotropy = std::min(16.f, properties.limits.maxSamplerAnisotropy);
        check(vkCreateSampler(device, &sc, nullptr, &w.sampler), "create shipwreck sampler");

        auto surface = voyage::surfaceMap();
        // The BC3 material follows the BC1 chain and needs a 16-byte aligned
        // start. Its own size is a multiple of 16, so align the end of both.
        const size_t padding = (16 - hullMesh.maps.size() % 16) % 16;
        size_t totalStaging = padding + hullMesh.maps.size() + sharkMesh.maps.size() + surface.size();
        Buffer staging = buffer(totalStaging, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        auto *dstPtr = static_cast<uint8_t *>(staging.mapped) + padding;
        std::memcpy(dstPtr, hullMesh.maps.data(), hullMesh.maps.size());
        dstPtr += hullMesh.maps.size();
        std::memcpy(dstPtr, sharkMesh.maps.data(), sharkMesh.maps.size());
        dstPtr += sharkMesh.maps.size();
        std::memcpy(dstPtr, surface.data(), surface.size());

        VkDeviceSize offset = padding;
        auto uploadMap = [&](Image &dst, VkFormat format, uint32_t width, uint32_t blockBytes = 0) {
            std::vector<VkBufferImageCopy> regions;
            for (uint32_t d = width; d; d /= 2) {
                VkBufferImageCopy copy{};
                copy.bufferOffset = offset;
                copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, uint32_t(regions.size()), 0, 1};
                copy.imageExtent = {d, d, 1};
                regions.push_back(copy);
                if (blockBytes) {
                    uint32_t bw = std::max(1u, (d + 3u) / 4u);
                    offset += VkDeviceSize(bw) * bw * blockBytes;
                } else {
                    offset += VkDeviceSize(d) * d * 4;
                }
            }
            uint32_t levels = uint32_t(regions.size());
            dst = image(width, width, format, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                        levels);
            barrier(dst.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT, levels);
            vkCmdCopyBufferToImage(cmd, staging.handle, dst.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                   levels, regions.data());
            barrier(dst.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, levels);
        };
        if (!bcCompression)
            throw std::runtime_error("shipwreck biome requires Vulkan BC texture compression");
        beginCommand();
        uploadMap(w.wreckAlbedo, VK_FORMAT_BC1_RGB_SRGB_BLOCK, hullMesh.texSize, 8);
        uploadMap(w.wreckMaterial, VK_FORMAT_BC3_UNORM_BLOCK, hullMesh.texSize / 2, 16);
        uploadMap(w.sharkAlbedo, VK_FORMAT_R8G8B8A8_SRGB, sharkMesh.size);
        uploadMap(w.sharkMaterial, VK_FORMAT_R8G8B8A8_UNORM, sharkMesh.size / 2);
        uploadMap(w.surface, VK_FORMAT_R8G8B8A8_UNORM, voyage::surfaceSize);
        submitImmediate();
        destroy(staging);

        initWreckShadows();
        VkDescriptorPoolSize sizes[] = {
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 11},
        };
        VkDescriptorPoolCreateInfo pci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pci.maxSets = 1;
        pci.poolSizeCount = uint32_t(std::size(sizes));
        pci.pPoolSizes = sizes;
        check(vkCreateDescriptorPool(device, &pci, nullptr, &w.pool), "create shipwreck descriptor pool");

        VkDescriptorSetLayoutBinding bindings[] = {
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1,
             VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {5, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {6, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {7, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {8, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {9, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {10, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {11, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {12, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        };
        VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        lci.bindingCount = uint32_t(std::size(bindings));
        lci.pBindings = bindings;
        check(vkCreateDescriptorSetLayout(device, &lci, nullptr, &w.bindings), "create shipwreck bindings");
        VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        dai.descriptorPool = w.pool;
        dai.descriptorSetCount = 1;
        dai.pSetLayouts = &w.bindings;
        check(vkAllocateDescriptorSets(device, &dai, &w.set), "allocate shipwreck descriptor set");
        w.layout = pipelineLayout(w.bindings);

        VkDescriptorBufferInfo uboInfo{w.uniforms.handle, 0, sizeof(WreckUniforms)};
        VkDescriptorBufferInfo ssboInfo{w.sharkSsbo.handle, 0, w.sharkSsbo.size};
        VkWriteDescriptorSet writes[2]{};
        writes[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, w.set, 0, 0, 1,
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
        writes[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, w.set, 1, 0, 1,
                     VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &ssboInfo, nullptr};
        vkUpdateDescriptorSets(device, 2, writes, 0, nullptr);
        bindImage(w.set, 2, w.wreckAlbedo.view, w.sampler);
        bindImage(w.set, 3, w.wreckMaterial.view, w.sampler);
        bindImage(w.set, 4, w.sharkAlbedo.view, w.sampler);
        bindImage(w.set, 5, w.sharkMaterial.view, w.sampler);
        bindImage(w.set, 6, w.surface.view, w.sampler);
        bindImage(w.set, 7, w.hullDepth.view, w.shadowSampler);
        bindImage(w.set, 8, w.sharkDepth.view, w.shadowSampler);
        bindImage(w.set, 9, w.hullMinDepth.view, w.shadowSampler);
        bindImage(w.set, 10, w.sandHullVis.view);
        bindImage(w.set, 11, w.causticMap.view, noiseSampler);
        bindImage(w.set, 12, sharedNoise3D.view, noiseSampler);

        VkVertexInputAttributeDescription hullAttrs[] = {
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12},
            {2, 0, VK_FORMAT_R32G32_SFLOAT, 24},   {3, 0, VK_FORMAT_R32_SFLOAT, 32},
            {4, 0, VK_FORMAT_R32_SFLOAT, 36},      {5, 0, VK_FORMAT_R32_SFLOAT, 40},
            {6, 0, VK_FORMAT_R32_SFLOAT, 44},
        };
        VkVertexInputAttributeDescription skinAttrs[] = {
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},     {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12},
            {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 24}, {3, 0, VK_FORMAT_R32G32_SFLOAT, 40},
            {4, 0, VK_FORMAT_R8G8B8A8_UINT, 48},       {5, 0, VK_FORMAT_R8G8B8A8_UNORM, 52},
        };
        w.hullMinPipe = graphicsPipeline("fullscreen.vert", "shipwreck_hull_min.frag", w.hullMinPass,
                                         w.layout, {}, {}, Depth::None);
        w.sandShadowPipe = graphicsPipeline("shipwreck_sand_shadow.vert", "shipwreck_sand_shadow.frag",
                                            w.sandShadowPass, w.layout,
                                            {0, sizeof(shipwreck::WreckVertex), VK_VERTEX_INPUT_RATE_VERTEX},
                                            std::span(hullAttrs).first(3), Depth::None);
        w.causticPipe = graphicsPipeline("fullscreen.vert", "shipwreck_caustics_bake.frag", w.causticPass,
                                         w.layout, {}, {}, Depth::None, false, false, 0, true);
        w.hullShadow = graphicsPipeline("shipwreck_hull.vert", nullptr, w.shadowPass, w.layout,
                                        {0, sizeof(shipwreck::WreckVertex), VK_VERTEX_INPUT_RATE_VERTEX},
                                        hullAttrs, Depth::Shadow);
        w.sharkShadow = graphicsPipeline("shipwreck_shark.vert", nullptr, w.shadowPass, w.layout,
                                         {0, sizeof(voyage::SkinVertex), VK_VERTEX_INPUT_RATE_VERTEX},
                                         skinAttrs, Depth::Shadow, false, false, -1, false, false, true);
        buildShipwreckMainPipelines(VK_SAMPLE_COUNT_1_BIT);

        // Temporal Anti-Aliasing resolve resources (Shipwreck only; works with MSAA Off/2x/4x).
        w.taaUbo = buffer(sizeof(TaaUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        std::memset(w.taaUbo.mapped, 0, sizeof(TaaUniforms));
        VkDescriptorPoolSize taaSizes[] = {
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 12},
        };
        VkDescriptorPoolCreateInfo tpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        tpci.maxSets = 6;
        tpci.poolSizeCount = uint32_t(std::size(taaSizes));
        tpci.pPoolSizes = taaSizes;
        check(vkCreateDescriptorPool(device, &tpci, nullptr, &w.taaPool), "create shipwreck taa descriptor pool");
        VkDescriptorSetLayoutBinding taaBindings[] = {
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        };
        VkDescriptorSetLayoutCreateInfo tlci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        tlci.bindingCount = uint32_t(std::size(taaBindings));
        tlci.pBindings = taaBindings;
        check(vkCreateDescriptorSetLayout(device, &tlci, nullptr, &w.taaBindings), "create shipwreck taa bindings");
        w.taaLayout = pipelineLayout(w.taaBindings);
        auto allocTaaSet = [&](VkDescriptorSetLayout layout) {
            VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            ai.descriptorPool = w.taaPool;
            ai.descriptorSetCount = 1;
            ai.pSetLayouts = &layout;
            VkDescriptorSet s{};
            check(vkAllocateDescriptorSets(device, &ai, &s), "allocate shipwreck taa descriptor set");
            return s;
        };
        for (int i = 0; i < 2; ++i) {
            w.taaSet[size_t(i)] = allocTaaSet(w.taaBindings);
            w.taaSceneSet[size_t(i)] = allocTaaSet(sampleLayout);
            w.taaComposeSet[size_t(i)] = allocTaaSet(composeLayout);
        }
        for (int fast = 0; fast < 2; ++fast) {
            w.taaPipe[size_t(fast * 3 + 0)] = graphicsPipeline(
                "fullscreen.vert", "shipwreck_taa.frag", hdrPass, w.taaLayout, {}, {}, Depth::None, false,
                false, 0, fast != 0);
            w.taaPipe[size_t(fast * 3 + 1)] = graphicsPipeline(
                "fullscreen.vert", "shipwreck_taa_msaa.frag", hdrPass, w.taaLayout, {}, {}, Depth::None,
                false, false, 2, fast != 0);
            w.taaPipe[size_t(fast * 3 + 2)] = graphicsPipeline(
                "fullscreen.vert", "shipwreck_taa_msaa.frag", hdrPass, w.taaLayout, {}, {}, Depth::None,
                false, false, 4, fast != 0);
        }

        initSchoolIndices();
    }

    void drawShipwreck(const shipwreck::World &world, int quality, Color waterTint, int msaaRequested) {
        DebugScope scope(this, cmd, "Shipwreck");
        auto &w = wreck;
        VkSampleCountFlagBits targetSamples = resolveMsaaSamples(msaaRequested);
        if (targetSamples != w.msaaSamples) {
            vkDeviceWaitIdle(device);
            buildShipwreckMainPipelines(targetSamples);
        }
        bool rebindTaa = false;
        if (!w.depth.handle) {
            wreckFramebuffer(w.depth, &w.colorMsaa, scene.view, sceneW, sceneH, w.msaaSamples);
            rebindTaa = true;
        }
        if (!w.taaHistory[0].handle) {
            constexpr auto taaUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
            for (int i = 0; i < 2; ++i) {
                w.taaHistory[size_t(i)] = image(sceneW, sceneH, VK_FORMAT_R16G16B16A16_SFLOAT, taaUsage);
                w.taaHistory[size_t(i)].fb = framebuffer(w.taaHistory[size_t(i)].view, hdrPass, sceneW, sceneH);
                barrier(w.taaHistory[size_t(i)].handle, VK_IMAGE_LAYOUT_UNDEFINED,
                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, VK_ACCESS_SHADER_READ_BIT,
                        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
            }
            rebindTaa = true;
        }
        if (rebindTaa) {
            bindShipwreckTaaDescriptors();
            w.taaValid = false;
            w.taaLastCut = false;
        }
        const auto &view = world.camera;
        auto projUnjit = view.proj;
        if (sceneW >= sceneH)
            projUnjit.at(0, 0) *= float(sceneH) / sceneW;
        else
            projUnjit.at(1, 1) *= float(sceneW) / sceneH;
        voyage::M4 vpUnjit = projUnjit * view.view;

        auto halton = [](uint32_t i, uint32_t base) {
            float f = 1.f, r = 0.f;
            while (i > 0) {
                f /= float(base);
                r += f * float(i % base);
                i /= base;
            }
            return r;
        };
        bool cameraJump = w.taaValid && length(view.eye - w.taaPrevEye) > 2.5f;
        bool resetTaa = !w.taaValid || (view.cutThisFrame && !w.taaLastCut) || cameraJump;
        w.taaLastCut = view.cutThisFrame;
        float jitterPxX = 0.f, jitterPxY = 0.f;
        if (!resetTaa) {
            uint32_t sampleIdx = (w.taaFrame % 16u) + 1u;
            jitterPxX = halton(sampleIdx, 2u) - 0.5f;
            jitterPxY = halton(sampleIdx, 3u) - 0.5f;
        }
        float jitterUvX = jitterPxX / float(sceneW);
        float jitterUvY = jitterPxY / float(sceneH);
        auto projection = projUnjit;
        projection.at(0, 2) -= 2.f * jitterUvX;
        projection.at(1, 2) -= 2.f * jitterUvY;

        uint32_t sharkCount = uint32_t(std::min<size_t>(world.sharks.size(), shipwreck::kMaxSharks));
        WreckUniforms frame{};
        frame.viewProj = projection * view.view;
        int taaWriteIdx = resetTaa ? 0 : (1 - w.taaIndex);
        TaaUniforms taaData{};
        frame.invViewProj = frame.viewProj.inverse();
        frame.invScene = {1.f / float(sceneW), 1.f / float(sceneH), 0.f, 0.f};
        taaData.reproj = (resetTaa ? vpUnjit : w.taaPrevUnjitteredVP) * frame.invViewProj;
        taaData.jitterAndTexel = {jitterUvX, jitterUvY, 1.f / float(sceneW), 1.f / float(sceneH)};
        taaData.params = {resetTaa ? 1.f : 0.08f, float(sceneW), float(sceneH), 0.f};
        std::memcpy(w.taaUbo.mapped, &taaData, sizeof(taaData));
        frame.eye = {view.eye.x, view.eye.y, view.eye.z, world.time};
        float focalPixels = 0.5f * sceneH * std::abs(projection.at(1, 1));
        frame.params = {1.12f, float(quality), focalPixels, float(sharkCount)};
        frame.waterTint = {waterTint.r, waterTint.g, waterTint.b, 1.f};
        frame.sharkMask.fill(0u);

        const int fast = quality <= 1 ? 1 : 0;
        // Partition sharks so those casting shadows into the 64x40m sun map come first
        // (avoiding skinning off-map sharks in the shadow pass) and mark their 1m tiles.
        // On Low/Medium, only the hero patrol sharks near the wreck cast shadows.
        const V3 sunDir = norm(V3{0.50f, 0.86f, -0.34f});
        const float srX = sunDir.x / sunDir.y, srZ = sunDir.z / sunDir.y;
        const float padX = std::sqrt(1.f + srX * srX);
        const float padZ = std::sqrt(1.f + srZ * srZ);
        const float filtU = 3.0f / float(WreckGpu::sharkShadowWidth);
        const float filtV = 3.0f / float(WreckGpu::sharkShadowHeight);
        std::array<uint32_t, shipwreck::kMaxSharks> shadowOrder{};
        uint32_t shadowSharkCount = 0;
        uint32_t offMapTail = sharkCount;
        int sharkTileMinX = WreckGpu::shadowTilesX, sharkTileMaxX = -1;
        int sharkTileMinY = WreckGpu::shadowTilesY, sharkTileMaxY = -1;
        for (uint32_t i = 0; i < sharkCount; ++i) {
            const auto &sh = world.sharks[i];
            if (fast && sh.distant) {
                shadowOrder[--offMapTail] = i;
                continue;
            }
            float cx = (sh.position.x - sh.position.y * srX) / 64.f + 0.5f;
            float cz = (sh.position.z - sh.position.y * srZ) / 40.f + 0.5f;
            float R = w.sharkBoundRadius * sh.length;
            float ru = R * padX / 64.f + filtU;
            float rv = R * padZ / 40.f + filtV;
            float u0 = cx - ru, u1 = cx + ru;
            float v0 = cz - rv, v1 = cz + rv;
            if (u1 >= 0.f && u0 <= 1.f && v1 >= 0.f && v0 <= 1.f) {
                shadowOrder[shadowSharkCount++] = i;
                int tx0 = std::clamp(int(std::floor(u0 * float(WreckGpu::shadowTilesX))), 0, WreckGpu::shadowTilesX - 1);
                int tx1 = std::clamp(int(std::floor(u1 * float(WreckGpu::shadowTilesX))), 0, WreckGpu::shadowTilesX - 1);
                int ty0 = std::clamp(int(std::floor(v0 * float(WreckGpu::shadowTilesY))), 0, WreckGpu::shadowTilesY - 1);
                int ty1 = std::clamp(int(std::floor(v1 * float(WreckGpu::shadowTilesY))), 0, WreckGpu::shadowTilesY - 1);
                sharkTileMinX = std::min(sharkTileMinX, tx0);
                sharkTileMaxX = std::max(sharkTileMaxX, tx1);
                sharkTileMinY = std::min(sharkTileMinY, ty0);
                sharkTileMaxY = std::max(sharkTileMaxY, ty1);
                for (int ty = ty0; ty <= ty1; ++ty)
                    for (int tx = tx0; tx <= tx1; ++tx) {
                        int bit = ty * WreckGpu::shadowTilesX + tx;
                        frame.sharkMask[size_t(bit >> 5)] |= (1u << (bit & 31));
                    }
            } else {
                shadowOrder[--offMapTail] = i;
            }
        }
        std::memcpy(w.uniforms.mapped, &frame, sizeof(frame));

        // Keep shadow casters in the prefix. Place visible casters at its end
        // and visible non-casters immediately after them for the colour draws.
        uint32_t firstVisible = 0, firstSmall = sharkCount, endVisible = sharkCount;
        if (fast) {
            float sx = std::abs(projection.at(0, 0)), sy = std::abs(projection.at(1, 1));
            float sideX = std::sqrt(1.f + sx * sx), sideY = std::sqrt(1.f + sy * sy);
            auto visible = [&](uint32_t i) {
                const auto &sh = world.sharks[i];
                V3 p = view.view.point(sh.position);
                // Allow an extra pixel at the edge for temporal jitter.
                float r = w.sharkBoundRadius * sh.length + std::abs(p.z) / focalPixels;
                return p.z < r && std::abs(p.x) * sx + p.z <= r * sideX &&
                       std::abs(p.y) * sy + p.z <= r * sideY;
            };
            auto begin = shadowOrder.begin(), split = begin + shadowSharkCount;
            firstVisible = uint32_t(std::partition(begin, split, [&](uint32_t i) { return !visible(i); }) - begin);
            endVisible = uint32_t(std::partition(split, begin + sharkCount, visible) - begin);
            // Only the smaller distant silhouettes reuse the clustered shadow mesh.
            // A zoomed-in distant shark still gets its full textured mesh.
            firstSmall = uint32_t(std::partition(split, begin + endVisible, [&](uint32_t i) {
                const auto &sh = world.sharks[i];
                return !sh.distant || focalPixels * sh.length > -view.view.point(sh.position).z * 95.f;
            }) - begin);
        }
        auto *gpuSharks = static_cast<SharkGpu *>(w.sharkSsbo.mapped);
        for (uint32_t slot = 0; slot < endVisible; ++slot) {
            const auto &sh = world.sharks[shadowOrder[slot]];
            gpuSharks[slot].model = voyage::M4::trs(sh.position, sh.orientation(), sh.length);
            gpuSharks[slot].meta = {sh.tint, sh.distant ? 1.f : 0.f, sh.length, sh.speed};
            auto pose = shipwreck::sharkPose(sh, w.sharkPivots);
            for (int j = 0; j < shipwreck::SharkJointCount; ++j)
                gpuSharks[slot].joints[size_t(j)] = pose[size_t(j)];
            gpuSharks[slot].joints[11] = voyage::M4{};
        }

        world.buildFishInstances(w.fishScratch);
        uint32_t fishCount = uint32_t(std::min<size_t>(w.fishScratch.size(), shipwreck::kMaxFishCount));
        if (fishCount > 0)
            std::memcpy(w.fishInstances.mapped, w.fishScratch.data(),
                        fishCount * sizeof(shipwreck::FishInstance));

        beginTiming(TP_Voyage);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, w.layout, 0, 1, &w.set, 0, nullptr);
        auto bind = [&](VkPipeline p) { vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p); };
        VkDeviceSize zero = 0;

        auto drawHull = [&](VkPipeline pipeline, uint32_t count, uint32_t first = 0) {
            bind(pipeline);
            vkCmdBindVertexBuffers(cmd, 0, 1, &w.hullVertices.handle, &zero);
            vkCmdBindIndexBuffer(cmd, w.hullIndices.handle, 0, VK_INDEX_TYPE_UINT32);
            vkCmdDrawIndexed(cmd, count, 1, first, 0, 0);
        };
        auto drawSharks = [&](VkPipeline pipeline, uint32_t count, bool coarse = false,
                              uint32_t first = 0) {
            if (!count)
                return;
            bind(pipeline);
            vkCmdBindVertexBuffers(cmd, 0, 1, &w.sharkVertices.handle, &zero);
            vkCmdBindIndexBuffer(cmd, coarse ? w.sharkShadowIndices.handle : w.sharkIndices.handle, 0,
                                 VK_INDEX_TYPE_UINT32);
            vkCmdDrawIndexed(cmd, coarse ? w.sharkShadowIndexCount : w.sharkIndexCount, count, 0, 0, first);
        };
        // The sun and wreck are fixed. Keep their depth map, coarse tile minimum, and baked
        // seabed hull shadow across camera moves, updating only the moving shark layer.
        if (!w.hullShadowReady) {
            beginPass(w.shadowPass, w.hullDepth.fb, w.shadowWidth, w.shadowHeight);
            drawHull(w.hullShadow, w.hullIndexCount + w.riggingIndexCount);
            vkCmdEndRenderPass(cmd);

            beginPass(w.hullMinPass, w.hullMinDepth.fb, w.shadowTilesX, w.shadowTilesY);
            bind(w.hullMinPipe);
            vkCmdDraw(cmd, 3, 1, 0, 0);
            vkCmdEndRenderPass(cmd);
            barrier(w.hullMinDepth.handle, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);

            beginPass(w.sandShadowPass, w.sandHullVis.fb, w.shadowWidth, w.shadowHeight);
            drawHull(w.sandShadowPipe, w.sandIndexCount, w.hullIndexCount + w.riggingIndexCount);
            vkCmdEndRenderPass(cmd);
            barrier(w.sandHullVis.handle, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
            w.hullShadowReady = true;
        }
        if (shadowSharkCount > 0 || !w.sharkShadowInit) {
            VkRect2D sharkArea{{0, 0}, {uint32_t(w.sharkShadowWidth), uint32_t(w.sharkShadowHeight)}};
            if (w.sharkShadowInit && sharkTileMaxX >= sharkTileMinX && sharkTileMaxY >= sharkTileMinY) {
                constexpr int tilePx = WreckGpu::sharkShadowWidth / WreckGpu::shadowTilesX; // 16
                int x0 = std::max(0, (sharkTileMinX * tilePx - 8) & ~7);
                int y0 = std::max(0, (sharkTileMinY * tilePx - 8) & ~7);
                int x1 = std::min(w.sharkShadowWidth, ((sharkTileMaxX + 1) * tilePx + 15) & ~7);
                int y1 = std::min(w.sharkShadowHeight, ((sharkTileMaxY + 1) * tilePx + 15) & ~7);
                sharkArea = {{x0, y0}, {uint32_t(x1 - x0), uint32_t(y1 - y0)}};
            }
            beginPass(w.shadowPass, w.sharkDepth.fb, w.sharkShadowWidth, w.sharkShadowHeight, 1, &sharkArea);
            drawSharks(w.sharkShadow, shadowSharkCount, true);
            vkCmdEndRenderPass(cmd);
            w.sharkShadowInit = true;
        }

        if (fast) {
            beginPass(w.causticPass, w.causticMap.fb, WreckGpu::causticSize, WreckGpu::causticSize);
            bind(w.causticPipe);
            vkCmdDraw(cmd, 3, 1, 0, 0);
            vkCmdEndRenderPass(cmd);
            barrier(w.causticMap.handle, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        }

        beginPass(w.pass, w.depth.fb, sceneW, sceneH, 2);
        // Depth prepass eliminates all self-overdraw across decks, cargo holds, and superstructure.
        drawHull(w.hullPrepass, w.hullIndexCount);
        if (w.hullScanCount) drawHull(w.hull[fast], w.hullScanCount, 0);
        if (w.hullSeamCount) drawHull(w.hullSeam[fast], w.hullSeamCount, w.hullSeamFirst);
        if (w.hullSteelCount) drawHull(w.hullSteel[fast], w.hullSteelCount, w.hullSteelFirst);
        if (w.hullStoneCount) drawHull(w.hullStone[fast], w.hullStoneCount, w.hullStoneFirst);
        drawSharks(w.shark[fast], firstSmall - firstVisible, false, firstVisible);
        drawSharks(w.shark[fast], endVisible - firstSmall, true, firstSmall);
        drawHull(w.seabed[fast], w.sandIndexCount, w.hullIndexCount + w.riggingIndexCount);

        if (fishCount > 0) {
            bind(w.fish);
            vkCmdBindVertexBuffers(cmd, 0, 1, &w.fishInstances.handle, &zero);
            vkCmdBindIndexBuffer(cmd, schoolIndices.handle, 0, VK_INDEX_TYPE_UINT16);
            vkCmdDrawIndexed(cmd, uint32_t(schoolIndices.size / sizeof(uint16_t)), fishCount, 0, 0, 0);
        }

        bind(w.backdrop[fast]);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        drawHull(w.rigging[fast], w.riggingIndexCount, w.hullIndexCount);
        bind(w.snow);
        uint32_t particleCount = quality == 0 ? 900u : (quality == 1 ? 1400u : 1800u);
        vkCmdDraw(cmd, 6, 300u + particleCount, 0, 0); // Near-bed silt, snow and bubbles.
        vkCmdEndRenderPass(cmd);

        {
            DebugScope taaScope(this, cmd, "ShipwreckTAA", 0.40f, 0.78f, 0.72f);
            beginPass(hdrPass, w.taaHistory[size_t(taaWriteIdx)].fb, sceneW, sceneH);
            int msaaIdx = w.msaaSamples == VK_SAMPLE_COUNT_4_BIT ? 2
                        : w.msaaSamples == VK_SAMPLE_COUNT_2_BIT ? 1
                                                                 : 0;
            VkPipeline taaPipe = w.taaPipe[size_t(fast * 3 + msaaIdx)];
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, taaPipe);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, w.taaLayout, 0, 1,
                                    &w.taaSet[size_t(taaWriteIdx)], 0, nullptr);
            vkCmdDraw(cmd, 3, 1, 0, 0);
            vkCmdEndRenderPass(cmd);
        }
        w.taaPrevUnjitteredVP = vpUnjit;
        w.taaPrevEye = view.eye;
        w.taaIndex = taaWriteIdx;
        w.taaValid = true;
        w.taaFrame = resetTaa ? 1u : (w.taaFrame + 1u);
        endTiming(TP_Voyage);
    }

    void createBonePipeline() {
        std::array<VkAttachmentDescription, 4> targets{};
        for (auto &a : targets) {
            a.format = VK_FORMAT_R16G16B16A16_SFLOAT;
            a.samples = VK_SAMPLE_COUNT_1_BIT;
            a.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            a.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            a.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        }
        targets[3].format = VK_FORMAT_D32_SFLOAT;
        targets[3].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        targets[3].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkAttachmentReference colors[] = {{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
                                          {1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
                                          {2, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}};
        VkAttachmentReference depth{3, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 3;
        sub.pColorAttachments = colors;
        sub.pDepthStencilAttachment = &depth;
        // Both passes share the depth and material attachments. Order their
        // clears after earlier writes and publish the result to world.frag.
        constexpr VkPipelineStageFlags stages = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                                VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                                VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        constexpr VkAccessFlags writes =
            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        VkSubpassDependency deps[] = {{VK_SUBPASS_EXTERNAL, 0, stages | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                       stages, writes | VK_ACCESS_SHADER_READ_BIT, writes, 0},
                                      {0, VK_SUBPASS_EXTERNAL, stages, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                       writes, VK_ACCESS_SHADER_READ_BIT, 0}};
        VkRenderPassCreateInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        pass.attachmentCount = targets.size();
        pass.pAttachments = targets.data();
        pass.subpassCount = 1;
        pass.pSubpasses = &sub;
        pass.dependencyCount = 2;
        pass.pDependencies = deps;
        check(vkCreateRenderPass(device, &pass, nullptr, &boneBakePass), "create bone bake pass");
        nameObject(VK_OBJECT_TYPE_RENDER_PASS, boneBakePass, "BoneBakePass");
        VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                                  sizeof(BonePush)};
        VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layout.pushConstantRangeCount = 1;
        layout.pPushConstantRanges = &range;
        check(vkCreatePipelineLayout(device, &layout, nullptr, &boneLayout), "create bone layout");
    }
    void compileBonePipeline() {
        if (!boneBakePass)
            createBonePipeline();
        if (!bonePipeline)
            bonePipeline =
                pipeline("bone_bake.vert", "bone_bake.frag", boneBakePass, boneLayout, true, false, true);
    }
    void bakeBones(const Push &data) {
        const auto &bundle = WhaleMeshBundle::get();
        if (bundle.vertices.empty())
            return;
        if (!bonePipeline)
            compileBonePipeline();
        if (!boneDepth.handle) {
            boneDepth =
                image(sceneW, sceneH, VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
            for (int i = 0; i < 2; ++i) {
                VkImageView views[] = {i ? rockGeo.view : rockBg.view, rockNorm.view, rockMat.view,
                                       boneDepth.view};
                VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
                info.renderPass = boneBakePass;
                info.attachmentCount = 4;
                info.pAttachments = views;
                info.width = sceneW;
                info.height = sceneH;
                info.layers = 1;
                check(vkCreateFramebuffer(device, &info, nullptr, &boneFrames[i]), "create bone framebuffer");
            }
        }
        VkDeviceSize indexOffset = bundle.vertices.size() * sizeof(BoneVertex);
        if (!boneBuffer.handle) {
            VkDeviceSize size = indexOffset + bundle.indices.size() * sizeof(uint16_t);
            boneBuffer = buffer(size,
                                VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
                                    VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                                false);
            boneStaging = buffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
            std::memcpy(boneStaging.mapped, bundle.vertices.data(), indexOffset);
            std::memcpy(static_cast<char *>(boneStaging.mapped) + indexOffset, bundle.indices.data(),
                        size - indexOffset);
            VkBufferCopy copy{0, 0, size};
            vkCmdCopyBuffer(cmd, boneStaging.handle, boneBuffer.handle, 1, &copy);
            VkMemoryBarrier ready{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            ready.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            ready.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0,
                                 1, &ready, 0, nullptr, 0, nullptr);
        }
        VkDeviceSize zero = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &boneBuffer.handle, &zero);
        vkCmdBindIndexBuffer(cmd, boneBuffer.handle, indexOffset, VK_INDEX_TYPE_UINT16);
        auto bones = whaleLayout(data.settings[3]);
        for (int layer = 0; layer < 2; ++layer) {
            beginPass(boneBakePass, boneFrames[layer], sceneW, sceneH, 4);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, bonePipeline);
            for (const auto &instance : bones) {
                auto &piece = bundle.pieces[instance.piece];
                BonePush p{data.camera,
                           {data.settings[3] * .5f, whaleEyeY, whaleEyeZ, layer ? whaleBed : -whaleBed},
                           instance.rows};
                vkCmdPushConstants(cmd, boneLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                   0, sizeof(p), &p);
                vkCmdDrawIndexed(cmd, piece.indexCount, 1, piece.firstIndex, int32_t(piece.firstVertex), 0);
            }
            vkCmdEndRenderPass(cmd);
        }
    }
    void initializeRockBake() {
        if (!computeSupported)
            return;
        std::array<VkDescriptorSetLayoutBinding, 4> bindings{};
        for (uint32_t i = 0; i < 4; i++)
            bindings[i] = {i, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dl.bindingCount = uint32_t(bindings.size());
        dl.pBindings = bindings.data();
        check(vkCreateDescriptorSetLayout(device, &dl, nullptr, &rockBakeLayout), "create rock bake layout");
        VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 4};
        VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dp.maxSets = 1;
        dp.poolSizeCount = 1;
        dp.pPoolSizes = &poolSize;
        check(vkCreateDescriptorPool(device, &dp, nullptr, &rockBakePool), "create rock bake pool");
        VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        da.descriptorPool = rockBakePool;
        da.descriptorSetCount = 1;
        da.pSetLayouts = &rockBakeLayout;
        check(vkAllocateDescriptorSets(device, &da, &rockBakeSet), "allocate rock bake set");
        VkPushConstantRange pr{VK_SHADER_STAGE_COMPUTE_BIT, 0, 48};
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pl.setLayoutCount = 1;
        pl.pSetLayouts = &rockBakeLayout;
        pl.pushConstantRangeCount = 1;
        pl.pPushConstantRanges = &pr;
        check(vkCreatePipelineLayout(device, &pl, nullptr, &rockBakePipelineLayout),
              "create rock bake pipeline layout");
        bindRockDescriptors();
    }
    bool hasRockBake() const {
        return computeSupported && rockBakePipelineLayout != VK_NULL_HANDLE;
    }
    VkPipeline rockBakePipelineFor(int biome) {
        if (!hasRockBake() || biome < 2 || biome > 4)
            return VK_NULL_HANDLE;
        auto &slot = rockBakePipelines[size_t(biome - 2)];
        if (slot)
            return slot;
        VkShaderModule mod = shader("rock_bake.comp");
        int32_t biomeSpec = int32_t(biome);
        VkSpecializationMapEntry entry{0, 0, sizeof(biomeSpec)};
        VkSpecializationInfo spec{1, &entry, sizeof(biomeSpec), &biomeSpec};
        VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        cp.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
                    VK_SHADER_STAGE_COMPUTE_BIT, mod, "main", &spec};
        cp.layout = rockBakePipelineLayout;
        VkResult res = vkCreateComputePipelines(device, pipelineCache, 1, &cp, nullptr, &slot);
        vkDestroyShaderModule(device, mod, nullptr);
        check(res, "create rock bake compute pipeline");
        std::string name = "RockBake[b" + std::to_string(biome) + "]";
        nameObject(VK_OBJECT_TYPE_PIPELINE, slot, name.c_str());
        pipelineCacheDirty = true;
        return slot;
    }
    VkPipeline backgroundPipelineFor(int biome) {
        int b = std::clamp(biome, 0, biomeCount - 1);
        auto &slot = backgroundPipelines[size_t(b)];
        if (!slot)
            slot = pipeline("fullscreen.vert", "background.frag", hdrPass, worldPipelineLayout, false, false,
                            false, b, false);
        return slot;
    }
    VkPipeline worldPipelineFor(int biome) {
        int b = std::clamp(biome, 0, biomeCount - 1);
        auto &slot = worldPipelines[size_t(b)];
        if (!slot)
            slot = pipeline("world.vert", "world.frag", hdrPass, worldPipelineLayout, true, true, false, b,
                            hasRockBake());
        return slot;
    }
    void updateRockCache(const RenderSettings &settings, const Push &data, int qual) {
        if (boneStaging.handle)
            destroy(boneStaging);
        if (settings.biome != 6 && boneDepth.handle) {
            destroyBoneTargets();
            rockCacheKey.valid = false;
        }
        if (settings.biome != 6 && ((settings.biome < 2 || settings.biome > 4) || !hasRockBake()))
            return;
        RockCacheKey next{settings.biome, qual,        sceneW,        sceneH,        data.camera[0],
                          data.camera[1], data.camera[2], data.camera[3], data.biome[1], data.biome[2],
                          data.biome[3],  settings.camera.extent.x, true};
        auto nearEq = [](float a, float b) { return std::abs(a - b) < 1e-3f; };
        bool same = rockCacheKey.valid && rockCacheKey.biome == next.biome &&
                    rockCacheKey.quality == next.quality && rockCacheKey.w == next.w &&
                    rockCacheKey.h == next.h && nearEq(rockCacheKey.camX, next.camX) &&
                    nearEq(rockCacheKey.camY, next.camY) && nearEq(rockCacheKey.camW, next.camW) &&
                    nearEq(rockCacheKey.camH, next.camH) && nearEq(rockCacheKey.p0, next.p0) &&
                    nearEq(rockCacheKey.p1, next.p1) && nearEq(rockCacheKey.p2, next.p2) &&
                    nearEq(rockCacheKey.extentX, next.extentX);
        if (same)
            return;
        if (settings.biome == 6) {
            DebugScope scope(this, cmd, "BoneBake", 0.85f, 0.82f, 0.72f);
            beginTiming(TP_Bake);
            bakeBones(data);
            endTiming(TP_Bake);
            rockCacheKey = next;
            return;
        }
        {
            DebugScope scope(this, cmd, "RockBake", 0.58f, 0.48f, 0.38f);
            beginTiming(TP_Bake);
            for (VkImage img : {rockGeo.handle, rockNorm.handle, rockMat.handle, rockBg.handle})
                barrier(img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                        VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
            struct BakePush {
                std::array<float, 4> dims, camera, biome;
            } bp{{float(sceneW), float(sceneH), settings.camera.extent.x, float(qual)}, data.camera, data.biome};
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, rockBakePipelineFor(settings.biome));
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, rockBakePipelineLayout, 0, 1,
                                    &rockBakeSet, 0, nullptr);
            vkCmdPushConstants(cmd, rockBakePipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(bp), &bp);
            vkCmdDispatch(cmd, (sceneW + 15) / 16, (sceneH + 15) / 16, 1);
            for (VkImage img : {rockGeo.handle, rockNorm.handle, rockMat.handle, rockBg.handle})
                barrier(img, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
            endTiming(TP_Bake);
        }
        rockCacheKey = next;
    }
    void drawLoading(const Mesh &uiMesh) {
        if (!surface)
            return;
        check(vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX), "wait for loading frame");
        if (dirty) {
            int w = 0, h = 0;
            drawableSize(w, h);
            if (w <= 0 || h <= 0)
                return;
            check(vkQueueWaitIdle(queue), "wait to resize loading frame");
            destroyOutput();
            createOutput();
            dirty = false;
            return;
        }
        uint32_t index = 0;
        VkResult r = vkAcquireNextImageKHR(device, swapchain, 50000000ULL, available, VK_NULL_HANDLE, &index);
        if (r == VK_TIMEOUT || r == VK_NOT_READY)
            return;
        if (r == VK_ERROR_OUT_OF_DATE_KHR) {
            dirty = true;
            return;
        }
        if (r == VK_SUBOPTIMAL_KHR)
            dirty = true;
        else
            check(r, "acquire loading swapchain image");
        upload(uiVertices, uiMesh.vertices);
        beginCommand();
        beginPass(outputPass, swapFrames[index], width, height);
        if (!uiMesh.vertices.empty()) {
            Push data{};
            data.screen = {float(width), float(height), 0.f, 0.f};
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, uiPipeline);
            push(samplePipelineLayout, data);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, samplePipelineLayout, 0, 1, &fontSet,
                                    0, nullptr);
            VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &uiVertices.handle, &offset);
            vkCmdDraw(cmd, uint32_t(uiMesh.vertices.size()), 1, 0, 0);
        }
        vkCmdEndRenderPass(cmd);
        check(vkEndCommandBuffer(cmd), "end loading frame");
        check(vkResetFences(device, 1, &fence), "reset loading frame fence");
        VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmd;
        si.waitSemaphoreCount = 1;
        si.pWaitSemaphores = &available;
        si.pWaitDstStageMask = &waitStage;
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &finished[index];
        check(vkQueueSubmit(queue, 1, &si, fence), "submit loading frame");
        VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        pi.waitSemaphoreCount = 1;
        pi.pWaitSemaphores = &finished[index];
        pi.swapchainCount = 1;
        pi.pSwapchains = &swapchain;
        pi.pImageIndices = &index;
        r = vkQueuePresentKHR(queue, &pi);
        if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR)
            dirty = true;
        else
            check(r, "present loading frame");
    }
    bool initialize(SDL_Window *win, int w, int h, const Atlas &atlas, bool validation,
                    WaylandDesktop *desktop = nullptr, X11Embedded *embedded = nullptr,
                    LoadingFrameFn onLoading = {}) {
        window = win;
        waylandDesktop = desktop;
        x11Embedded = embedded;
        headless = !win && !desktop && !embedded;
        width = w;
        height = h;
        createInstance(validation);
        selectDevice();
        VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pi.queueFamilyIndex = family;
        check(vkCreateCommandPool(device, &pi, nullptr, &pool), "create command pool");
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = pool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        check(vkAllocateCommandBuffers(device, &ai, &cmd), "allocate command buffer");
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        check(vkCreateFence(device, &fi, nullptr, &fence), "create frame fence");
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        check(vkCreateSemaphore(device, &si, nullptr, &available), "create acquisition semaphore");
        VkSamplerCreateInfo sc{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sc.magFilter = VK_FILTER_LINEAR;
        sc.minFilter = VK_FILTER_LINEAR;
        sc.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sc.addressModeU = sc.addressModeV = sc.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sc.maxLod = 0;
        check(vkCreateSampler(device, &sc, nullptr, &sampler), "create sampler");
        sc.addressModeU = sc.addressModeV = sc.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        check(vkCreateSampler(device, &sc, nullptr, &noiseSampler), "create noise sampler");
        sampleLayout = descriptorLayout(1);
        composeLayout = descriptorLayout(2);
        {
            std::array<VkDescriptorSetLayoutBinding, 9> wb = {
                VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                             VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
                {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
                {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
                {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
                {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
                {5, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
                {6, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
                {7, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
                {8, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
            VkDescriptorSetLayoutCreateInfo wci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
            wci.bindingCount = uint32_t(wb.size());
            wci.pBindings = wb.data();
            check(vkCreateDescriptorSetLayout(device, &wci, nullptr, &worldLayout), "create world layout");
        }
        samplePipelineLayout = pipelineLayout(sampleLayout);
        composePipelineLayout = pipelineLayout(composeLayout);
        worldPipelineLayout = pipelineLayout(worldLayout);
        bioLightsUbo = buffer(sizeof(BioLightUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        std::memset(bioLightsUbo.mapped, 0, sizeof(BioLightUniforms));
        std::array<VkDescriptorPoolSize, 3> ps = {
            VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 32},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 4},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2}};
        VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dp.maxSets = 8;
        dp.poolSizeCount = uint32_t(ps.size());
        dp.pPoolSizes = ps.data();
        check(vkCreateDescriptorPool(device, &dp, nullptr, &descriptors), "create descriptor pool");
        sceneSet = descriptorSet(sampleLayout);
        blurSet = descriptorSet(sampleLayout);
        fontSet = descriptorSet(sampleLayout);
        worldSetA = descriptorSet(worldLayout);
        worldSetB = descriptorSet(worldLayout);
        composeSet = descriptorSet(composeLayout);
        hdrPass = renderPass(VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        nameObject(VK_OBJECT_TYPE_RENDER_PASS, hdrPass, "HDRPass");
        createOutput();
        nameObject(VK_OBJECT_TYPE_RENDER_PASS, outputPass, "OutputPass");
        if (timestampsSupported) {
            VkQueryPoolCreateInfo ti{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            ti.queryType = VK_QUERY_TYPE_TIMESTAMP;
            ti.queryCount = TP_Count * 2;
            check(vkCreateQueryPool(device, &ti, nullptr, &timingPool), "create GPU timing pool");
            if (computeSupported) {
                ti.queryCount = 2;
                check(vkCreateQueryPool(device, &ti, nullptr, &fieldTimingPool),
                      "create field GPU timing pool");
            }
        }
        // Upload the font atlas and compile the tiny UI pipeline first so we can show
        // shader compilation progress immediately on first launch.
        font = image(atlas.width, atlas.height, VK_FORMAT_R8_UNORM,
                     VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        auto staging = buffer(atlas.pixels.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        std::memcpy(staging.mapped, atlas.pixels.data(), atlas.pixels.size());
        beginCommand();
        barrier(font.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {uint32_t(atlas.width), uint32_t(atlas.height), 1};
        vkCmdCopyBufferToImage(cmd, staging.handle, font.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                               &copy);
        barrier(font.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        submitImmediate();
        destroy(staging);
        bindImage(fontSet, 0, font.view);
        loadPipelineCache();
        uiPipeline = pipeline("ui.vert", "ui.frag", outputPass, samplePipelineLayout, true, true);
        // Set up all descriptor sets, buffers, and layouts on the main thread before compiling pipelines.
        createBonePipeline();
        initializeFieldCompute();
        initializePlumeCompute();
        initializeSedimentCompute();
        initializeRockBake();

        struct CompileStep {
            const char *label;
            std::function<void()> run;
        };
        std::vector<CompileStep> steps = {
            {"Compiling lighting shaders",
             [&] {
                 blurPipeline =
                     pipeline("fullscreen.vert", "blur.frag", hdrPass, samplePipelineLayout, false, false);
             }},
            {"Compiling skeleton shader", [&] { compileBonePipeline(); }}};
        if (computeSupported) {
            steps.push_back({"Compiling fluid shaders", [&] {
                                 compileFieldPipeline();
                                 compilePlumePipeline();
                                 compileSedimentPipeline();
                             }});
        }

        if (window && onLoading && !headless) {
            using Clock = std::chrono::steady_clock;
            auto start = Clock::now();
            std::atomic<int> completed{0};
            std::atomic<bool> done{false};
            std::atomic<bool> cancelled{false};
            std::mutex stageMutex;
            std::string currentStage = steps.front().label;
            std::exception_ptr workerError;
            std::thread worker([&] {
                try {
                    for (const auto &step : steps) {
                        if (cancelled.load(std::memory_order_relaxed))
                            break;
                        {
                            std::lock_guard lock(stageMutex);
                            currentStage = step.label;
                        }
                        step.run();
                        completed.fetch_add(1, std::memory_order_relaxed);
                    }
                } catch (...) {
                    workerError = std::current_exception();
                }
                done.store(true, std::memory_order_release);
            });
            bool printedNotice = false;
            while (!done.load(std::memory_order_acquire)) {
                SDL_Event e;
                while (SDL_PollEvent(&e)) {
                    if (e.type == SDL_QUIT)
                        cancelled.store(true, std::memory_order_relaxed);
                    else if (e.type == SDL_WINDOWEVENT &&
                             (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
                              e.window.event == SDL_WINDOWEVENT_RESIZED))
                        dirty = true;
                }
                float elapsed = std::chrono::duration<float>(Clock::now() - start).count();
                if (!hadPipelineCache || elapsed >= .15f) {
                    if (!printedNotice) {
                        std::cout << "Compiling Vulkan shaders (one-time GPU setup)...\n" << std::flush;
                        printedNotice = true;
                    }
                    std::string stageCopy;
                    {
                        std::lock_guard lock(stageMutex);
                        stageCopy = currentStage;
                    }
                    const Mesh &mesh = onLoading(
                        {completed.load(std::memory_order_relaxed), int(steps.size()), elapsed, stageCopy},
                        width, height);
                    drawLoading(mesh);
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
            }
            worker.join();
            check(vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX), "finish loading frames");
            if (workerError)
                std::rethrow_exception(workerError);
            if (cancelled.load(std::memory_order_relaxed))
                return false;
            if (printedNotice) {
                float elapsed = std::chrono::duration<float>(Clock::now() - start).count();
                std::cout << "Shader compilation complete (" << std::fixed << std::setprecision(1) << elapsed
                          << "s).\n";
            }
            savePipelineCache();
            return true;
        }

        if (!headless && !hadPipelineCache)
            std::cout << "Compiling Vulkan shaders (one-time GPU setup)...\n" << std::flush;
        for (const auto &step : steps)
            step.run();
        savePipelineCache();
        return true;
    }
    void reserveVertices(Buffer &b, size_t size) {
        if (b.size < size) {
            destroy(b);
            b = buffer(std::max(size * 2, size_t(1024 * 1024)), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        }
    }
    template <class T> void upload(Buffer &b, const std::vector<T> &vertices) {
        size_t size = vertices.size() * sizeof(T);
        if (!size)
            return;
        reserveVertices(b, size);
        std::memcpy(b.mapped, vertices.data(), size);
    }
    void initSchoolIndices() {
        if (schoolIndices.handle)
            return;
        // Eight intervals along the spine, eight around the body. Fins are
        // double-sided and precede the opaque body in the index stream.
        std::vector<uint16_t> indices;
        for (uint16_t i = 72; i < 84; i += 3) {
            indices.insert(indices.end(),
                           {i, uint16_t(i + 1), uint16_t(i + 2), i, uint16_t(i + 2), uint16_t(i + 1)});
        }
        for (uint16_t i = 0; i < 64; ++i) {
            uint16_t j = (i % 8 == 7) ? i - 7 : i + 1;
            indices.insert(indices.end(), {i, j, uint16_t(i + 8)});
            // The final station in sardine_shape.glsl has zero radius. Keep
            // each tip normal, but skip the triangle with two coincident tips.
            if (i < 56)
                indices.insert(indices.end(), {uint16_t(i + 8), j, uint16_t(j + 8)});
        }
        schoolIndices = buffer(indices.size() * sizeof(uint16_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        std::memcpy(schoolIndices.mapped, indices.data(), schoolIndices.size);
    }
    void drawSchool(Mesh::Draw draw, const Push &data, bool regular) {
        auto &fishPipeline = regular ? shoalPipeline : schoolPipeline;
        if (!fishPipeline) {
            fishPipeline = pipeline(regular ? "shoal.vert" : "sardine.vert",
                                    regular ? "shoal.frag" : "sardine.frag", hdrPass, worldPipelineLayout,
                                    true, true, false, -1, false, true);
            initSchoolIndices();
        }
        VkDeviceSize zero = 0;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, fishPipeline);
        push(worldPipelineLayout, data);
        vkCmdBindVertexBuffers(cmd, 0, 1, &schoolInstances.handle, &zero);
        vkCmdBindIndexBuffer(cmd, schoolIndices.handle, 0, VK_INDEX_TYPE_UINT16);
        vkCmdDrawIndexed(cmd, uint32_t(schoolIndices.size / sizeof(uint16_t)), draw.count,
                         0, 0, draw.first);
    }
    void updateStaticGeometry(const Mesh &world) {
        // The frame fence has retired the last draw and any previous transfer.
        const auto &data = world.staticVertices;
        if (!data || data->empty()) {
            if (staticVertices.handle) {
                destroy(staticStaging);
                destroy(staticVertices);
            }
            uploadedStatic.reset();
            return;
        }
        if (uploadedStatic.lock() == data) {
            if (staticStaging.handle)
                destroy(staticStaging);
            return;
        }
        const VkDeviceSize bytes = data->size() * sizeof(Vertex);
        // Write once directly into shared memory on integrated GPUs. On discrete
        // GPUs copy into local VRAM in this frame without a queue idle wait.
        bool discrete = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
        if (staticVertices.size < bytes) {
            destroy(staticVertices);
            staticVertices = buffer(bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                   !discrete);
        }
        if (discrete) {
            if (staticStaging.size < bytes) {
                destroy(staticStaging);
                staticStaging = buffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
            }
            std::memcpy(staticStaging.mapped, data->data(), bytes);
            VkBufferCopy copy{0, 0, bytes};
            vkCmdCopyBuffer(cmd, staticStaging.handle, staticVertices.handle, 1, &copy);
            VkMemoryBarrier ready{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            ready.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            ready.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
                                 0, 1, &ready, 0, nullptr, 0, nullptr);
        } else {
            std::memcpy(staticVertices.mapped, data->data(), bytes);
        }
        uploadedStatic = data;
    }
    void beginPass(VkRenderPass pass, VkFramebuffer fb, int w, int h, uint32_t clearCount = 1,
                   const VkRect2D *renderArea = nullptr) {
        VkClearValue clear[4]{};
        if (clearCount > 1 || pass == wreck.shadowPass)
            clear[clearCount - 1].depthStencil.depth = 1.f;
        VkRect2D area = renderArea ? *renderArea : VkRect2D{{0, 0}, {uint32_t(w), uint32_t(h)}};
        VkRenderPassBeginInfo bi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        bi.renderPass = pass;
        bi.framebuffer = fb;
        bi.renderArea = area;
        bi.clearValueCount = clearCount;
        bi.pClearValues = clear;
        vkCmdBeginRenderPass(cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);
        VkViewport viewport{0, 0, float(w), float(h), 0, 1};
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &area);
    }
    void push(VkPipelineLayout layout, const Push &data) {
        vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                           sizeof(data), &data);
    }
    void fullscreen(VkPipeline pipeline, VkPipelineLayout layout, VkDescriptorSet set, const Push &data) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        push(layout, data);
        if (set)
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
        vkCmdDraw(cmd, 3, 1, 0, 0);
    }
    bool draw(const Mesh &world, const Mesh &ui, const RenderSettings &settings) {
        check(vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX), "wait for frame");
        if (timingPool && timingAvailable) {
            GpuPassTimings next{};
            next.fieldMs = lastFieldMs;
            lastFieldMs = 0.0;
            auto readPass = [&](TimingPass pass, double &out) {
                if ((timingWrittenMask & (1u << uint32_t(pass))) == 0)
                    return;
                std::array<uint64_t, 2> ticks{};
                if (vkGetQueryPoolResults(device, timingPool, uint32_t(pass) * 2, 2, sizeof(ticks),
                                          ticks.data(), sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
                    out = timestampDeltaMs(ticks[0], ticks[1]);
            };
            readPass(TP_Frame, next.totalMs);
            readPass(TP_Bake, next.bakeMs);
            readPass(TP_Plume, next.plumeMs);
            readPass(TP_Sediment, next.sedimentMs);
            readPass(TP_Background, next.backgroundMs);
            readPass(TP_World, next.worldMs);
            readPass(TP_Voyage, next.voyageMs);
            readPass(TP_Blur, next.blurMs);
            readPass(TP_Composite, next.compositeMs);
            readPass(TP_UI, next.uiMs);
            passTimings = next;
            gpuMs = next.totalMs;
        }
        if (dirty && surface) {
            int w, h;
            drawableSize(w, h);
            if (w <= 0 || h <= 0)
                return false;
            check(vkDeviceWaitIdle(device), "wait to resize");
            destroyOutput();
            createOutput();
            dirty = false;
            return false;
        }
        if (settings.biome == openVoyage && !sea.pass)
            initVoyage();
        if (settings.biome == shipwreckBiome && !wreck.pass)
            initShipwreck();
        float desiredScale = clamp(settings.renderScale, .5f, 1.f);
        int desiredSceneW = std::clamp(int(std::lround(width * desiredScale)), std::min(320, width), width);
        int desiredSceneH = std::clamp(int(std::lround(height * desiredScale)), std::min(180, height), height);
        if (desiredSceneW != sceneW || desiredSceneH != sceneH) {
            currentRenderScale = desiredScale;
            destroyBoneTargets();
            destroy(sea.colorMsaa);
            destroy(sea.depth);
            destroy(wreck.colorMsaa);
            destroy(wreck.depth);
            destroyShipwreckTaaTargets();
            destroy(scene);
            destroy(bloomA);
            destroy(bloomB);
            destroy(rockGeo);
            destroy(rockNorm);
            destroy(rockMat);
            destroy(rockBg);
            createSceneTargets(desiredSceneW, desiredSceneH);
        }
        uint32_t index = 0;
        if (surface) {
            // Keep native desktop/embedded events and Ctrl+C responsive when an output stops presenting.
            uint64_t timeout = (waylandDesktop || x11Embedded) ? 100000000ULL : UINT64_MAX;
            VkResult r = vkAcquireNextImageKHR(device, swapchain, timeout, available, VK_NULL_HANDLE, &index);
            if (r == VK_TIMEOUT || r == VK_NOT_READY)
                return false;
            if (r == VK_ERROR_OUT_OF_DATE_KHR) {
                dirty = true;
                return false;
            }
            if (r == VK_SUBOPTIMAL_KHR)
                dirty = true;
            else
                check(r, "acquire swapchain image");
        }
        if ((settings.geometryChanged || !vertices.handle) && world.dynamicCount()) {
            reserveVertices(vertices, world.dynamicCount() * sizeof(Vertex));
            world.copyDynamicVertices(static_cast<Vertex *>(vertices.mapped));
        }
        if (settings.geometryChanged || !schoolInstances.handle) {
            if (!world.shoal.empty())
                upload(schoolInstances, world.shoal);
            else if (!world.school.empty())
                upload(schoolInstances, world.school);
        }
        upload(uiVertices, ui.vertices);
        Push data;
        data.screen = {float(width), float(height), settings.time, settings.bloom};
        const auto &water = paletteAt(settings.palette).water;
        data.settings = {water.r, water.g, water.b, settings.camera.extent.x};
        data.biome = settings.biome == 0
                         ? std::array<float, 4>{0.f, deepEyeY, deepEyeZ, deepBed}
                     : settings.biome == 2
                         ? std::array<float, 4>{2.f, settings.massifX, settings.massifHeight, settings.massifSeed}
                     : settings.biome == 6
                         ? std::array<float, 4>{6.f, whaleEyeY, whaleEyeZ, whaleBed}
                     : (settings.biome == 3 || settings.biome == 4)
                         ? std::array<float, 4>{float(settings.biome), settings.massifSeed, 0.f, 0.f}
                         : std::array<float, 4>{float(settings.biome), settings.polynyaX[0], settings.polynyaX[1],
                                                settings.polynyaX[2]};
        auto &cam = settings.camera;
        data.camera = {cam.centre.x, cam.centre.y, width / cam.scale(), height / cam.scale()};
        if (settings.biome != 2)
            lastPlumeBiome = settings.biome;
        if (settings.biome != 6)
            lastSedimentBiome = settings.biome;
        if (settings.biome != shipwreckBiome) {
            wreck.taaValid = false;
            wreck.taaLastCut = false;
        }
        beginCommand();
        if (timingPool) {
            vkCmdResetQueryPool(cmd, timingPool, 0, TP_Count * 2);
            timingWrittenMask = 0;
            beginTiming(TP_Frame, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT);
        }
        int qual = std::clamp(settings.quality, 0, 2);
        if (settings.biome == openVoyage) {
            if (!settings.journey)
                throw std::runtime_error("Missing Open Voyage frame");
            drawVoyage(*settings.journey, qual, settings.msaa);
        } else if (settings.biome == shipwreckBiome) {
            if (!settings.wreck)
                throw std::runtime_error("Missing Shipwreck frame");
            drawShipwreck(*settings.wreck, qual, water, settings.msaa);
        } else {
            {
                BioLightUniforms bl{};
                int maxLights = (settings.biome == 0 || settings.biome == 6) ? 16 : qual == 0 ? 6 : qual == 1 ? 10 : 16;
                int n = std::clamp(settings.bioLightCount, 0, maxLights);
                bl.meta = {float(n), float(qual), settings.lowSmokeLighting ? 1.f : 0.f,
                           settings.biome == 6 ? float(!WhaleMeshBundle::get().vertices.empty())
                                               : float(hasRockBake())};
                for (int i = 0; i < n; i++) {
                    const auto &L = settings.bioLights[size_t(i)];
                    bl.posRad[size_t(i)] = {L.x, L.y, L.radius, L.intensity};
                    bl.colInt[size_t(i)] = {L.r, L.g, L.b, L.z};
                }
                std::memcpy(bioLightsUbo.mapped, &bl, sizeof(bl));
            }
            updateStaticGeometry(world);
            updateRockCache(settings, data, qual);
            stepPlume(settings);
            stepSediment(settings);
            {
                DebugScope hdrScope(this, cmd, "HDRPass", 0.20f, 0.55f, 0.90f);
                const bool cacheWater = settings.biome == 1 || settings.biome == 7;
                if (cacheWater) {
                    // Vault and Mangrove have no rock bake. Reuse the full-size normal target (binding 4)
                    // for this frame's water and light shafts/rays, and rebake if we return to rocks.
                    rockCacheKey.valid = false;
                    if (!rockNorm.fb)
                        rockNorm.fb = framebuffer(rockNorm.view, hdrPass, sceneW, sceneH);
                    if (!vaultCopyPipeline)
                        vaultCopyPipeline = pipeline("fullscreen.vert", "vault_copy.frag", hdrPass,
                                                     worldPipelineLayout, false, false);
                }
                beginPass(hdrPass, cacheWater ? rockNorm.fb : scene.fb, sceneW, sceneH);
                int fieldIndex = settings.biome == 6 ? sedimentIndex : plumeIndex;
                VkDescriptorSet worldSet = fieldIndex == 0 ? worldSetA : worldSetB;
                Push background = data;
                if (settings.biome == 3 || settings.biome == 4)
                    background.biome[3] = float(hasRockBake() && world.vertexCount());
                {
                    DebugScope bgScope(this, cmd, "Background", 0.15f, 0.45f, 0.80f);
                    beginTiming(TP_Background);
                    fullscreen(backgroundPipelineFor(settings.biome), worldPipelineLayout, worldSet, background);
                    if (cacheWater) {
                        vkCmdEndRenderPass(cmd);
                        beginPass(hdrPass, scene.fb, sceneW, sceneH);
                        fullscreen(vaultCopyPipeline, worldPipelineLayout, worldSet, background);
                    }
                    endTiming(TP_Background);
                }
                if (world.vertexCount() || !world.school.empty() || !world.shoal.empty()) {
                    DebugScope worldScope(this, cmd, settings.biome == 6 ? "World[Whale]" : "World", 0.22f, 0.72f,
                                          0.88f);
                    beginTiming(TP_World);
                    bool worldBound = false;
                    VkDeviceSize offset = 0;
                    world.forEachDraw([&](Mesh::Draw draw) {
                        if (draw.school) {
                            drawSchool(draw, data, !world.shoal.empty());
                            worldBound = false;
                            return;
                        }
                        if (!worldBound) {
                            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, worldPipelineFor(settings.biome));
                            push(worldPipelineLayout, data);
                            worldBound = true;
                        }
                        auto &source = draw.cached ? staticVertices : vertices;
                        vkCmdBindVertexBuffers(cmd, 0, 1, &source.handle, &offset);
                        // Single-instance draws carry the biome layer in firstInstance.
                        vkCmdDraw(cmd, draw.count, 1, draw.first, draw.layerPercent);
                    });
                    endTiming(TP_World);
                }
                vkCmdEndRenderPass(cmd);
            }
        }
        const bool useWreckTaa = settings.biome == shipwreckBiome && wreck.taaHistory[0].handle;
        if (settings.bloom > .001f || !bloomReady) {
            DebugScope bloomScope(this, cmd, "BloomBlur", 0.92f, 0.78f, 0.30f);
            beginTiming(TP_Blur);
            data.settings = {2.5f, 0, 0, 0};
            {
                DebugScope blurHScope(this, cmd, "BlurH", 0.95f, 0.82f, 0.35f);
                beginPass(hdrPass, bloomA.fb, bloomW, bloomH);
                fullscreen(blurPipeline, samplePipelineLayout,
                           useWreckTaa ? wreck.taaSceneSet[size_t(wreck.taaIndex)] : sceneSet, data);
                vkCmdEndRenderPass(cmd);
            }
            data.settings = {0, 2.5f, 0, 0};
            {
                DebugScope blurVScope(this, cmd, "BlurV", 0.95f, 0.70f, 0.25f);
                beginPass(hdrPass, bloomB.fb, bloomW, bloomH);
                fullscreen(blurPipeline, samplePipelineLayout, blurSet, data);
                vkCmdEndRenderPass(cmd);
            }
            endTiming(TP_Blur);
            bloomReady = true;
        }
        {
            DebugScope outScope(this, cmd, "OutputPass", 0.55f, 0.38f, 0.85f);
            beginPass(outputPass, surface ? swapFrames[index] : output.fb, width, height);
            {
                DebugScope compScope(this, cmd, "Composite", 0.65f, 0.45f, 0.90f);
                beginTiming(TP_Composite);
                if (settings.biome == openVoyage) {
                    data.settings = {water.r, water.g, water.b, 0};
                    data.camera = {sea.wake[0], sea.wake[1], sea.wake[2], sea.wake[3]};
                    data.biome[3] = sea.wake[4];
                } else if (settings.biome == shipwreckBiome) {
                    data.settings = {water.r, water.g, water.b, 0};
                    data.biome[3] = 0.f;
                }
                int compBiome = std::clamp(settings.biome, 0, biomeCount - 1);
                if (!composePipelines[size_t(compBiome)])
                    composePipelines[size_t(compBiome)] =
                        pipeline("fullscreen.vert", "composite.frag", outputPass, composePipelineLayout,
                                 false, false, false, compBiome);
                fullscreen(composePipelines[size_t(compBiome)], composePipelineLayout,
                           useWreckTaa ? wreck.taaComposeSet[size_t(wreck.taaIndex)] : composeSet, data);
                endTiming(TP_Composite);
            }
            if (!ui.vertices.empty()) {
                DebugScope uiScope(this, cmd, "UI", 0.80f, 0.80f, 0.80f);
                beginTiming(TP_UI);
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, uiPipeline);
                push(samplePipelineLayout, data);
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, samplePipelineLayout, 0, 1,
                                        &fontSet, 0, nullptr);
                VkDeviceSize offset = 0;
                vkCmdBindVertexBuffers(cmd, 0, 1, &uiVertices.handle, &offset);
                vkCmdDraw(cmd, uint32_t(ui.vertices.size()), 1, 0, 0);
                endTiming(TP_UI);
            }
            vkCmdEndRenderPass(cmd);
        }
        endTiming(TP_Frame, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
        timingAvailable = true;
        check(vkEndCommandBuffer(cmd), "end frame");
        check(vkResetFences(device, 1, &fence), "reset frame fence");
        VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmd;
        if (surface) {
            si.waitSemaphoreCount = 1;
            si.pWaitSemaphores = &available;
            si.pWaitDstStageMask = &waitStage;
            si.signalSemaphoreCount = 1;
            si.pSignalSemaphores = &finished[index];
        }
        check(vkQueueSubmit(queue, 1, &si, fence), "submit frame");
        if (surface) {
            VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
            pi.waitSemaphoreCount = 1;
            pi.pWaitSemaphores = &finished[index];
            pi.swapchainCount = 1;
            pi.pSwapchains = &swapchain;
            pi.pImageIndices = &index;
            VkResult r = vkQueuePresentKHR(queue, &pi);
            if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR)
                dirty = true;
            else
                check(r, "present frame");
        }
        return true;
    }
    void capture(const std::string &path) {
        if (!headless)
            throw std::runtime_error("Use --render FILE.ppm for Vulkan captures");
        check(vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX), "wait for capture");
        auto staging = buffer(VkDeviceSize(width) * height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        beginCommand();
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {uint32_t(width), uint32_t(height), 1};
        vkCmdCopyImageToBuffer(cmd, output.handle, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, staging.handle, 1,
                               &copy);
        VkBufferMemoryBarrier b{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
        b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        b.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.buffer = staging.handle;
        b.size = VK_WHOLE_SIZE;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, nullptr,
                             1, &b, 0, nullptr);
        submitImmediate();
        std::ofstream file(path, std::ios::binary);
        if (!file) {
            destroy(staging);
            throw std::runtime_error("Cannot write " + path);
        }
        file << "P6\n" << width << ' ' << height << "\n255\n";
        auto *bytes = static_cast<char *>(staging.mapped);
        for (int i = 0; i < width * height; i++)
            file.write(bytes + i * 4, 3);
        destroy(staging);
        if (!file)
            throw std::runtime_error("Capture write failed");
    }
    ~Impl() {
        if (device) {
            vkDeviceWaitIdle(device);
            if (timingPool)
                vkDestroyQueryPool(device, timingPool, nullptr);
            if (fieldTimingPool)
                vkDestroyQueryPool(device, fieldTimingPool, nullptr);
            if (fieldFence)
                vkDestroyFence(device, fieldFence, nullptr);
            if (fieldPipeline)
                vkDestroyPipeline(device, fieldPipeline, nullptr);
            if (fieldPipelineLayout)
                vkDestroyPipelineLayout(device, fieldPipelineLayout, nullptr);
            if (plumePipeline)
                vkDestroyPipeline(device, plumePipeline, nullptr);
            if (plumePipelineLayout)
                vkDestroyPipelineLayout(device, plumePipelineLayout, nullptr);
            if (plumePool)
                vkDestroyDescriptorPool(device, plumePool, nullptr);
            if (plumeLayout)
                vkDestroyDescriptorSetLayout(device, plumeLayout, nullptr);
            if (sedimentPipeline)
                vkDestroyPipeline(device, sedimentPipeline, nullptr);
            if (sedimentPipelineLayout)
                vkDestroyPipelineLayout(device, sedimentPipelineLayout, nullptr);
            if (sedimentPool)
                vkDestroyDescriptorPool(device, sedimentPool, nullptr);
            if (sedimentLayout)
                vkDestroyDescriptorSetLayout(device, sedimentLayout, nullptr);
            destroy(boneBuffer);
            destroy(boneStaging);
            destroyBoneTargets();
            if (bonePipeline)
                vkDestroyPipeline(device, bonePipeline, nullptr);
            if (boneLayout)
                vkDestroyPipelineLayout(device, boneLayout, nullptr);
            if (boneBakePass)
                vkDestroyRenderPass(device, boneBakePass, nullptr);
            for (auto p : rockBakePipelines)
                if (p)
                    vkDestroyPipeline(device, p, nullptr);
            if (rockBakePipelineLayout)
                vkDestroyPipelineLayout(device, rockBakePipelineLayout, nullptr);
            if (rockBakePool)
                vkDestroyDescriptorPool(device, rockBakePool, nullptr);
            if (rockBakeLayout)
                vkDestroyDescriptorSetLayout(device, rockBakeLayout, nullptr);
            destroy(bioLightsUbo);
            destroy(plumeUbo);
            destroy(sedimentUbo);
            destroy(gradients);
            destroy(smokeNoise);
            if (noiseSampler)
                vkDestroySampler(device, noiseSampler, nullptr);
            destroy(plumeA);
            destroy(plumeB);
            destroy(sedimentA);
            destroy(sedimentB);
            destroy(sedimentTmp);
            if (fieldPool)
                vkDestroyDescriptorPool(device, fieldPool, nullptr);
            if (fieldLayout)
                vkDestroyDescriptorSetLayout(device, fieldLayout, nullptr);
            destroy(fieldInput);
            destroy(fieldOutput);
            destroy(fieldSource);
            destroy(schoolInstances);
            destroy(schoolIndices);
            destroy(vertices);
            destroy(staticVertices);
            destroy(staticStaging);
            destroy(uiVertices);
            destroyOutput();
            destroy(font);
            destroy(sea.vertices);
            destroy(sea.indices);
            destroy(sea.grid);
            destroy(sea.rocks);
            destroy(sea.bedChunks);
            destroy(sea.coralDenseMap);
            destroy(sea.coralVerts);
            if (sea.coralBakePool)
                vkDestroyDescriptorPool(device, sea.coralBakePool, nullptr);
            destroy(sharedNoise3D);
            destroy(sea.reliefDepth);
            destroy(sea.relief);
            destroy(sea.reefLightTex);
            destroy(sea.causticMap);
            destroy(sea.uniforms);
            destroy(sea.albedo);
            destroy(sea.material);
            destroy(sea.surface);
            destroy(sea.colorMsaa);
            destroy(sea.depth);
            if (sea.sampler)
                vkDestroySampler(device, sea.sampler, nullptr);
            if (sea.pass)
                vkDestroyRenderPass(device, sea.pass, nullptr);
            if (sea.reliefPass)
                vkDestroyRenderPass(device, sea.reliefPass, nullptr);
            if (sea.reefLightPass)
                vkDestroyRenderPass(device, sea.reefLightPass, nullptr);
            if (sea.causticPass)
                vkDestroyRenderPass(device, sea.causticPass, nullptr);
            destroy(wreck.hullVertices);
            destroy(wreck.hullIndices);
            destroy(wreck.sharkVertices);
            destroy(wreck.sharkIndices);
            destroy(wreck.sharkShadowIndices);
            destroy(wreck.uniforms);
            destroy(wreck.sharkSsbo);
            destroy(wreck.fishInstances);
            destroy(wreck.wreckAlbedo);
            destroy(wreck.wreckMaterial);
            destroy(wreck.sharkAlbedo);
            destroy(wreck.sharkMaterial);
            destroy(wreck.surface);
            destroy(wreck.hullDepth);
            destroy(wreck.sharkDepth);
            destroy(wreck.hullMinDepth);
            destroy(wreck.sandHullVis);
            destroy(wreck.causticMap);
            if (wreck.shadowSampler)
                vkDestroySampler(device, wreck.shadowSampler, nullptr);
            if (wreck.shadowPass)
                vkDestroyRenderPass(device, wreck.shadowPass, nullptr);
            if (wreck.hullMinPass)
                vkDestroyRenderPass(device, wreck.hullMinPass, nullptr);
            if (wreck.sandShadowPass)
                vkDestroyRenderPass(device, wreck.sandShadowPass, nullptr);
            if (wreck.causticPass)
                vkDestroyRenderPass(device, wreck.causticPass, nullptr);
            destroy(wreck.colorMsaa);
            destroy(wreck.depth);
            destroy(wreck.taaHistory[0]);
            destroy(wreck.taaHistory[1]);
            destroy(wreck.taaUbo);
            if (wreck.sampler)
                vkDestroySampler(device, wreck.sampler, nullptr);
            if (wreck.pass)
                vkDestroyRenderPass(device, wreck.pass, nullptr);
            if (wreck.pool)
                vkDestroyDescriptorPool(device, wreck.pool, nullptr);
            if (wreck.taaPool)
                vkDestroyDescriptorPool(device, wreck.taaPool, nullptr);
            if (pipelineCache) {
                savePipelineCache();
                vkDestroyPipelineCache(device, pipelineCache, nullptr);
            }
            for (auto p : backgroundPipelines)
                if (p)
                    vkDestroyPipeline(device, p, nullptr);
            for (auto p : worldPipelines)
                if (p)
                    vkDestroyPipeline(device, p, nullptr);
            for (auto p : composePipelines)
                if (p)
                    vkDestroyPipeline(device, p, nullptr);
            for (auto p : {vaultCopyPipeline, blurPipeline, uiPipeline, schoolPipeline,
                           shoalPipeline, sea.creature[0], sea.creature[1], sea.backdrop,
                           sea.seabed[0], sea.seabed[1], sea.coralPrepass, sea.coral[0], sea.coral[1],
                           sea.reliefPipeline, sea.reefLightPipe, sea.coralBakePipe, sea.causticPipe,
                           sea.snow, sea.fish, wreck.backdrop[0], wreck.backdrop[1], wreck.hullPrepass,
                           wreck.hull[0], wreck.hull[1], wreck.hullSeam[0], wreck.hullSeam[1],
                           wreck.hullSteel[0], wreck.hullSteel[1], wreck.hullStone[0], wreck.hullStone[1],
                           wreck.rigging[0], wreck.rigging[1], wreck.seabed[0], wreck.seabed[1],
                           wreck.shark[0], wreck.shark[1], wreck.fish, wreck.snow,
                           wreck.hullShadow, wreck.sharkShadow, wreck.hullMinPipe, wreck.sandShadowPipe,
                           wreck.causticPipe, wreck.taaPipe[0], wreck.taaPipe[1], wreck.taaPipe[2],
                           wreck.taaPipe[3], wreck.taaPipe[4], wreck.taaPipe[5]})
                if (p)
                    vkDestroyPipeline(device, p, nullptr);
            for (auto l : {samplePipelineLayout, composePipelineLayout, worldPipelineLayout, sea.layout,
                           sea.coralBakePipeLayout, wreck.layout, wreck.taaLayout})
                if (l)
                    vkDestroyPipelineLayout(device, l, nullptr);
            if (descriptors)
                vkDestroyDescriptorPool(device, descriptors, nullptr);
            for (auto l : {sampleLayout, composeLayout, worldLayout, sea.bindings, sea.coralBakeLayout,
                           wreck.bindings, wreck.taaBindings})
                if (l)
                    vkDestroyDescriptorSetLayout(device, l, nullptr);
            if (sampler)
                vkDestroySampler(device, sampler, nullptr);
            if (hdrPass)
                vkDestroyRenderPass(device, hdrPass, nullptr);
            if (outputPass)
                vkDestroyRenderPass(device, outputPass, nullptr);
            if (available)
                vkDestroySemaphore(device, available, nullptr);
            if (fence)
                vkDestroyFence(device, fence, nullptr);
            if (pool)
                vkDestroyCommandPool(device, pool, nullptr);
            vkDestroyDevice(device, nullptr);
        }
        if (surface)
            vkDestroySurfaceKHR(instance, surface, nullptr);
        if (messenger) {
            auto fn = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
            if (fn)
                fn(instance, messenger, nullptr);
        }
        if (instance)
            vkDestroyInstance(instance, nullptr);
    }
};
Renderer::Renderer() : impl(std::make_unique<Impl>()) {}
Renderer::~Renderer() = default;
bool Renderer::init(SDL_Window *w, int width, int height, const Atlas &a, bool v, LoadingFrameFn onLoading) {
    return impl->initialize(w, width, height, a, v, nullptr, nullptr, std::move(onLoading));
}
void Renderer::init(WaylandDesktop &desktop, const Atlas &atlas, bool validation) {
    impl->initialize(nullptr, desktop.width(), desktop.height(), atlas, validation, &desktop, nullptr);
}
void Renderer::init(X11Embedded &embedded, const Atlas &atlas, bool validation) {
    impl->initialize(nullptr, embedded.width(), embedded.height(), atlas, validation, nullptr, &embedded);
}
bool Renderer::draw(const Mesh &world, const Mesh &ui, const RenderSettings &settings) {
    return impl->draw(world, ui, settings);
}
void Renderer::capture(const std::string &path) {
    impl->capture(path);
}
void Renderer::resize() {
    impl->dirty = true;
}
std::string Renderer::deviceName() const {
    return impl->properties.deviceName;
}
std::string Renderer::deviceTypeName() const {
    switch (impl->properties.deviceType) {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
        return "Discrete GPU";
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
        return "Integrated GPU";
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
        return "Virtual GPU";
    case VK_PHYSICAL_DEVICE_TYPE_CPU:
        return "Software GPU";
    default:
        return "Vulkan GPU";
    }
}
bool Renderer::isIntegratedGpu() const {
    return impl->properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
}
int Renderer::recommendedQuality() const {
    if (impl->properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
        return 2; // High
    if (impl->properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU)
        return (int64_t(impl->width) * impl->height > 2560LL * 1440LL) ? 0 : 1; // Low at 4K, Medium <= 1440p
    return 0; // Low for CPU/virtual devices
}
bool Renderer::computeField(Simulation &sim, float dt) {
    return impl->computeField(sim, dt);
}
bool Renderer::hasFieldCompute() const {
    return impl->fieldPipeline != VK_NULL_HANDLE;
}
bool Renderer::prefersCpuField() const {
    // On single-queue Intel graphics, reading the field back also waits
    // for the previous frame to finish rendering every third tick.
    return impl->properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU &&
           impl->properties.vendorID == 0x8086 && impl->queuesRequested == 1;
}
double Renderer::gpuMilliseconds() const {
    return impl->gpuMs;
}
GpuPassTimings Renderer::gpuPassTimings() const {
    return impl->passTimings;
}
uint32_t Renderer::validationErrors() const {
    return impl->errors;
}
} // namespace tank
