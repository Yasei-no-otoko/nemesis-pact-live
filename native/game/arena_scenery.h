#pragma once
#include "arena_paint.h"
#include <utility>

namespace art::flat {
constexpr Point titleCenter{943, 329};

// The sky, skyline and nearest silhouettes are separate planes of colour.
// Keep the middle of the battlefield quiet. Small, high-contrast details
// belong on the two margins, outside the main approach to the boss.
struct Sky {
    Color zenith, horizon, distant, middle, edge, light;
};
constexpr Sky skies[]{
    {rgb(4, 16, 31), rgb(38, 101, 112), rgb(26, 67, 78), rgb(11, 38, 54), rgb(6, 19, 31), rgb(108, 220, 190)},
    {rgb(12, 9, 36), rgb(104, 69, 136), rgb(59, 42, 90), rgb(32, 23, 59), rgb(15, 13, 35),
     rgb(233, 140, 117)},
    {rgb(27, 12, 30), rgb(161, 76, 45), rgb(95, 42, 47), rgb(47, 24, 36), rgb(20, 13, 27), rgb(250, 151, 70)},
    {rgb(26, 90, 128), rgb(12, 52, 94), rgb(19, 61, 90), rgb(8, 32, 60), rgb(4, 17, 38), rgb(109, 215, 236)},
    {rgb(19, 13, 46), rgb(119, 59, 107), rgb(72, 40, 79), rgb(40, 22, 54), rgb(18, 13, 34),
     rgb(252, 155, 200)},
    {rgb(8, 11, 33), rgb(78, 95, 148), rgb(54, 64, 102), rgb(25, 34, 65), rgb(8, 16, 35),
     rgb(215, 214, 235)}};

struct Landscape {
    Plane paint;
    Noise noise;
    const Sky &sky;
    int stage;
    bool title;
    Point sun;
    float horizon;

    void skyLight() {
        const auto &p = paint;
        p.rect(0, -4, 1280, horizon + 4, sky.zenith, sky.horizon);
        p.rect(0, horizon, 1280, 800 - horizon, sky.horizon, sky.edge);
        for (int i = 0; i < 240; ++i) {
            float x = noise() * 1280, y = noise() * horizon;
            float r = .45f + .98f * noise();
            auto c = alpha(mix(sky.light, pearl, .64f), (.09f + .48f * noise()) * (1 - y / horizon));
            p.tri({x - r, y + r}, {x, y - r}, {x + r, y + r}, c);
            if (i % 15 == 0)
                p.spark({x, y}, r * 5, c);
        }
        if (stage == 3) {
            // Broken shafts of sunlight between waves, below the surface.
            for (int j = 0; j < 24; ++j) {
                float x = j * 66.f, w = 6 + noise() * 50;
                auto c = alpha(sky.light, .09f + .16f * noise());
                p.taper({x, -20}, {x - 200, 550}, w, w * 2.5f, c, alpha(c, 0));
            }
            for (int i = 0; i < 6; ++i) {
                float y = 25 + i * 12.f;
                Color c = alpha(sky.light, .11f);
                for (int k = 0; k < 42; ++k) {
                    auto at = [&](int n) { return Point{n * 31.f, y + 13 * std::sin(n * .45f + i * .34f)}; };
                    p.line(at(k), at(k + 1), 1 + noise() * 3, c);
                }
            }
            return;
        }
        const float radius = title ? 207.f : stage == 5 ? 137.f : stage == 2 ? 107.f : 81.f;
        Color halo = title ? rgb(104, 229, 183) : sky.light;
        p.halo(sun, radius * 3.6f, radius * 2.9f, alpha(halo, title ? .70f : .37f), 44);
        p.halo(sun, radius * 1.87f, radius * 1.87f, alpha(halo, title ? .74f : .46f), 64);
        // A darkened disc with a high, narrow crescent of back-light.
        for (int i = 0; i < 96; ++i) {
            auto a = dir(i * circle / 96), b = dir((i + 1) * circle / 96);
            auto rim = [&](Point v) {
                float top = .5f - v.y * .38f - v.x * .23f;
                if (stage == 4)
                    return mix(sky.horizon, sky.light, top * .6f);
                return mix(sky.zenith, sky.horizon, .25f + .36f * top);
            };
            const auto inside = stage == 4 ? mix(sky.horizon, sky.light, .4f) : sky.zenith;
            p.tri(sun, sun + a * radius, sun + b * radius, inside, rim(a), rim(b));
        }
        p.ring(sun, radius, title ? 2.8f : 1.8f, mix(sky.horizon, halo, .66f), 96);
        p.arc(sun, radius + 1, 3.14f, 1.33f, title ? 4.f : 2.f, mix(halo, pearl, .6f), 32);
        if (title || stage == 0 || stage == 5) {
            p.ring(sun, radius + 8, 1.3f, alpha(halo, .50f), 128);
            p.ring(sun, radius + 42, 1.4f, alpha(halo, .23f), 128);
            Point flare = sun + dir(3.94f) * radius;
            p.halo(flare, radius * .57f, 8, alpha(pearl, .46f));
            p.spark(flare, title ? 29.f : 12.f, pearl);
        }
        if (stage == 1 || stage == 5) {
            // A near tilted orbit with a satellite, occluded at the rear.
            Point u{1, -.33f}, v{.1f, .20f};
            auto orbit = [&](float a) { return sun + (u * std::cos(a) + v * std::sin(a)) * radius * 1.83f; };
            for (int j = 0; j < 56; ++j)
                p.line(orbit(j * circle / 112), orbit((j + 1) * circle / 112), 1.4f, alpha(sky.light, .5f));
            p.disc(orbit(2.84f), 9, sky.middle);
            p.arc(orbit(2.84f), 9, .9f, 2.1f, 2, mix(sky.horizon, pearl, .44f), 12);
        }
        // Low sweeping mist passes in front of the planet.
        for (int i = 0; i < 28; ++i) {
            float x = noise() * 1510 - 111, y = sun.y + noise() * horizon * .55f;
            float width = 30 + noise() * 270;
            p.halo({x, y}, width, 2 + noise() * 20, alpha(sky.horizon, .42f), 12);
        }
    }

    void ridge(int layer) {
        const auto &p = paint;
        // Overlapping faceted headlands, silhouetted from far to near.
        float base = horizon - 12 + layer * 108, height = 60 + layer * 14.f;
        const auto face = layer == 0 ? sky.distant : layer == 1 ? sky.middle : sky.edge;
        auto far = mix(face, sky.horizon, layer == 0 ? .19f : .06f);
        Point last{-32, base - height};
        for (int i = 0; i < 43; ++i) {
            float x = i * 32.f;
            Point next{x, base - (noise() * .42f + wave(x * .015f + layer) * .64f) * height +
                              std::sin(x * .0046f - layer) * 46};
            Point foot{last.x - 72 + 144 * noise(), base + 122};
            auto c = mix(face, far, noise());
            p.quad(last, next, {x, 806}, {last.x, 806}, face, face, sky.edge, sky.edge);
            p.tri(last, next, foot, c, face, alpha(face, 0));
            if (stage == 2 && layer == 1 && i % 3 == 1) {
                const auto lava = mix(face, sky.light, .42f);
                auto q = next + Point{5, 18};
                p.taper(next, q, 3, 1.5f, lava, mix(face, lava, .6f));
                p.taper(q, q + Point{-14, 43}, 1.7f, 1, lava, alpha(lava, 0));
            }
            last = next;
        }
    }

    void tower(float x, float y, float width, int layer) {
        const auto &p = paint;
        auto stone = layer == 0 ? sky.distant : layer == 1 ? sky.middle : sky.edge;
        auto wall = mix(stone, sky.horizon, layer == 2 ? .17f : .12f);
        auto line = mix(wall, sky.light, layer == 2 ? .45f : .21f);
        auto windows = mix(wall, sky.light, layer == 2 ? .66f : .34f);
        float w = width * .5f, h = 806 - y;
        const float point = x + w * .31f;
        p.rect(x - w, y, w * 2, h, stone, sky.edge);
        p.rect(point, y, w * .69f, h, wall, sky.edge);
        p.line({point, y}, {point, y + h * .56f}, w * .032f, wall);
        if (stage == 1) {
            // Foundry chimneys and banked orange furnaces.
            for (int k = 0; k < 4; ++k) {
                float offset = x - w * .92f + k * w * .5f;
                float length = w * (.9f + noise() * 3);
                p.rect(offset, y - length, w * .35f, length, stone, wall);
                p.rect(offset, y - length, w * .35f, 2, line, line);
                for (int r = 0; r < 2; ++r)
                    p.rect(offset, y - length + w * (.13f + .2f * r), w * .35f, 2, wall, wall);
            }
            p.rect(x - w * .82f, y + width * .47f, w * 1.64f, w * .48f, windows, stone);
            p.halo({x, y + width * .5f}, width * 1.3f, w * .45f, alpha(windows, .59f));
            for (int k = 0; k < 5; ++k)
                p.rect(x - w * .75f + k * w * .31f, y + w * .82f, .09f * w, .64f * w, stone, stone);
        } else {
            // Long tapered roofs and forked antennae mark the bastion.
            const auto peak = Point{x, y - w * (2.3f + noise() * 1.5f)};
            p.tri({x - w, y}, {point, y}, peak, stone, wall, stone);
            p.tri({point, y}, {x + w, y}, peak, wall, line, wall);
            p.taper(peak, {x, peak.y - w}, w * .098f, .6f, stone, line);
            p.line(peak, {point, y}, w * .043f, line);
            for (float side : {-1.f, 1.f})
                p.tri({x + w * side * .73f, y}, {x + w * side, y - w * 1.15f}, {x + w * side, y}, wall, stone,
                      stone);
            for (int k = 0; k < 3; ++k) {
                float dx = x - w * .58f + k * w * .49f;
                p.rect(dx, y + w * .54f, w * .072f, w * (1.85f - std::abs(k - 1) * .62f), windows, wall);
            }
        }
        for (int k = 0; k < 3; ++k) {
            float cy = y + w * (.10f + k * 2.4f);
            p.rect(x - w * 1.1f, cy, 2.2f * w, w * .2f, wall, stone);
            p.rect(x - w * 1.1f, cy, 2.2f * w, w * .035f, line, wall);
        }
        if (layer == 0)
            return;
        for (int k = 0; k < 14; ++k) {
            float px = x - w * .8f + (k % 4) * .46f * w;
            float py = y + w * (3 + (k / 4) * .44f);
            if (noise() > .36f)
                p.rect(px, py, 1.f + width * .025f, w * .14f, windows, wall);
        }
    }

    void spires(int layer) {
        const auto &p = paint;
        const int count = layer == 0 ? 19 : 10;
        for (int i = 0; i < count; ++i) {
            float x = i * 1280.f / (count - 1) + (noise() - .5f) * 46;
            float y = horizon + layer * 98 - 28 - noise() * 103;
            if (title)
                y += 107;
            float width = (10 + noise() * 39) * (1 + layer * .43f);
            tower(x, y, width, layer);
        }
        if (layer == 1) {
            // Suspension cables recede behind the nearest pair of pillars.
            for (float side : {-1.f, 1.f}) {
                float x = side == -1 ? 1228.f : 52.f;
                float y = title ? 339.f : 253.f;
                auto chain = [&](float t) { return Point{x + side * t * 588, y + 257 * t * (2 - t)}; };
                for (int i = 0; i < 25; ++i) {
                    Point a = chain(i * .04f);
                    p.line(a, chain((i + 1) * .04f), 3, sky.middle);
                    if (i % 2)
                        p.taper(a, {a.x, 753}, 2, .6f, sky.middle, alpha(sky.middle, 0));
                }
            }
        }
    }

    void basalt(float x, float y, float radius, float tilt) {
        const auto &p = paint;
        Point top{x, y}, root{x + tilt, y + radius * 4.8f};
        Point base{radius, 0};
        auto glint = mix(sky.light, sky.middle, .68f);
        p.tri(top, top - base + Point{0, radius * .44f}, root, glint, sky.middle, sky.edge);
        p.tri(top, top + base + Point{0, radius * .67f}, root, sky.middle, sky.edge, night);
        p.tri(top + base + Point{0, radius * .67f}, root, root + base * 2, sky.edge, night, night);
        p.tri(top - base + Point{0, radius * .44f}, root - base * 2, root, sky.middle, night, night);
        p.taper(top, root, 3, 1, mix(glint, sky.light, .54f), alpha(glint, 0));
        // Veins of magma follow the lit face of the column.
        Point vein = top + (root - top) * (.08f + noise() * .20f);
        const auto lava = mix(sky.light, sky.middle, .32f);
        p.halo(vein, .58f * radius, .67f * radius, alpha(sky.light, .15f), 10);
        for (int i = 0; i < 4; ++i) {
            const auto next = vein + Point{(i % 2 ? -.44f : .03f) * radius, (.1f + noise() * .41f) * radius};
            p.taper(vein, next, 2.8f - i * .58f, 1.8f - i * .4f, lava, glint);
            vein = next;
        }
    }

    void vault(Point center, float radius, float width) {
        const auto &p = paint;
        // Partially collapsed rows of vaulted windows in the drowned archive.
        const auto trim = mix(sky.light, sky.middle, .77f);
        for (int i = 0; i < 18; ++i) {
            float a = circle * (.5f + i / 36.f);
            if (i % 11 == 2 || i == 7)
                continue;
            p.arc(center, radius, a, .165f, width, sky.edge, 3);
            p.arc(center, radius + .41f * width, a, .165f, width * .16f, sky.middle, 3);
            p.arc(center, radius + .49f * width, a, .165f, 2, trim, 3);
            p.arc(center, radius - .25f * width, a, .165f, 2, sky.distant, 3);
        }
        for (float side : {-1.f, 1.f}) {
            float x = center.x + side * radius;
            p.rect(x - width / 2, center.y, width, 806 - center.y, sky.edge, night);
            p.rect(x - width / 2, center.y, width * .24f, 806 - center.y, sky.middle, sky.edge);
            p.rect(x - width * .68f, center.y, width * 1.36f, width * .25f, trim, sky.edge);
        }
    }

    void branch(Point a, float angle, float length, int depth, bool far) {
        const auto &p = paint;
        auto v = dir(angle);
        Point tip = a + v * length;
        Color bark = far ? sky.middle : sky.edge;
        Color bloom = mix(bark, sky.light, (far ? .13f : .36f) + noise() * .13f);
        float width = .14f * length;
        p.taper(a, tip, width, width * .60f, bark, bark);
        p.taper(a + v.normal() * width * .40f, tip + v.normal() * width * .25f, width * .18f, width * .10f,
                sky.middle, bloom);
        if (depth > 0) {
            branch(tip, angle - .20f - noise() * .53f, length * .68f, depth - 1, far);
            branch(tip, angle + .20f + noise() * .46f, length * .61f, depth - 1, far);
            return;
        }
        p.lozenge(tip, v, .46f * length, .17f * length, bloom, sky.middle);
        if (!far)
            p.halo(tip, length * .68f, length * .68f, alpha(bloom, .29f), 10);
    }

    void clouds(int layer) {
        auto &p = paint;
        float y = 375 + layer * 109.f;
        auto tint = layer == 0 ? sky.distant : layer == 1 ? sky.middle : sky.edge;
        for (int i = 0; i < 29; ++i) {
            float x = i * 54.f + noise() * 38 - 100;
            float radius = 56 + noise() * 68;
            Point c{x, y + 61 * std::sin(x * .007f - layer) + noise() * 41};
            p.disc(c, radius, tint, 16);
            p.arc(c, radius, 3.48f, .99f, 1.7f, mix(tint, sky.light, .12f), 6);
            p.rect(x - radius * .94f, c.y, radius * 1.88f, 243, tint, sky.edge);
        }
    }

    void compose() {
        auto &p = paint;
        skyLight();
        for (int layer = 0; layer < 3; ++layer) {
            if (stage == 5)
                clouds(layer);
            else {
                ridge(layer);
                if (stage < 2 && layer < 2)
                    spires(layer);
                if (stage == 4 && layer < 2)
                    for (int k = 0; k < 7; ++k) {
                        const float angle = -1.6f + .4f * noise();
                        branch({float(212 * k), horizon + 98 + 115 * layer}, angle, 59 + 57 * noise(), 3,
                               true);
                    }
            }
            if (layer < 2)
                p.halo({640, horizon + 60.f + layer * 166}, 1200, 118, alpha(sky.horizon, .44f));
        }
        if (stage == 3)
            for (int j = 0; j < 5; ++j)
                vault({115 + j * 260.f, 544 + 64 * wave(j * 1.8f)}, 130, 23);
        for (float side : {-1.f, 1.f}) {
            auto x = [side](float dist) { return side == 1 ? dist : 1280.f - dist; };
            switch (stage) {
            case 0:
            case 1:
                tower(x(128), title ? 552.f : 424.f, 51, 2);
                tower(x(52), title ? 388.f : 309.f, 90, 2);
                tower(x(8), title ? 475.f : 418.f, 84, 2);
                break;
            case 2:
                for (int k = 0; k < 7; ++k) {
                    float h = 198 + k * 71.f + noise() * 45;
                    float origin = x(noise() * 86.f + k * 19);
                    basalt(origin, h, 53 + noise() * 40, -100 * side);
                }
                break;
            case 3:
                vault({x(-42), 358}, 236, 61);
                vault({x(-103), 245}, 188, 76);
                break;
            case 4:
                branch({x(-89), 777}, side * .47f - 1.57f, 250, 5, false);
                branch({x(-50), -67}, 1.57f + side * -.42f, 166, 4, false);
                break;
            default:
                for (int j = 0; j < 8; ++j) {
                    Point c{x(noise() * 180), 160 + j * 82.f};
                    Point v = dir(-1.55f + side * .42f);
                    float r = 42 + noise() * 52;
                    p.lozenge(c, v, r, r * .22f, sky.distant, sky.edge);
                    p.line(c - v * .67f * r, c + v * .57f * r, 2, mix(sky.distant, sky.light, .18f));
                }
            }
        }
        // Near mist follows the ridge line.
        for (int i = 0; i < 15; ++i) {
            float x = i * 106.f - 100, y = 617 + 64 * std::sin(.008f * x) + 70 * noise();
            float w = 120 + 80 * noise();
            p.halo({x, y}, w, 14 + 47 * noise(), alpha(sky.horizon, .10f), 14);
        }
        // Leave headroom for luminous projectiles over the horizon.
        if (!title)
            p.halo({640, 356}, 887, 594, alpha(night, .53f), 48);
        p.rect(0, 0, 1280, 121, alpha(night, .68f), alpha(night, 0));
        p.rect(0, 590, 1280, 210, alpha(night, 0), alpha(night, .84f));
    }
};

inline std::vector<PactVertex> paintSky(int slot) {
    Draw d;
    const bool title = slot == 6;
    const int stage = title ? 0 : slot;
    constexpr Point suns[] = {{349, 176}, {915, 191}, {677, 184}, {122, 23},
                              {841, 268}, {552, 136}, titleCenter};
    Landscape scene{{d, -4},
                    {354301u + unsigned(slot) * 398317u},
                    skies[stage],
                    stage,
                    title,
                    suns[slot],
                    title ? 515.f : 342.f};
    scene.compose();
    return std::move(d.vertices);
}
inline void environment(Draw &d, int stage, bool title, float t) {
    // Build a small immutable backdrop per location. No sky meshes are
    // allocated on the immersive path and none are regenerated per frame.
    static const std::array<std::vector<PactVertex>, 7> cache{
        paintSky(0), paintSky(1), paintSky(2), paintSky(3), paintSky(4), paintSky(5), paintSky(6)};
    const auto &mesh = cache[title ? 6 : stage];
    d.vertices.insert(d.vertices.end(), mesh.begin(), mesh.end());
    if (d.lowEffects)
        return;
    Plane p{d, -3};
    Noise random{6529u + unsigned(stage)};
    Color c = skies[stage].light;
    int n = title ? 110 : 58;
    for (int k = 0; k < n; ++k) {
        float x = random() * 1340 - 30, y = random() * 860;
        float drift = .4f + random() * .8f;
        x += 30 * std::sin(t * .16f * drift + k);
        y = 830 - 860 * fract((y + t * (stage == 4 ? -11 : 14) * drift) / 860);
        float r = random() * 1.3f + .41f;
        float amount = .06f + wave(t * .86f + k * 3.4f) * (title ? .7f : .25f);
        if (stage == 4)
            p.lozenge({x, y}, dir(.7f * t + k), 3.f * r, 1.f * r, alpha(c, amount), alpha(c, 0));
        else if (stage == 3)
            p.ring({x, y}, 1.f + r, 1.f, alpha(c, amount), 8);
        else
            p.taper({x, y}, {x - 1, y + r * (stage == 2 ? 7.f : 3.f)}, r * 1.5f, .4f, alpha(c, amount),
                    alpha(c, 0));
    }
}
} // namespace art::flat
