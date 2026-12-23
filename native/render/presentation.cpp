#include "../geometry/geometry.h"
#include "internal.h"
#include "../flat_viewport.h"
#include <limits>
#include <memory>

namespace {
bool isSRGB(VkFormat format) { return format == VK_FORMAT_R8G8B8A8_SRGB || format == VK_FORMAT_B8G8R8A8_SRGB; }
void transition(VkCommandBuffer cmd, VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout,
                VkAccessFlags srcAccess, VkAccessFlags dstAccess, VkPipelineStageFlags src,
                VkPipelineStageFlags dst) {
    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcAccessMask = srcAccess;
    barrier.dstAccessMask = dstAccess;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cmd, src, dst, 0, 0, nullptr, 0, nullptr, 1, &barrier);
}
} // namespace

bool PactPresenter::chooseQueue(VkPhysicalDevice candidate) {
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(candidate, &count, nullptr);
    std::vector<VkQueueFamilyProperties> properties(count);
    vkGetPhysicalDeviceQueueFamilyProperties(candidate, &count, properties.data());
    for (uint32_t i = 0; i < count; ++i) {
        VkBool32 present = VK_TRUE;
        if (surface)
            check(vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, surface, &present),
                  "queue presentation support");
        if (present && (properties[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) {
            family = i;
            physical = candidate;
            return true;
        }
    }
    return false;
}

void PactPresenter::init() {
#ifdef _WIN32
    check(volkInitialize(), "load vulkan-1.dll");
#endif
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "NEMESIS PACT";
    app.apiVersion = VK_API_VERSION_1_0;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    if (config.xr) {
        initXR();
        app.apiVersion = xrVkVersion();
        createInstance(ci);
    } else {
        require(config.window, "Flat Vulkan presentation requires a window");
        const char *extensions[]{VK_KHR_SURFACE_EXTENSION_NAME,
#ifdef _WIN32
                                 VK_KHR_WIN32_SURFACE_EXTENSION_NAME
#else
                                 VK_KHR_ANDROID_SURFACE_EXTENSION_NAME
#endif
        };
        ci.enabledExtensionCount = 2;
        ci.ppEnabledExtensionNames = extensions;
        check(vkCreateInstance(&ci, nullptr, &instance), "vkCreateInstance");
    }
#ifdef _WIN32
    volkLoadInstance(instance);
#endif
    if (config.xr) {
        selectXRDevice();
        require(chooseQueue(physical), "The XR device has no graphics queue");
    } else {
#ifdef _WIN32
        VkWin32SurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
        info.hinstance = static_cast<HINSTANCE>(config.instance);
        info.hwnd = static_cast<HWND>(config.window);
        check(vkCreateWin32SurfaceKHR(instance, &info, nullptr, &surface), "vkCreateWin32SurfaceKHR");
#else
        VkAndroidSurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
        info.window = static_cast<ANativeWindow *>(config.window);
        check(vkCreateAndroidSurfaceKHR(instance, &info, nullptr, &surface), "vkCreateAndroidSurfaceKHR");
#endif
        uint32_t count{};
        check(vkEnumeratePhysicalDevices(instance, &count, nullptr), "enumerate Vulkan devices");
        std::vector<VkPhysicalDevice> devices(count);
        check(vkEnumeratePhysicalDevices(instance, &count, devices.data()), "list Vulkan devices");
        for (auto candidate : devices)
            if (chooseQueue(candidate))
                break;
        require(physical != VK_NULL_HANDLE, "No present-capable Vulkan graphics queue");
    }
    const float priority = 1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex = family;
    qi.queueCount = 1;
    qi.pQueuePriorities = &priority;
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    di.queueCreateInfoCount = 1;
    di.pQueueCreateInfos = &qi;
    const char *swapExt = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    if (config.xr)
        bindDevice(di);
    else {
        di.enabledExtensionCount = 1;
        di.ppEnabledExtensionNames = &swapExt;
        check(vkCreateDevice(physical, &di, nullptr, &device), "vkCreateDevice");
    }
    vkGetDeviceQueue(device, family, 0, &queue);
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.queueFamilyIndex = family;
    pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    check(vkCreateCommandPool(device, &pi, nullptr, &pool), "create command pool");
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = pool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    check(vkAllocateCommandBuffers(device, &ai, &commands), "allocate command buffer");
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    check(vkCreateFence(device, &fi, nullptr, &finished), "create GPU fence");
    if (config.xr) {
        initSession();
    } else {
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        check(vkCreateSemaphore(device, &si, nullptr, &imageAvailable), "create acquire semaphore");
    }
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(physical, &props);
    log(std::string(config.xr ? "OpenXR Vulkan: " : "Vulkan: ") + props.deviceName);
}

uint32_t PactPresenter::memoryType(uint32_t bits, VkMemoryPropertyFlags flags) const {
    VkPhysicalDeviceMemoryProperties props{};
    vkGetPhysicalDeviceMemoryProperties(physical, &props);
    for (uint32_t i = 0; i < props.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (props.memoryTypes[i].propertyFlags & flags) == flags)
            return i;
    throw std::runtime_error("No compatible Vulkan memory type");
}

void PactPresenter::freeSource() {
    if (geometry)
        pact_geometry_release_target(geometry);
    if (source)
        vkDestroyImage(device, source, nullptr);
    if (sourceMemory)
        vkFreeMemory(device, sourceMemory, nullptr);
    source = VK_NULL_HANDLE;
    sourceMemory = VK_NULL_HANDLE;
    sourceSize = {};
    sourceLayout = {};
}

void PactPresenter::initSource(uint32_t width, uint32_t height) {
    if (width == sourceLayout.width && height == sourceLayout.height)
        return;
    require(width && height, "Empty drawing surface");
    const auto quality = pact_flat_quality(physical, width, height, extent.width, extent.height);
    if (sourceSize.width == quality.width && sourceSize.height == quality.height) {
        sourceLayout = {width, height};
        return;
    }
    freeSource();
    if (!geometry)
        geometry = pact_geometry_create(physical, device);
    require(geometry, "Could not create Vulkan geometry renderer");
    const VkFormat format = isSRGB(outputFormat) ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
    auto prepare = [&](uint32_t w, uint32_t h) {
        VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ii.imageType = VK_IMAGE_TYPE_2D;
        ii.format = format;
        ii.extent = {w, h, 1};
        ii.mipLevels = ii.arrayLayers = 1;
        ii.samples = VK_SAMPLE_COUNT_1_BIT;
        ii.tiling = VK_IMAGE_TILING_OPTIMAL;
        ii.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        VkImage image{};
        check(vkCreateImage(device, &ii, nullptr, &image), "create game texture");
        source = image;
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device, source, &requirements);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex = memoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        VkDeviceMemory memory{};
        check(vkAllocateMemory(device, &allocation, nullptr, &memory), "allocate game texture");
        sourceMemory = memory;
        check(vkBindImageMemory(device, source, sourceMemory, 0), "bind game texture");
        // Complete all 4x/2x/1x fallback attempts before recording commands.
        const PactColorTarget target{source, w, h};
        const auto samples = pact_geometry_prepare_targets(geometry, format, &target, 1, quality.multisample);
        require(samples != 0, "Could not allocate game render targets");
        sourceSize = {w, h};
        sourceLayout = {width, height};
        log("Flat Vulkan: " + std::to_string(w) + "x" + std::to_string(h) + ", " +
            std::to_string(samples) + "x MSAA");
    };
    try {
        prepare(quality.width, quality.height);
    } catch (const std::runtime_error &e) {
        freeSource();
        if (width == quality.width && height == quality.height)
            throw;
        log(std::string("Retrying at base resolution: ") + e.what());
        prepare(width, height);
    }
}

void PactPresenter::setupFlatChain(uint32_t w, uint32_t h) {
    VkSurfaceCapabilitiesKHR caps{};
    check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical, surface, &caps), "read surface capabilities");
    if (chain) {
        check(vkDeviceWaitIdle(device), "wait before resizing");
        vkDestroySwapchainKHR(device, chain, nullptr);
        chain = VK_NULL_HANDLE;
    }
    extent = caps.currentExtent;
    if (extent.width == UINT32_MAX) {
        extent = {std::clamp(w, caps.minImageExtent.width, caps.maxImageExtent.width),
                  std::clamp(h, caps.minImageExtent.height, caps.maxImageExtent.height)};
    }
    if (!extent.width || !extent.height)
        return;
    require(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT, "Surface cannot receive Vulkan blits");
    uint32_t count{};
    check(vkGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &count, nullptr), "count surface formats");
    std::vector<VkSurfaceFormatKHR> formats(count);
    check(vkGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &count, formats.data()),
          "read surface formats");
    VkSurfaceFormatKHR selected{};
    for (const auto &f : formats) {
        VkFormat format = f.format == VK_FORMAT_UNDEFINED ? VK_FORMAT_R8G8B8A8_UNORM : f.format;
        if (format != VK_FORMAT_R8G8B8A8_UNORM && format != VK_FORMAT_B8G8R8A8_UNORM && !isSRGB(format))
            continue;
        VkFormatProperties props{};
        vkGetPhysicalDeviceFormatProperties(physical, format, &props);
        if (f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR &&
            (props.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT)) {
            selected = {format, f.colorSpace};
            break;
        }
    }
    require(selected.format != VK_FORMAT_UNDEFINED, "No supported 8-bit sRGB window format");
    if (outputFormat != selected.format && source)
        freeSource();
    sourceLayout = {}; // Reevaluate the raster size when the window changes.
    outputFormat = selected.format;
    VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    ci.surface = surface;
    ci.minImageCount = caps.minImageCount + 1;
    if (caps.maxImageCount)
        ci.minImageCount = std::min(ci.minImageCount, caps.maxImageCount);
    ci.imageFormat = outputFormat;
    ci.imageColorSpace = selected.colorSpace;
    ci.imageExtent = extent;
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR)
                          ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                          : caps.currentTransform;
    for (auto mode : {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
                      VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR}) {
        if (caps.supportedCompositeAlpha & mode) {
            ci.compositeAlpha = mode;
            break;
        }
    }
    ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    ci.clipped = VK_TRUE;
    check(vkCreateSwapchainKHR(device, &ci, nullptr, &chain), "create window swapchain");
    check(vkGetSwapchainImagesKHR(device, chain, &count, nullptr), "count window images");
    images.resize(count);
    check(vkGetSwapchainImagesKHR(device, chain, &count, images.data()), "list window images");
}

void PactPresenter::draw(VkImage target, const FrameData &frame) {
    initSource(frame.width, frame.height);
    check(vkResetCommandBuffer(commands, 0), "reset command buffer");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(commands, &begin), "begin command buffer");
    const auto transfer = VK_PIPELINE_STAGE_TRANSFER_BIT;
    const auto color = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    transition(commands, source, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0,
               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, color);
    auto format = isSRGB(outputFormat) ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
    require(pact_geometry_draw(geometry, commands, source, format, sourceSize.width, sourceSize.height,
                               frame.vertices, frame.count),
            "Could not draw game geometry");
    transition(commands, source, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, color, transfer);
    transition(commands, target, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
               VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, transfer);
    const auto [x, y, w, h] = pact::fitViewport(int(extent.width), int(extent.height), int(frame.width),
                                                int(frame.height), config.safeInsets);
    if (w != int(extent.width) || h != int(extent.height)) {
        // Extend the same ink used by the Metal surface under camera cutouts
        // and gesture areas. Only the safe viewport accepts button presses.
        // vkCmdClearColorImage converts linear RGB on sRGB swapchains.
        const VkClearColorValue matte = isSRGB(outputFormat)
                                           ? VkClearColorValue{{.0022f, .008f, .014f, 1.f}}
                                           : VkClearColorValue{{7.f / 255, 22.f / 255, 31.f / 255, 1.f}};
        VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(commands, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &matte, 1, &range);
        transition(commands, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, transfer, transfer);
    }
    VkImageBlit blit{};
    blit.srcSubresource = blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.srcOffsets[1] = {int(sourceSize.width), int(sourceSize.height), 1};
    blit.dstOffsets[0] = {x, y, 0};
    blit.dstOffsets[1] = {x + w, y + h, 1};
    vkCmdBlitImage(commands, source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
    transition(commands, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
               VK_ACCESS_TRANSFER_WRITE_BIT, 0, transfer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    check(vkEndCommandBuffer(commands), "end command buffer");
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commands;
    // Queue the acquire wait on the GPU. The submit fence below also covers
    // consumption of this semaphore before we reuse it for the next image.
    const VkPipelineStageFlags acquireStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    submit.waitSemaphoreCount = 1;
    submit.pWaitSemaphores = &imageAvailable;
    submit.pWaitDstStageMask = &acquireStage;
    check(vkQueueSubmit(queue, 1, &submit, finished), "submit game frame");
}

namespace {
struct FlatSurface {
    using Frame = pact::FlatFrame;
    PactPresenter &p;
    uint32_t width, height;

    void rebuild() { p.setupFlatChain(width, height); }

    Frame::Acquire acquire(uint32_t &index, uint64_t timeout) {
        if (!p.chain)
            rebuild();
        if (!p.chain)
            return Frame::Acquire::Retry;
        const auto result = vkAcquireNextImageKHR(p.device, p.chain, timeout, p.imageAvailable,
                                                  VK_NULL_HANDLE, &index);
        if (result == VK_TIMEOUT || result == VK_NOT_READY)
            return Frame::Acquire::Retry;
        if (result == VK_ERROR_OUT_OF_DATE_KHR)
            return Frame::Acquire::OutOfDate;
        if (result == VK_SUBOPTIMAL_KHR)
            return Frame::Acquire::Suboptimal;
        check(result, "acquire window image");
        return Frame::Acquire::Ready;
    }

    void submit(uint32_t index, const FrameData &frame) { p.draw(p.images.at(index), frame); }

    bool drawComplete(uint64_t timeout) {
        const auto result = vkWaitForFences(p.device, 1, &p.finished, VK_TRUE, timeout);
        if (result == VK_TIMEOUT)
            return false;
        check(result, "wait for game frame");
        check(vkResetFences(p.device, 1, &p.finished), "reset game fence");
        return true;
    }

    Frame::Present present(uint32_t index) {
        VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        info.swapchainCount = 1;
        info.pSwapchains = &p.chain;
        info.pImageIndices = &index;
        const auto result = vkQueuePresentKHR(p.queue, &info);
        if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)
            return Frame::Present::Rebuild;
        check(result, "present game frame");
        return Frame::Present::Done;
    }
};
} // namespace

extern "C" PactFlatStatus pact_prepare_flat(PactPresenter *p, uint32_t width, uint32_t height) {
    if (!p || p->config.xr || !width || !height)
        return PACT_FLAT_FAILED;
    try {
        FlatSurface surface{*p, width, height};
        return p->pendingFrame.prepare(surface) ? PACT_FLAT_READY : PACT_FLAT_BUSY;
    } catch (const std::exception &e) {
        p->log(e.what());
        return PACT_FLAT_FAILED;
    }
}

bool PactPresenter::flatFrame(const FrameData &frame) {
    FlatSurface output{*this, frame.width, frame.height};
    if (pendingFrame.prepare(output))
        pendingFrame.submit(output, frame);
    return true;
}

PactPresenter::~PactPresenter() {
    if (device)
        vkDeviceWaitIdle(device);
    if (running)
        stopSession();
    if (geometry) {
        pact_geometry_destroy(geometry);
        geometry = nullptr;
    }
    for (auto &eye : eyes)
        if (eye.chain)
            xrDestroySwapchain(eye.chain);
    if (leftGripSpace)
        xrDestroySpace(leftGripSpace);
    for (auto space : rays)
        if (space)
            xrDestroySpace(space);
    gaze.release();

    if (view)
        xrDestroySpace(view);
    if (local)
        xrDestroySpace(local);
    if (session)
        xrDestroySession(session);
    if (actionSet)
        xrDestroyActionSet(actionSet);
    if (device) {
        freeSource();
        if (chain)
            vkDestroySwapchainKHR(device, chain, nullptr);
        if (imageAvailable)
            vkDestroySemaphore(device, imageAvailable, nullptr);
        if (finished)
            vkDestroyFence(device, finished, nullptr);
        if (pool)
            vkDestroyCommandPool(device, pool, nullptr);
        vkDestroyDevice(device, nullptr);
    }
    if (surface)
        vkDestroySurfaceKHR(instance, surface, nullptr);
    if (instance)
        vkDestroyInstance(instance, nullptr);
    if (xr)
        xrDestroyInstance(xr);
}

extern "C" PactPresenter *pact_create(const PactConfig *config) {
    if (!config)
        return nullptr;
    try {
        auto p = std::make_unique<PactPresenter>(*config);
        p->init();
        return p.release();
    } catch (const std::exception &e) {
        if (config->log)
            config->log(config->user, e.what());
        return nullptr;
    }
}
extern "C" bool pact_frame_vertices(PactPresenter *p, const PactVertex *vertices, uint32_t count,
                                    uint32_t width, uint32_t height) {
    if (!p || (!vertices && count) || !width || !height)
        return false;
    try {
        const FrameData frame{vertices, count, width, height};
        return p->config.xr ? p->xrFrame(frame) : p->flatFrame(frame);
    } catch (const std::exception &e) {
        p->log(e.what());
        return false;
    }
}
extern "C" void pact_set_safe_insets(PactPresenter *p, PactInsets insets) {
    if (p && !p->config.xr)
        p->config.safeInsets = insets;
}
extern "C" void pact_destroy(PactPresenter *p) { delete p; }
