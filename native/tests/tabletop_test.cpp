#include "../geometry/tabletop.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace tabletop;
namespace {
void verify(bool pass, const char *detail) {
    if (!pass)
        throw std::runtime_error(detail);
}
std::array<float, 3> project(const Matrix &m, float x, float y, float z) {
    float p[4]{x, y, z, 1}, clip[4]{};
    for (int row = 0; row < 4; row++)
        for (int col = 0; col < 4; col++)
            clip[row] += m[col * 4 + row] * p[col];
    return {clip[0] / clip[3], clip[1] / clip[3], clip[2] / clip[3]};
}
} // namespace
int main() {
    XrPosef head{{0, 0, 0, 1}, {.2f, 1.6f, .1f}};
    auto table = anchor(head);
    verify(table.position.y < head.position.y && table.position.z < head.position.z,
           "Table must be below and ahead");
    // Aim from the headset towards the centre of the tabletop.
    float pitch = -std::atan2(.47f, .60f);
    auto ray = head;
    ray.orientation = {std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)};
    float u, v;
    verify(intersect(ray, table, u, v) && std::abs(u - .5f) < .0001f && std::abs(v - .5f) < .0001f,
           "Centre ray");
    verify(!intersect(head, table, u, v), "Parallel ray cannot select");
    ray.position.x += widthMeters;
    verify(!intersect(ray, table, u, v), "Off-board ray cannot select");
    XrPosef left = head, right = head;
    left.position.x -= .032f;
    right.position.x += .032f;
    left.orientation = right.orientation = {std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)};
    XrFovf fov{-.85f, .85f, .85f, -.85f};
    auto lm = clipFromGame(left, fov, table), rm = clipFromGame(right, fov, table);
    auto lp = project(lm, 640, 400, 0), rp = project(rm, 640, 400, 0);
    verify(lp[0] > rp[0] && std::abs(lp[1]) < .0001f && lp[2] > 0 && lp[2] < 1,
           "Per-eye Vulkan clip coordinates");
    auto lh = project(lm, 640, 400, 100), rh = project(rm, 640, 400, 100);
    verify(lh[2] < lp[2] && lh[1] < lp[1], "Raised geometry is closer and higher");
    verify(lh[0] - rh[0] > lp[0] - rp[0], "Raised geometry has genuine binocular disparity");
    // Rotating the initial viewing direction rotates both the anchor and pointing plane.
    head.orientation = {0, std::sin(.6f), 0, std::cos(.6f)};
    auto rotated = anchor(head);
    verify(std::abs(rotated.position.y - table.position.y) < .00001f &&
               rotated.position.x < table.position.x,
           "Initial yaw follows the viewer");
    // A physical grip position is the only steering input. Changing the aiming
    // orientation and vertical hand height must preserve the two tabletop axes.
    auto grip = head;
    auto gripDelta = rotate(rotated.orientation, {.17f, .22f, -.135f});
    grip.position = {rotated.position.x + gripDelta.x, rotated.position.y + gripDelta.y,
                     rotated.position.z + gripDelta.z};
    auto firstGrip = localPosition(grip.position, rotated);
    grip.orientation = {0, 1, 0, 0};
    grip.position.y += .35f;
    auto turnedGrip = localPosition(grip.position, rotated);
    verify(std::abs(firstGrip.x - .17f) < .0001f && std::abs(firstGrip.z + .135f) < .0001f &&
               std::abs(firstGrip.x - turnedGrip.x) < .0001f && std::abs(firstGrip.z - turnedGrip.z) < .0001f,
           "Grip movement follows rotated table axes and ignores pointing direction and vertical movement");
    std::cout << "Tabletop stereo, elevation, anchor and input checks passed.\n";
}
