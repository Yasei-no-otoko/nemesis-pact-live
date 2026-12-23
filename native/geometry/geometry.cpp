#include "geometry.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <cstring>
#include <vector>

namespace {
constexpr uint32_t vert[] = {
#include "vert.inc"
};
constexpr uint32_t frag[] = {
#include "frag.inc"
};
struct Camera {
    float matrix[16];
    uint32_t srgb;
};
struct Target {
    VkImage color{};
    VkImageView colorView{};
    VkFramebuffer framebuffer{};
};
struct Attachment {
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
};
struct Scratch {
    uint32_t width{}, height{};
    Attachment color, depth;
};
} // namespace

struct PactGeometry {
    VkPhysicalDevice physical{};
    VkDevice device{};
    VkPhysicalDeviceMemoryProperties memory{};
    VkPipelineLayout layout{};
    VkRenderPass pass{};
    VkPipeline pipeline{};
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    VkBuffer buffer{};
    VkDeviceMemory allocation{};
    void *mapped{};
    VkDeviceSize capacity{};
    bool coherent{};
    std::vector<Target> targets;
    // One frame is in flight. All swapchain images of equal size share transient attachments.
    std::vector<Scratch> scratch;

    uint32_t memoryType(uint32_t allowed, VkMemoryPropertyFlags flags) const {
        for (uint32_t i = 0; i < memory.memoryTypeCount; ++i)
            if ((allowed & (1u << i)) && (memory.memoryTypes[i].propertyFlags & flags) == flags)
                return i;
        return UINT32_MAX;
    }
    void freeBuffer() {
        if (mapped)
            vkUnmapMemory(device, allocation);
        vkDestroyBuffer(device, buffer, nullptr);
        vkFreeMemory(device, allocation, nullptr);
        mapped = nullptr;
        buffer = VK_NULL_HANDLE;
        allocation = VK_NULL_HANDLE;
        capacity = 0;
    }
    bool upload(const PactVertex *vertices, uint32_t count) {
        VkDeviceSize bytes = VkDeviceSize(count) * sizeof(*vertices);
        if (bytes > capacity) {
            freeBuffer();
            VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            info.size = std::max<VkDeviceSize>(65536, bytes + bytes / 2);
            info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
            if (vkCreateBuffer(device, &info, nullptr, &buffer) != VK_SUCCESS)
                return false;
            VkMemoryRequirements req;
            vkGetBufferMemoryRequirements(device, buffer, &req);
            uint32_t type = memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                               VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            coherent = type != UINT32_MAX;
            if (!coherent)
                type = memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
            if (type == UINT32_MAX)
                return false;
            VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            alloc.allocationSize = req.size;
            alloc.memoryTypeIndex = type;
            if (vkAllocateMemory(device, &alloc, nullptr, &allocation) != VK_SUCCESS ||
                vkBindBufferMemory(device, buffer, allocation, 0) != VK_SUCCESS ||
                vkMapMemory(device, allocation, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS)
                return false;
            capacity = info.size;
        }
        if (bytes == 0)
            return true;
        std::memcpy(mapped, vertices, size_t(bytes));
        if (coherent)
            return true;
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
        range.memory = allocation;
        range.size = VK_WHOLE_SIZE;
        return vkFlushMappedMemoryRanges(device, 1, &range) == VK_SUCCESS;
    }
    void freeTarget(Target &t) {
        vkDestroyFramebuffer(device, t.framebuffer, nullptr);
        vkDestroyImageView(device, t.colorView, nullptr);
    }
    void freeAttachment(Attachment &a) {
        vkDestroyImageView(device, a.view, nullptr);
        vkDestroyImage(device, a.image, nullptr);
        vkFreeMemory(device, a.memory, nullptr);
    }
    bool view(VkImage image, VkFormat fmt, VkImageAspectFlags aspect, VkImageView &result) {
        VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        info.image = image;
        info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        info.format = fmt;
        info.subresourceRange = {aspect, 0, 1, 0, 1};
        return vkCreateImageView(device, &info, nullptr, &result) == VK_SUCCESS;
    }
    bool makeAttachment(Attachment &a, uint32_t w, uint32_t h, VkFormat fmt, VkImageUsageFlags usage,
                        VkImageAspectFlags aspect) {
        VkImageCreateInfo img{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        img.imageType = VK_IMAGE_TYPE_2D;
        img.format = fmt;
        img.extent = {w, h, 1};
        img.mipLevels = img.arrayLayers = 1;
        img.samples = samples;
        img.usage = usage | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
        if (vkCreateImage(device, &img, nullptr, &a.image) != VK_SUCCESS) {
            if (samples != VK_SAMPLE_COUNT_1_BIT)
                return false;
            img.usage = usage;
            if (vkCreateImage(device, &img, nullptr, &a.image) != VK_SUCCESS)
                return false;
        }
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(device, a.image, &req);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = req.size;
        uint32_t candidates = req.memoryTypeBits;
        alloc.memoryTypeIndex = memoryType(candidates, VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT);
        if ((img.usage & VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT) && alloc.memoryTypeIndex != UINT32_MAX) {
            candidates &= ~(1u << alloc.memoryTypeIndex);
            if (vkAllocateMemory(device, &alloc, nullptr, &a.memory) != VK_SUCCESS)
                a.memory = VK_NULL_HANDLE;
        }
        if (!a.memory) {
            alloc.memoryTypeIndex = memoryType(candidates, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            if (alloc.memoryTypeIndex == UINT32_MAX ||
                vkAllocateMemory(device, &alloc, nullptr, &a.memory) != VK_SUCCESS)
                return false;
        }
        return vkBindImageMemory(device, a.image, a.memory, 0) == VK_SUCCESS &&
               view(a.image, fmt, aspect, a.view);
    }
    bool makeTarget(Target &t, VkImage color, uint32_t w, uint32_t h) {
        t.color = color;
        if (!view(color, format, VK_IMAGE_ASPECT_COLOR_BIT, t.colorView))
            return false;
        auto shared = std::find_if(scratch.begin(), scratch.end(), [=](const Scratch &s) {
            return s.width == w && s.height == h;
        });
        const bool resolve = samples != VK_SAMPLE_COUNT_1_BIT;
        if (shared == scratch.end()) {
            scratch.push_back({w, h});
            shared = scratch.end() - 1;
            if (!makeAttachment(shared->depth, w, h, VK_FORMAT_D16_UNORM,
                                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT) ||
                (resolve && !makeAttachment(shared->color, w, h, format,
                                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT))) {
                freeAttachment(shared->color);
                freeAttachment(shared->depth);
                scratch.pop_back();
                return false;
            }
        }
        VkImageView views[]{resolve ? shared->color.view : t.colorView, shared->depth.view, t.colorView};
        VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fb.renderPass = pass;
        fb.attachmentCount = resolve ? 3 : 2;
        fb.pAttachments = views;
        fb.width = w;
        fb.height = h;
        fb.layers = 1;
        return vkCreateFramebuffer(device, &fb, nullptr, &t.framebuffer) == VK_SUCCESS;
    }
    VkSampleCountFlags formatSamples(VkFormat fmt, VkImageUsageFlags usage) const {
        VkImageFormatProperties props{};
        const auto r = vkGetPhysicalDeviceImageFormatProperties(physical, fmt, VK_IMAGE_TYPE_2D,
            VK_IMAGE_TILING_OPTIMAL, usage | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT, 0, &props);
        return r == VK_SUCCESS ? props.sampleCounts : 0;
    }
    VkShaderModule module(const uint32_t *words, size_t bytes) {
        VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        info.codeSize = bytes;
        info.pCode = words;
        VkShaderModule result{};
        vkCreateShaderModule(device, &info, nullptr, &result);
        return result;
    }
    bool build(VkFormat fmt) {
        format = fmt;
        const bool resolve = samples != VK_SAMPLE_COUNT_1_BIT;
        VkAttachmentDescription attachments[3]{};
        attachments[0].format = fmt;
        attachments[0].samples = samples;
        attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[0].storeOp = resolve ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
        attachments[0].initialLayout = resolve ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        attachments[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        attachments[1].format = VK_FORMAT_D16_UNORM;
        attachments[1].samples = samples;
        attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        attachments[2].format = fmt;
        attachments[2].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[2].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[2].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[2].initialLayout = attachments[2].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        for (auto &a : attachments) {
            a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        }
        VkAttachmentReference color{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
            depth{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL},
            resolved{2, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1;
        sub.pColorAttachments = &color;
        sub.pDepthStencilAttachment = &depth;
        sub.pResolveAttachments = resolve ? &resolved : nullptr;
        // Consecutive eyes can reuse exactly the same transient color/depth images.
        VkSubpassDependency reuse{};
        reuse.srcSubpass = VK_SUBPASS_EXTERNAL;
        reuse.dstSubpass = 0;
        reuse.srcStageMask = reuse.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        reuse.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        reuse.dstAccessMask = reuse.srcAccessMask | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                              VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
        reuse.dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
        VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        rp.attachmentCount = resolve ? 3 : 2;
        rp.pAttachments = attachments;
        rp.subpassCount = 1;
        rp.pSubpasses = &sub;
        rp.dependencyCount = 1;
        rp.pDependencies = &reuse;
        if (vkCreateRenderPass(device, &rp, nullptr, &pass) != VK_SUCCESS)
            return false;
        VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Camera)};
        VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        li.pushConstantRangeCount = 1;
        li.pPushConstantRanges = &range;
        if (vkCreatePipelineLayout(device, &li, nullptr, &layout) != VK_SUCCESS)
            return false;
        VkShaderModule vs = module(vert, sizeof(vert)), fs = module(frag, sizeof(frag));
        VkPipelineShaderStageCreateInfo stages[2]{};
        for (auto &stage : stages) {
            stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stage.pName = "main";
        }
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vs;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = fs;
        VkVertexInputBindingDescription binding{0, sizeof(PactVertex), VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription attrs[] = {
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(PactVertex, rgba)}};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &binding;
        vi.vertexAttributeDescriptionCount = 2;
        vi.pVertexAttributeDescriptions = attrs;
        VkPipelineInputAssemblyStateCreateInfo ia{
            VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{
            VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
        rs.lineWidth = 1;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = samples;
        VkPipelineDepthStencilStateCreateInfo ds{
            VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = ds.depthWriteEnable = VK_TRUE;
        ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
        VkPipelineColorBlendAttachmentState blend{};
        blend.colorWriteMask = 0xf;
        blend.blendEnable = VK_TRUE;
        blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 1;
        cb.pAttachments = &blend;
        VkDynamicState dyn[]{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo di{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        di.dynamicStateCount = 2;
        di.pDynamicStates = dyn;
        VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        gp.stageCount = 2;
        gp.pStages = stages;
        gp.pVertexInputState = &vi;
        gp.pInputAssemblyState = &ia;
        gp.pViewportState = &vp;
        gp.pRasterizationState = &rs;
        gp.pMultisampleState = &ms;
        gp.pDepthStencilState = &ds;
        gp.pColorBlendState = &cb;
        gp.pDynamicState = &di;
        gp.layout = layout;
        gp.renderPass = pass;
        bool ok =
            vs && fs &&
            vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &gp, nullptr, &pipeline) == VK_SUCCESS;
        vkDestroyShaderModule(device, vs, nullptr);
        vkDestroyShaderModule(device, fs, nullptr);
        return ok;
    }
};

PactFlatQuality pact_flat_quality(VkPhysicalDevice physical, uint32_t gameWidth, uint32_t gameHeight,
                                  uint32_t outputWidth, uint32_t outputHeight) {
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(physical, &props);
    const bool software = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ||
                          std::strstr(props.deviceName, "SwiftShader") ||
                          std::strstr(props.deviceName, "llvmpipe") ||
                          std::strstr(props.deviceName, "lavapipe") ||
                          std::strstr(props.deviceName, "Microsoft Basic Render");
    PactFlatQuality quality{gameWidth, gameHeight, !software};
#ifdef _WIN32
    // Keep integrated GPUs and smaller dedicated heaps on the base raster.
    // Five megapixels limit 4x color + depth + resolve to roughly 134 MiB.
    if (!software && props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU && gameWidth && gameHeight &&
        outputWidth > gameWidth && outputHeight > gameHeight) {
        VkPhysicalDeviceMemoryProperties memory{};
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        for (uint32_t i = 0; i < memory.memoryHeapCount; ++i) {
            const auto &heap = memory.memoryHeaps[i];
            if (!(heap.flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) || heap.size < (2ull << 30))
                continue;
            const double limit = std::sqrt(5000000. / gameWidth / gameHeight);
            const double scale = std::min({2., limit, double(outputWidth) / gameWidth, double(outputHeight) / gameHeight});
            const auto w = uint32_t(gameWidth * scale + .5), h = uint32_t(gameHeight * scale + .5);
            if (scale > 1 && w <= props.limits.maxFramebufferWidth && h <= props.limits.maxFramebufferHeight &&
                std::max(w, h) <= props.limits.maxImageDimension2D) {
                quality.width = w;
                quality.height = h;
            }
            break;
        }
    }
#else
    (void)outputWidth;
    (void)outputHeight;
#endif
    return quality;
}

PactGeometry *pact_geometry_create(VkPhysicalDevice physical, VkDevice device) {
    auto *g = new PactGeometry;
    g->physical = physical;
    g->device = device;
    vkGetPhysicalDeviceMemoryProperties(physical, &g->memory);
    return g;
}
void pact_geometry_release_target(PactGeometry *g) {
    if (!g)
        return;
    for (auto &t : g->targets)
        g->freeTarget(t);
    g->targets.clear();
    for (auto &s : g->scratch) {
        g->freeAttachment(s.color);
        g->freeAttachment(s.depth);
    }
    g->scratch.clear();
    vkDestroyPipeline(g->device, g->pipeline, nullptr);
    vkDestroyPipelineLayout(g->device, g->layout, nullptr);
    vkDestroyRenderPass(g->device, g->pass, nullptr);
    g->pipeline = VK_NULL_HANDLE;
    g->layout = VK_NULL_HANDLE;
    g->pass = VK_NULL_HANDLE;
    g->samples = VK_SAMPLE_COUNT_1_BIT;
}
uint32_t pact_geometry_prepare_targets(PactGeometry *g, VkFormat fmt, const PactColorTarget *targets,
                                       uint32_t count, bool multisample) {
    if (!g || !targets || !count)
        return 0;
    pact_geometry_release_target(g);
    VkSampleCountFlags supported = 0;
    if (multisample) {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(g->physical, &props);
        supported = props.limits.framebufferColorSampleCounts & props.limits.framebufferDepthSampleCounts &
                    g->formatSamples(fmt, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) &
                    g->formatSamples(VK_FORMAT_D16_UNORM, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
    }
    for (const auto samples : {VK_SAMPLE_COUNT_4_BIT, VK_SAMPLE_COUNT_2_BIT, VK_SAMPLE_COUNT_1_BIT}) {
        if (samples != VK_SAMPLE_COUNT_1_BIT && !(samples & supported))
            continue;
        g->samples = samples;
        if (g->build(fmt)) {
            for (uint32_t i = 0; i < count; ++i) {
                const auto &dst = targets[i];
                Target t;
                if (!g->makeTarget(t, dst.image, dst.width, dst.height)) {
                    g->freeTarget(t);
                    break;
                }
                g->targets.push_back(t);
            }
            if (g->targets.size() == count)
                return static_cast<uint32_t>(samples);
        }
        // Complete preparation before recording either eye, so no command buffer references
        // the failed pass, framebuffer or images when falling back to a smaller sample count.
        pact_geometry_release_target(g);
    }
    return 0;
}
void pact_geometry_destroy(PactGeometry *g) {
    if (!g)
        return;
    pact_geometry_release_target(g);
    g->freeBuffer();
    delete g;
}
bool pact_geometry_draw(PactGeometry *g, VkCommandBuffer cmd, VkImage color, VkFormat fmt, uint32_t w,
                        uint32_t h, const PactVertex *vertices, uint32_t count, const float *xrMatrix,
                        bool transparentBackground) {
    if (!g || !color || !w || !h || (count && !vertices))
        return false;
    if (g->pass && g->format != fmt)
        return false;
    if (!g->pipeline && !g->build(fmt))
        return false;
    if (!g->upload(vertices, count))
        return false;
    auto it = std::find_if(g->targets.begin(), g->targets.end(),
                           [color](const Target &t) { return t.color == color; });
    if (it == g->targets.end()) {
        Target t;
        if (!g->makeTarget(t, color, w, h)) {
            g->freeTarget(t);
            return false;
        }
        g->targets.push_back(t);
        it = g->targets.end() - 1;
    }
    const VkViewport viewport{0, 0, float(w), float(h), 0, 1};
    const VkRect2D rect{{0, 0}, {w, h}};
    VkClearValue clear[2]{};
    if (!transparentBackground)
        clear[0].color = {{.014f, .022f, .033f, 1.f}};
    clear[1].depthStencil = {1, 0};
    VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    begin.renderPass = g->pass;
    begin.framebuffer = it->framebuffer;
    begin.renderArea = rect;
    begin.clearValueCount = 2;
    begin.pClearValues = clear;
    vkCmdBeginRenderPass(cmd, &begin, VK_SUBPASS_CONTENTS_INLINE);
    if (count) {
        Camera cam{
            {2.f / 1280.f, 0, 0, 0, 0, 2.f / 800.f, 0, 0, 0, -.16f / 800.f, -.002f, 0, -1, -1, .65f, 1}, 0};
        if (xrMatrix)
            std::copy_n(xrMatrix, 16, cam.matrix);
        cam.srgb = (fmt == VK_FORMAT_R8G8B8A8_SRGB || fmt == VK_FORMAT_B8G8R8A8_SRGB);
        VkDeviceSize offset = 0;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g->pipeline);
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &rect);
        vkCmdPushConstants(cmd, g->layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(cam), &cam);
        vkCmdBindVertexBuffers(cmd, 0, 1, &g->buffer, &offset);
        vkCmdDraw(cmd, count, 1, 0, 0);
    }
    vkCmdEndRenderPass(cmd);
    return true;
}
