#include "geometry.h"
#include <algorithm>
#include <array>
#include <cstddef>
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
    VkImage color{}, depth{};
    VkDeviceMemory depthMemory{};
    VkImageView colorView{}, depthView{};
    VkFramebuffer framebuffer{};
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
    VkBuffer buffer{};
    VkDeviceMemory allocation{};
    void *mapped{};
    VkDeviceSize capacity{};
    bool coherent{};
    std::vector<Target> targets;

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
        vkDestroyImageView(device, t.depthView, nullptr);
        vkDestroyImage(device, t.depth, nullptr);
        vkFreeMemory(device, t.depthMemory, nullptr);
    }
    bool view(VkImage image, VkFormat fmt, VkImageAspectFlags aspect, VkImageView &result) {
        VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        info.image = image;
        info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        info.format = fmt;
        info.subresourceRange = {aspect, 0, 1, 0, 1};
        return vkCreateImageView(device, &info, nullptr, &result) == VK_SUCCESS;
    }
    bool makeTarget(Target &t, VkImage color, uint32_t w, uint32_t h) {
        t.color = color;
        VkImageCreateInfo img{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        img.imageType = VK_IMAGE_TYPE_2D;
        img.format = VK_FORMAT_D16_UNORM;
        img.extent = {w, h, 1};
        img.mipLevels = img.arrayLayers = 1;
        img.samples = VK_SAMPLE_COUNT_1_BIT;
        img.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        if (vkCreateImage(device, &img, nullptr, &t.depth) != VK_SUCCESS)
            return false;
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(device, t.depth, &req);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = req.size;
        alloc.memoryTypeIndex = memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (alloc.memoryTypeIndex == UINT32_MAX ||
            vkAllocateMemory(device, &alloc, nullptr, &t.depthMemory) != VK_SUCCESS ||
            vkBindImageMemory(device, t.depth, t.depthMemory, 0) != VK_SUCCESS ||
            !view(color, format, VK_IMAGE_ASPECT_COLOR_BIT, t.colorView) ||
            !view(t.depth, img.format, VK_IMAGE_ASPECT_DEPTH_BIT, t.depthView))
            return false;
        VkImageView views[]{t.colorView, t.depthView};
        VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fb.renderPass = pass;
        fb.attachmentCount = 2;
        fb.pAttachments = views;
        fb.width = w;
        fb.height = h;
        fb.layers = 1;
        return vkCreateFramebuffer(device, &fb, nullptr, &t.framebuffer) == VK_SUCCESS;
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
        VkAttachmentDescription attachments[2]{};
        attachments[0].format = fmt;
        attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[0].initialLayout = attachments[0].finalLayout =
            VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        attachments[1].format = VK_FORMAT_D16_UNORM;
        attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        for (auto &a : attachments) {
            a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        }
        VkAttachmentReference color{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
            depth{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1;
        sub.pColorAttachments = &color;
        sub.pDepthStencilAttachment = &depth;
        VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        rp.attachmentCount = 2;
        rp.pAttachments = attachments;
        rp.subpassCount = 1;
        rp.pSubpasses = &sub;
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
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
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
    vkDestroyPipeline(g->device, g->pipeline, nullptr);
    vkDestroyPipelineLayout(g->device, g->layout, nullptr);
    vkDestroyRenderPass(g->device, g->pass, nullptr);
    g->pipeline = VK_NULL_HANDLE;
    g->layout = VK_NULL_HANDLE;
    g->pass = VK_NULL_HANDLE;
}
void pact_geometry_destroy(PactGeometry *g) {
    if (!g)
        return;
    pact_geometry_release_target(g);
    g->freeBuffer();
    delete g;
}
bool pact_geometry_draw(PactGeometry *g, VkCommandBuffer cmd, VkImage color, VkFormat fmt, uint32_t w,
                        uint32_t h, const PactVertex *vertices, uint32_t count, const float *xrMatrix) {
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
