#pragma once
#include "xr_hands.h"
#include <cstdint>

namespace hands {
struct SteeringOffset {
    bool active{}, lost{};
    float x{}, y{};
};

// Coordinates are absolute positions in the tabletop's X/Z plane, in metres.
// The output is a displacement target, independent of aim, frame rate and hand height.
class GripSteering {
    static constexpr float deadzone = .008f;
    static constexpr int64_t settleTime = 50'000'000; // OpenXR nanoseconds
    bool settling{}, active{};
    int64_t since{};
    float originX{}, originZ{}, lastX{}, lastZ{};
    PressLatch pinch;

  public:
    bool reset() {
        bool hadAnchor = active;
        *this = {};
        return hadAnchor;
    }

    SteeringOffset sample(bool tracked, float x, float z, int64_t time, const Pointer &left) {
        if (!tracked || !std::isfinite(x) || !std::isfinite(z))
            return {false, reset()};
        const bool recenter = pinch.press(left.selectActive, left.down, left.changed);
        if (!active) {
            if (!settling || time < since || std::hypot(x - originX, z - originZ) > deadzone) {
                since = time;
                originX = x;
                originZ = z;
                settling = true;
            }
            if (time - since < settleTime)
                return {};
            active = true;
            originX = x;
            originZ = z;
            return {true};
        }
        if (recenter) {
            originX = x;
            originZ = z;
            lastX = lastZ = 0;
            return {true, true}; // re-anchor both the hand and ship on this frame
        }
        const float dx = x - originX, dz = z - originZ;
        const float distance = std::hypot(dx, dz);
        // Ease in between 8 and 16 mm, then use the full calibrated travel.
        const float t = std::clamp((distance - deadzone) / deadzone, 0.f, 1.f);
        const float gain = t * t * (3 - 2 * t);
        const float filteredX = dx * gain, filteredZ = dz * gain;
        if (distance <= deadzone || std::hypot(filteredX - lastX, filteredZ - lastZ) >= .0015f) {
            lastX = filteredX;
            lastZ = filteredZ;
        }
        return {true, false, std::clamp(lastX / .34f, -1.f, 1.f), std::clamp(lastZ / .27f, -1.f, 1.f)};
    }
};
} // namespace hands
