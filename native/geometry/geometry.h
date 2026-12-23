#pragma once
#ifdef _WIN32
#include <volk.h>
#else
#include <vulkan/vulkan.h>
#endif
#include "../pact_vertex.h"

struct PactGeometry;
struct PactFlatQuality {
    uint32_t width, height;
    bool multisample;
};
// Select physical raster dimensions independently of the game's logical arena.
PactFlatQuality pact_flat_quality(VkPhysicalDevice physical, uint32_t gameWidth, uint32_t gameHeight,
                                  uint32_t outputWidth, uint32_t outputHeight);
PactGeometry *pact_geometry_create(VkPhysicalDevice physical, VkDevice device);
struct PactColorTarget {
    VkImage image;
    uint32_t width, height;
};
// Prepares a complete set of single-sampled destination images while idle.
// Returns the selected raster sample count (4/2/1), or zero on failure.
uint32_t pact_geometry_prepare_targets(PactGeometry *, VkFormat, const PactColorTarget *, uint32_t count,
                                       bool multisample);
// Caller owns synchronization. Both eye draws within a frame use identical vertices.
// Color image is COLOR_ATTACHMENT_OPTIMAL on entry and return.
bool pact_geometry_draw(PactGeometry *, VkCommandBuffer, VkImage, VkFormat, uint32_t width, uint32_t height,
                        const PactVertex *, uint32_t count, const float *clipFromGame = nullptr,
                        bool transparentBackground = false);
void pact_geometry_release_target(PactGeometry *);
void pact_geometry_destroy(PactGeometry *);
