#pragma once

#include "render/pact_present.h"
#include <algorithm>

namespace pact {

// The final Vulkan blit and pointer conversion must round to exactly the same pixels.
struct FlatViewport {
    int x{}, y{}, w{}, h{};

    float u(float px) const { return (px - x) / w; }
    float v(float py) const { return (py - y) / h; }
};

inline FlatViewport fitViewport(int width, int height, int gameWidth, int gameHeight,
                                PactInsets insets = {}) {
    if (width <= 0 || height <= 0 || gameWidth <= 0 || gameHeight <= 0)
        return {};
    // A stale inset tuple can briefly refer to the previous orientation.
    if (insets.left < 0 || insets.right < 0 || insets.left >= width - insets.right)
        insets.left = insets.right = 0;
    if (insets.top < 0 || insets.bottom < 0 || insets.top >= height - insets.bottom)
        insets.top = insets.bottom = 0;
    const int safeWidth = width - insets.left - insets.right;
    const int safeHeight = height - insets.top - insets.bottom;
    const double scale = std::min(double(safeWidth) / gameWidth, double(safeHeight) / gameHeight);
    const int w = std::max(1, int(gameWidth * scale + .5));
    const int h = std::max(1, int(gameHeight * scale + .5));
    return {insets.left + (safeWidth - w) / 2, insets.top + (safeHeight - h) / 2, w, h};
}

} // namespace pact
