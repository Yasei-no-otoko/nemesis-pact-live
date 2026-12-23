#pragma once

// The same vertex renderer and linear blit as PactPresenter::draw. The
// destination is a private device image, never an HWND or an XR swapchain.
#include "../flat_viewport.h"
#include "../geometry/geometry.h"
#include <array>
#include <chrono>
#include <stdexcept>
#include <string>
#include <vector>

namespace flight {
inline void vkCheck(VkResult result, const char *operation) {
    if (result != VK_SUCCESS)
        throw std::runtime_error(std::string(operation) + " returned VkResult " + std::to_string(result));
}

class Offscreen {
    struct Target {
        VkImage image{};
        VkDeviceMemory memory{};
    } source, output;
    VkInstance instance{};
    VkPhysicalDevice physical{};
    VkDevice device{};
    VkQueue queue{};
    VkCommandPool commandPool{};
    VkCommandBuffer commands{};
    VkFence finished{};
    VkQueryPool timestamps{};
    uint64_t timeMask{};
    PactGeometry *renderer{};
    VkBuffer probeBuffer{};
    VkDeviceMemory probeMemory{};
    void *probeMap{};
    bool fullImage = false;
    static constexpr unsigned cols = 16, rows = 10;
    static constexpr VkFormat sourceFormat = VK_FORMAT_R8G8B8A8_SRGB;
    static constexpr VkFormat outputFormat = VK_FORMAT_B8G8R8A8_SRGB;

    VkDeviceMemory allocate(VkMemoryRequirements req, VkMemoryPropertyFlags flags) {
        VkPhysicalDeviceMemoryProperties properties{};
        vkGetPhysicalDeviceMemoryProperties(physical, &properties);
        for (uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
            if (!(req.memoryTypeBits & (1u << i)) || (properties.memoryTypes[i].propertyFlags & flags) != flags)
                continue;
            VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            ai.allocationSize = req.size;
            ai.memoryTypeIndex = i;
            VkDeviceMemory memory{};
            vkCheck(vkAllocateMemory(device, &ai, nullptr, &memory), "allocate image or probe");
            return memory;
        }
        throw std::runtime_error("no matching Vulkan memory type");
    }
    void image(Target &target, VkFormat format, VkImageUsageFlags usage, unsigned width, unsigned height) {
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = format;
        ci.extent = {width, height, 1};
        ci.mipLevels = ci.arrayLayers = 1;
        ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.tiling = VK_IMAGE_TILING_OPTIMAL;
        ci.usage = usage;
        vkCheck(vkCreateImage(device, &ci, nullptr, &target.image), "create target");
        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(device, target.image, &req);
        target.memory = allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        vkCheck(vkBindImageMemory(device, target.image, target.memory, 0), "bind target memory");
    }
    void transition(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags src, VkAccessFlags dst,
                    VkPipelineStageFlags before, VkPipelineStageFlags after) {
        VkImageMemoryBarrier m{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        m.srcQueueFamilyIndex = m.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        m.oldLayout = from;
        m.newLayout = to;
        m.srcAccessMask = src;
        m.dstAccessMask = dst;
        m.image = image;
        m.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdPipelineBarrier(commands, before, after, 0, 0, nullptr, 0, nullptr, 1, &m);
    }
    void copyProbe(const pact::FlatViewport &view) {
        // Sparse, in-memory checks catch a clear-only or incorrectly blitted
        // frame. These pixels come solely from the test's private image.
        transition(output.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                   VK_PIPELINE_STAGE_TRANSFER_BIT);
        std::array<VkBufferImageCopy, cols * rows> points{};
        const unsigned count = fullImage ? 1u : uint32_t(points.size());
        for (unsigned i = 0; i < count; ++i) {
            auto &point = points[i];
            point.bufferOffset = i * sizeof(uint32_t);
            point.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            if (fullImage) {
                point.imageExtent = {outWidth, outHeight, 1};
                break;
            }
            point.imageOffset = {view.x + int((i % cols * 2 + 1) * view.w / (cols * 2)),
                                 view.y + int((i / cols * 2 + 1) * view.h / (rows * 2)), 0};
            point.imageExtent = {1, 1, 1};
        }
        vkCmdCopyImageToBuffer(commands, output.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, probeBuffer,
                               count, points.data());
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1,
                             &barrier, 0, nullptr, 0, nullptr);
    }

  public:
    struct DrawTimes {
        double record{}, submit{}, fence{}, readback{};
    };
    uint32_t width{}, height{}, logicalWidth{}, logicalHeight{};
    uint32_t outWidth = 1920, outHeight = 1080;
    VkPhysicalDeviceProperties properties{};
    unsigned probeCount = 0, samples = 0;
    Offscreen() = default;
    Offscreen(const Offscreen &) = delete;
    Offscreen &operator=(const Offscreen &) = delete;
    ~Offscreen() {
        if (device) {
            vkDeviceWaitIdle(device);
            pact_geometry_destroy(renderer);
            for (auto &target : {source, output}) {
                vkDestroyImage(device, target.image, nullptr);
                vkFreeMemory(device, target.memory, nullptr);
            }
            if (probeMap)
                vkUnmapMemory(device, probeMemory);
            vkDestroyBuffer(device, probeBuffer, nullptr);
            vkFreeMemory(device, probeMemory, nullptr);
            vkDestroyQueryPool(device, timestamps, nullptr);
            vkDestroyFence(device, finished, nullptr);
            vkDestroyCommandPool(device, commandPool, nullptr);
            vkDestroyDevice(device, nullptr);
        }
        if (instance)
            vkDestroyInstance(instance, nullptr);
    }
    // Optional gallery mode. The benchmark keeps its original sparse buffer.
    // BGRA bytes are valid until the next probed draw or destruction.
    const uint8_t *bgra() const {
        return fullImage && probeCount ? static_cast<const uint8_t *>(probeMap) : nullptr;
    }
    void init(uint32_t gameWidth, uint32_t gameHeight, bool capture = false) {
        fullImage = capture;
        logicalWidth = gameWidth;
        logicalHeight = gameHeight;
        vkCheck(volkInitialize(), "load Vulkan");
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName = "NEMESIS PACT flight benchmark";
        app.apiVersion = VK_API_VERSION_1_0;
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ci.pApplicationInfo = &app;
        vkCheck(vkCreateInstance(&ci, nullptr, &instance), "create offscreen instance");
        volkLoadInstance(instance);
        uint32_t count{};
        vkCheck(vkEnumeratePhysicalDevices(instance, &count, nullptr), "enumerate adapters");
        std::vector<VkPhysicalDevice> devices(count);
        vkCheck(vkEnumeratePhysicalDevices(instance, &count, devices.data()), "list adapters");
        uint32_t family{};
        for (auto candidate : devices) {
            vkGetPhysicalDeviceProperties(candidate, &properties);
            if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU)
                continue;
            vkGetPhysicalDeviceQueueFamilyProperties(candidate, &count, nullptr);
            std::vector<VkQueueFamilyProperties> families(count);
            vkGetPhysicalDeviceQueueFamilyProperties(candidate, &count, families.data());
            for (family = 0; family < count; ++family) {
                const auto &q = families[family];
                if (!(q.queueFlags & VK_QUEUE_GRAPHICS_BIT))
                    continue;
                physical = candidate;
                if (q.timestampValidBits)
                    timeMask = UINT64_MAX >> (64 - q.timestampValidBits);
                break;
            }
            if (physical)
                break;
        }
        if (!physical)
            throw std::runtime_error("no hardware Vulkan graphics queue");
        VkFormatProperties src{}, dst{};
        vkGetPhysicalDeviceFormatProperties(physical, sourceFormat, &src);
        vkGetPhysicalDeviceFormatProperties(physical, outputFormat, &dst);
        if (!(src.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT) ||
            !(src.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) ||
            !(dst.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT))
            throw std::runtime_error("GPU cannot blit these sRGB targets");
        const float priority = 1;
        VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        qi.queueFamilyIndex = family;
        qi.queueCount = 1;
        qi.pQueuePriorities = &priority;
        VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        di.queueCreateInfoCount = 1;
        di.pQueueCreateInfos = &qi;
        vkCheck(vkCreateDevice(physical, &di, nullptr, &device), "create graphics device");
        vkGetDeviceQueue(device, family, 0, &queue);
        VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pi.queueFamilyIndex = family;
        vkCheck(vkCreateCommandPool(device, &pi, nullptr, &commandPool), "create command pool");
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = commandPool;
        ai.commandBufferCount = 1;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        vkCheck(vkAllocateCommandBuffers(device, &ai, &commands), "allocate draw commands");
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        vkCheck(vkCreateFence(device, &fi, nullptr, &finished), "create completion fence");
        if (timeMask) {
            VkQueryPoolCreateInfo qc{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qc.queryCount = 2;
            qc.queryType = VK_QUERY_TYPE_TIMESTAMP;
            vkCheck(vkCreateQueryPool(device, &qc, nullptr, &timestamps), "create timestamp pool");
        }
        const auto quality = pact_flat_quality(physical, gameWidth, gameHeight, outWidth, outHeight);
        width = quality.width;
        height = quality.height;
        image(source, sourceFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
              width, height);
        image(output, outputFormat, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
              outWidth, outHeight);
        VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        buffer.size = (fullImage ? VkDeviceSize(outWidth) * outHeight : cols * rows) * sizeof(uint32_t);
        buffer.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        vkCheck(vkCreateBuffer(device, &buffer, nullptr, &probeBuffer), "create probe");
        VkMemoryRequirements req{};
        vkGetBufferMemoryRequirements(device, probeBuffer, &req);
        constexpr VkMemoryPropertyFlags host =
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        auto probeFlags = host;
        // A full capture reads every pixel. Prefer CPU-cached memory over a
        // write-combined BAR mapping, while preserving the sparse benchmark
        // path and the original fallback on devices without a cached type.
        if (fullImage) {
            VkPhysicalDeviceMemoryProperties memory{};
            vkGetPhysicalDeviceMemoryProperties(physical, &memory);
            constexpr auto cached = host | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
            for (uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
                if ((req.memoryTypeBits & (1u << i)) &&
                    (memory.memoryTypes[i].propertyFlags & cached) == cached) {
                    probeFlags = cached;
                    break;
                }
            }
        }
        probeMemory = allocate(req, probeFlags);
        vkCheck(vkBindBufferMemory(device, probeBuffer, probeMemory, 0), "bind probe");
        vkCheck(vkMapMemory(device, probeMemory, 0, VK_WHOLE_SIZE, 0, &probeMap), "map probe");
        renderer = pact_geometry_create(physical, device);
        if (!renderer)
            throw std::runtime_error("could not initialize the production geometry renderer");
        const PactColorTarget target{source.image, width, height};
        samples = pact_geometry_prepare_targets(renderer, sourceFormat, &target, 1, quality.multisample);
        if (!samples)
            throw std::runtime_error("could not prepare the production color/depth targets");
    }
    double draw(const PactVertex *vertices, uint32_t count, bool probe, DrawTimes *times = nullptr) {
        using Clock = std::chrono::steady_clock;
        auto mark = times ? Clock::now() : Clock::time_point{};
        const auto sample = [&mark]() {
            const auto now = Clock::now();
            const double elapsed = std::chrono::duration<double, std::milli>(now - mark).count();
            mark = now;
            return elapsed;
        };
        vkCheck(vkResetCommandBuffer(commands, 0), "reset commands");
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkCheck(vkBeginCommandBuffer(commands, &begin), "begin frame");
        if (timestamps) {
            vkCmdResetQueryPool(commands, timestamps, 0, 2);
            vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, timestamps, 0);
        }
        constexpr auto transfer = VK_PIPELINE_STAGE_TRANSFER_BIT;
        constexpr auto color = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        transition(source.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0,
                   VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, color);
        if (!pact_geometry_draw(renderer, commands, source.image, sourceFormat, width, height, vertices, count))
            throw std::runtime_error("production geometry draw failed");
        transition(source.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, color, transfer);
        transition(output.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                   VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, transfer);
        const auto view = pact::fitViewport(outWidth, outHeight, logicalWidth, logicalHeight);
        if (view.w != int(outWidth) || view.h != int(outHeight)) {
            VkClearColorValue black{};
            black.float32[3] = 1;
            VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(commands, output.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
            transition(output.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, transfer, transfer);
        }
        VkImageBlit blit{};
        blit.srcSubresource = blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.srcOffsets[1] = {int(width), int(height), 1};
        blit.dstOffsets[0] = {view.x, view.y, 0};
        blit.dstOffsets[1] = {view.x + view.w, view.y + view.h, 1};
        vkCmdBlitImage(commands, source.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, output.image,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
        if (timestamps)
            vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timestamps, 1);
        if (probe)
            copyProbe(view);
        vkCheck(vkEndCommandBuffer(commands), "end frame");
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &commands;
        if (times) times->record = sample();
        vkCheck(vkQueueSubmit(queue, 1, &submit, finished), "submit draw and blit");
        if (times) times->submit = sample();
        vkCheck(vkWaitForFences(device, 1, &finished, VK_TRUE, 5'000'000'000ull), "wait for GPU within 5s");
        if (times) times->fence = sample();
        vkCheck(vkResetFences(device, 1, &finished), "reset GPU fence");
        if (probe) {
            const auto *pixels = static_cast<const uint32_t *>(probeMap);
            bool varied = false;
            const size_t stride = fullImage ? size_t(outWidth) * outHeight / (cols * rows) : 1;
            for (unsigned i = 1; i < cols * rows; ++i)
                varied |= ((pixels[i * stride] ^ pixels[0]) & 0xffffffu) != 0;
            if (!varied)
                throw std::runtime_error("offscreen image is uniformly colored");
            ++probeCount;
        }
        if (!timestamps) {
            if (times) times->readback = sample();
            return -1;
        }
        uint64_t ticks[2]{};
        vkCheck(vkGetQueryPoolResults(device, timestamps, 0, 2, sizeof(ticks), ticks, sizeof(uint64_t),
                                      VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT), "read GPU timestamps");
        if (times) times->readback = sample();
        return double((ticks[1] - ticks[0]) & timeMask) * properties.limits.timestampPeriod / 1e6;
    }
};
} // namespace flight
