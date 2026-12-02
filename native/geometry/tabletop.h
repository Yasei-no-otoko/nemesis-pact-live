#pragma once
#include <openxr/openxr.h>
#include <algorithm>
#include <array>
#include <cmath>

// All poses are relative to the same OpenXR LOCAL space. Column-major matrices
// transform column vectors. Camera looks down -Z. Vulkan viewport height is positive.
namespace tabletop {
constexpr float widthMeters = 1.05f;
constexpr float pixel = widthMeters / 1280.0f;
using Matrix = std::array<float, 16>;
inline XrVector3f rotate(XrQuaternionf q, XrVector3f p) {
    const XrVector3f t{2 * (q.y * p.z - q.z * p.y), 2 * (q.z * p.x - q.x * p.z),
                       2 * (q.x * p.y - q.y * p.x)};
    return {p.x + q.w * t.x + q.y * t.z - q.z * t.y, p.y + q.w * t.y + q.z * t.x - q.x * t.z,
            p.z + q.w * t.z + q.x * t.y - q.y * t.x};
}
inline XrQuaternionf inverse(XrQuaternionf q) { return {-q.x, -q.y, -q.z, q.w}; }
inline XrVector3f localPosition(XrVector3f position, XrPosef table) {
    return rotate(inverse(table.orientation), {position.x - table.position.x, position.y - table.position.y,
                                               position.z - table.position.z});
}
inline XrPosef anchor(XrPosef head) {
    const auto right = rotate(head.orientation, {1, 0, 0});
    const float yaw = std::atan2(-right.z, right.x);
    XrPosef table{{0, std::sin(yaw / 2), 0, std::cos(yaw / 2)}, head.position};
    const auto delta = rotate(table.orientation, {0, -.47f, -.60f});
    table.position.x += delta.x;
    table.position.y += delta.y;
    table.position.z += delta.z;
    return table;
}
inline Matrix multiply(const Matrix &a, const Matrix &b) {
    Matrix c{};
    for (int col = 0; col < 4; ++col)
        for (int row = 0; row < 4; ++row)
            for (int k = 0; k < 4; ++k)
                c[4 * col + row] += a[4 * k + row] * b[4 * col + k];
    return c;
}
inline Matrix transform(XrQuaternionf q, XrVector3f t) {
    const auto x = rotate(q, {1, 0, 0}), y = rotate(q, {0, 1, 0}), z = rotate(q, {0, 0, 1});
    return {x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, t.x, t.y, t.z, 1};
}
inline Matrix clipFromGame(XrPosef eye, XrFovf fov, XrPosef table) {
    const float l = std::tan(fov.angleLeft), r = std::tan(fov.angleRight), b = std::tan(fov.angleDown),
                t = std::tan(fov.angleUp);
    constexpr float nearZ = .025f, farZ = 50.f;
    Matrix proj{2 / (r - l),
                0,
                0,
                0,
                0,
                -2 / (t - b),
                0,
                0,
                (r + l) / (r - l),
                -(t + b) / (t - b),
                farZ / (nearZ - farZ),
                -1,
                0,
                0,
                farZ * nearZ / (nearZ - farZ),
                0};
    const auto qi = inverse(eye.orientation);
    const auto view = transform(qi, rotate(qi, {-eye.position.x, -eye.position.y, -eye.position.z}));
    const Matrix board{pixel, 0, 0, 0, 0, 0, pixel, 0, 0, pixel, 0, 0, -640 * pixel, 0, -400 * pixel, 1};
    return multiply(multiply(proj, view), multiply(transform(table.orientation, table.position), board));
}
inline bool intersect(XrPosef ray, XrPosef table, float &u, float &v) {
    const auto q = inverse(table.orientation);
    const auto p = localPosition(ray.position, table);
    const auto d = rotate(q, rotate(ray.orientation, {0, 0, -1}));
    if (d.y >= -0.0001f || p.y <= 0)
        return false;
    const float s = -p.y / d.y;
    u = (p.x + s * d.x) / widthMeters + .5f;
    v = (p.z + s * d.z) / (800 * pixel) + .5f;
    return u >= 0 && v >= 0 && u <= 1 && v <= 1;
}
} // namespace tabletop
