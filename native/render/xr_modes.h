#pragma once
#include <openxr/openxr.h>
#include <algorithm>
#include <vector>

struct XrPresentationModes {
    XrEnvironmentBlendMode immersive{};
    XrEnvironmentBlendMode passthrough{};
    bool opaque{};

    void configure(const std::vector<XrEnvironmentBlendMode> &available, bool allowPassthrough) {
        const auto has = [&](XrEnvironmentBlendMode mode) {
            return std::find(available.begin(), available.end(), mode) != available.end();
        };
        opaque = has(XR_ENVIRONMENT_BLEND_MODE_OPAQUE);
        immersive = opaque ? XR_ENVIRONMENT_BLEND_MODE_OPAQUE : available.front();
        if (allowPassthrough && has(XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND))
            passthrough = XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND;
        else if (allowPassthrough && has(XR_ENVIRONMENT_BLEND_MODE_ADDITIVE))
            passthrough = XR_ENVIRONMENT_BLEND_MODE_ADDITIVE;
        else
            passthrough = {};
    }
    bool usePassthrough(bool requested) const { return passthrough && (requested || !opaque); }
    XrEnvironmentBlendMode select(bool requested) const {
        return usePassthrough(requested) ? passthrough : immersive;
    }
    XrCompositionLayerFlags layerFlags(bool requested) const {
        // Vulkan accumulates premultiplied RGB and coverage from straight-alpha vertices.
        return usePassthrough(requested) && passthrough == XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND
                   ? XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT
                   : 0;
    }
};
