#pragma once
#ifdef _WIN32
#include <volk.h>
#else
#include <vulkan/vulkan.h>
#endif
#include "../pact_vertex.h"

struct PactGeometry;
PactGeometry *pact_geometry_create(VkPhysicalDevice physical, VkDevice device);
// Caller owns synchronization. Both eye draws within a frame use identical vertices.
// Color image is COLOR_ATTACHMENT_OPTIMAL on entry and return.
bool pact_geometry_draw(PactGeometry *, VkCommandBuffer, VkImage, VkFormat, uint32_t width, uint32_t height,
                        const PactVertex *, uint32_t count, const float *clipFromGame = nullptr);
void pact_geometry_release_target(PactGeometry *);
void pact_geometry_destroy(PactGeometry *);
