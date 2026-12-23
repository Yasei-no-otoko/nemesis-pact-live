// Offline key art, rendered from the game's original models and lettering.
#include "../game/arena_effects.h"
#include "../game/arena_scenery.h"
#include "store_art_raster.h"
#include <iostream>
#include <string>
#include <string_view>

namespace {
using namespace art;
using namespace art::flat;
using store::Canvas;

// Positions are fractions of the individual canvas. Keep circles circular
// by working in a space of fixed height and a variable logical width.
struct Layout {
    const char *file;
    int width, height, aa;
    float sealX, sealY, radius;
    float pilotX, pilotY, pilotScale;
    float titleX, titleY, titleWidth;
};
constexpr Layout layouts[] = {
    {"steam-header", 920, 430, 4, .755f, .485f, .449f, .518f, .808f, 1.58f, .277f, .453f, .473f},
    {"steam-small", 462, 174, 6, .833f, .496f, .467f, 0, 0, 0, .331f, .493f, .602f},
    {"steam-main", 1232, 706, 4, .742f, .477f, .425f, .487f, .816f, 1.74f, .257f, .442f, .428f},
    {"steam-vertical", 748, 896, 4, .5f, .325f, .293f, .232f, .538f, 1.18f, .5f, .805f, .826f},
    {"steam-library-capsule", 600, 900, 4, .5f, .340f, .305f, .188f, .551f, 1.19f, .5f, .811f, .868f},
    {"steam-library-hero", 3840, 1240, 2, .532f, .500f, .570f, .366f, .776f, 2.05f, 0, 0, 0},
    {"steam-library-logo", 1280, 640, 3, 0, 0, 0, 0, 0, 0, .5f, .49f, .972f},
    {"google-play-feature", 1024, 500, 4, .711f, .486f, .399f, .488f, .759f, 1.41f,
     .285f, .454f, .334f},
};
constexpr float instant = 1.13f;
constexpr Color turquoise = rgb(72, 244, 224), midnight = rgb(6, 12, 34);

// One freeze-frame. Keep the complete 3D depth on both models but give the
// pilot a separate camera so it can approach the seal from a different angle.
struct Actors {
    Draw seal, pilot;

    Actors() {
        Draw title, environmentOnly;
        arena(title, nullptr, pact::Airframe::Vanguard, instant);
        environment(environmentOnly, 0, true, instant);
        if (environmentOnly.vertices.size() >= title.vertices.size())
            throw std::runtime_error("Title scene has no foreground");
        auto first = title.vertices.begin() + environmentOnly.vertices.size();
        // The engine starts the scout's geometry, below the astrolabe.
        auto scout = std::find_if(first, title.vertices.end(),
                                  [](const PactVertex &v) { return v.z == 112.f && v.y > 600; });
        if (scout == title.vertices.end() || (scout - first) % 3)
            throw std::runtime_error("Title scene changed. Check the scout and seal cameras.");
        seal.vertices.assign(first, scout);
        pilot.vertices.assign(scout, title.vertices.end());
    }

    static void place(Canvas &canvas, Draw actor, Point origin, Point at, float scale, Point turn) {
        for (auto &v : actor.vertices) {
            auto p = Point{v.x, v.y - .08f * v.z} - origin;
            auto q = at + (turn * p.x + turn.normal() * p.y) * scale;
            v.x = q.x;
            v.y = q.y;
        }
        canvas.paint(actor.vertices, true);
    }
};

void skyline(Plane p, float w, Point seal, float radius, bool portrait) {
    Noise random{9071};
    // Reuse the stage's architecture in three independently placed layers.
    Landscape city{p, {984658}, skies[0], 0, true, seal, 562};
    for (int layer = 0; layer < 3; ++layer) {
        float width = 32.f + layer * 32;
        for (float x = -6; x < w + width; x += .74f * width) {
            float distance = std::abs(x - seal.x) / radius;
            float clearing = std::max(0.f, 1.25f - distance);
            float base = (portrait ? 545.f : 637.f) + 79 * layer - 68 * random() + 129 * clearing +
                         32 * std::sin(x * .009f);
            city.tower(x, std::min(base, 798.f), width * (.45f + .66f * random()), layer);
        }
        p.halo({seal.x, 677.f + 55 * layer}, radius * 2.1f, 139, alpha(turquoise, .17f));
    }
    for (float side : {1.f, -1.f}) {
        const float edge = side == 1 ? 0 : w;
        city.tower(edge + side * 68, portrait ? 462.f : 615.f, 81, 2);
        city.tower(edge + side * 10, portrait ? 397.f : 512.f, 120, 2);
    }
    p.rect(0, 553, w, 247, alpha(midnight, 0), alpha(midnight, .93f));
}

void sky(Plane p, float w, Point seal, float radius, bool portrait) {
    Noise random{703543};
    const auto teal = rgb(15, 115, 131), frost = rgb(111, 239, 234);
    auto dim = alpha(turquoise, 0);
    p.rect(-1, -1, w + 2, 802, midnight, rgb(16, 64, 80));
    p.halo(seal, radius * 2.52f, radius * 2, alpha(teal, .92f), 72);
    p.halo({seal.x, seal.y + radius * .6f}, radius * 2.7f, radius * .81f,
           alpha(rgb(95, 199, 173), .74f), 64);
    p.halo({0, 40}, w * .75f, 430, rgb(24, 30, 60), 36);

    // Low bands of luminous gas. Soft edges are vertex-alpha gradients.
    for (int i = 0; i < 64; ++i) {
        float drift = random() * 2 - 1, phase = random() * circle;
        auto point = [&](float u) {
            return Point{w * u, 482 - 360 * u + 114 * std::sin(6 * u + phase * .23f) + drift * 253};
        };
        auto color = alpha(mix(rgb(45, 75, 145), frost, random()), .025f + random() * .08f);
        auto edge = alpha(color, 0);
        Point falloff{0, random() * 43 + 14};
        Point a = point(0);
        for (int j = 1; j <= 80; ++j) {
            Point b = point(j / 80.f);
            p.quad(a, b, b - falloff, a - falloff, color, color, edge, edge);
            p.quad(a, b, b + falloff, a + falloff, color, color, edge, edge);
            a = b;
        }
    }
    for (int i = 0; i < int(w * .7f); ++i) {
        Point at{random() * w, random() * 749};
        float size = random();
        auto c = mix(frost, pearl, random());
        p.disc(at, .46f + size * size * 1.42f, alpha(c, .22f + random() * .59f), 6);
        if (i % 37 == 0)
            p.spark(at, 5 + size * 16, alpha(c, .8f));
    }
    // Align the six bright rays with the Notary's pen nibs.
    for (int i = 0; i < 180; ++i) {
        float a = circle * random();
        Point u = dir(a);
        auto ray = alpha(i % 5 ? frost : gold, .063f + .26f * random());
        float len = radius * (.94f + 1.27f * random());
        float width = random() * random() * 52;
        p.taper(seal + u * (.65f * radius), seal + u * len, width, width * 2, ray, alpha(ray, 0));
    }
    p.halo(seal, radius * 1.38f, radius * 1.38f, frost, 96);
    p.halo(seal, radius * 1.15f, radius * 1.15f, rgb(247, 239, 184), 96);
    skyline(p, w, seal, radius, portrait);
    float disc = radius * .779f;
    p.disc(seal, disc, rgb(8, 34, 53), 192);
    p.halo(seal, disc, disc, alpha(teal, .63f), 80);
    p.ring(seal, disc, 3.1f, turquoise, 224);
    p.ring(seal, disc + 8, 1.55f, alpha(turquoise, .78f), 224);
    p.arc(seal, disc, 3.58f, 1.41f, 5.1f, pearl, 90);
    Point flare = seal + dir(3.97f) * disc;
    p.halo(flare, 115, 109, alpha(frost, .47f), 42);
    p.halo(flare, 189, 8, alpha(pearl, .57f), 36);
    p.spark(flare, 54, pearl);
    for (int k = 0; k < 6; ++k) {
        float angle = .22f + instant * .093f + k * circle / 6;
        Point axis = dir(angle);
        p.taper(seal + axis * radius * .78f, seal + axis * radius * 1.52f, 4, .45f,
                alpha(turquoise, .85f), dim);
        p.lozenge(seal + axis * radius * 1.1f, axis, radius * .060f, radius * .014f, pearl, gold);
        p.halo(seal + axis * disc, radius * .23f, radius * .23f, alpha(turquoise, .53f));
    }

}

void approach(Plane p, Point ship, Point heading, float scale, bool portrait) {
    auto side = heading.normal();
    p.halo(ship, 102 * scale, 102 * scale, alpha(night, .85f));
    for (float sign : {-1.f, 1.f}) {
        auto jet = ship + (side * (sign * 15.5f) - heading * 29) * scale;
        auto end = jet - heading * ((portrait ? 77 : 257) * scale);
        p.taper(jet, end, 47 * scale, 8, alpha(turquoise, .23f), alpha(turquoise, 0));
        p.taper(jet, end, 9 * scale, .55f, turquoise, alpha(turquoise, 0));
        p.taper(jet, end, 3 * scale, .44f, ivory, alpha(turquoise, 0));
        p.halo(jet, 31 * scale, 31 * scale, alpha(turquoise, .51f));
        for (int i = 1; i < (portrait ? 2 : 4); ++i) {
            auto mote = ship - heading * (scale * (20 + i * 40)) + side * (scale * sign * (20 + i * 6));
            p.taper(mote, mote - heading * (46 * scale), scale * 2, .45f, mint, alpha(mint, 0));
        }
    }
}

// A fan of actual hostile diamond shots brackets the pilot, leaving the
// center line clear. Keep the muzzle and flight path away from the title.
void volley(Plane p, Point seal, Point pilot, float radius, bool portrait) {
    auto back = normalized(pilot - seal);
    float bearing = std::atan2(back.y, back.x);
    for (int side : {-1, 1}) {
        if (portrait && side == -1)
            continue;
        for (int i = 0; i < 5; ++i) {
            Point u = dir(bearing + side * (.215f + .018f * i));
            Point pos = seal + u * (radius * (.84f + i * .173f));
            float r = radius * (.022f + .0045f * i);
            if (pos.x < r * 1.5f || pos.y > (portrait ? 454 : 776))
                continue;
            const auto ember = rgb(255, 134, 60);
            p.taper(pos, pos - u * (r * 6), r * 1.7f, 1, alpha(ember, .62f), alpha(ember, 0));
            p.halo(pos, r * 4, r * 4, alpha(ember, .39f));
            pact::Bullet shot;
            shot.shape = 1;
            shot.x = pos.x;
            shot.y = pos.y;
            shot.vx = u.x;
            shot.vy = u.y;
            shot.r = r;
            auto start = p.d.vertices.size();
            projectile(p.d, shot, false);
            for (auto j = start; j < p.d.vertices.size(); ++j) {
                auto &v = p.d.vertices[j];
                v.y -= .08f * v.z;
            }
        }
    }
}

// Emboss the actual Instrument Serif outlines. Fit ink, not advances, so
// serif margins and tracking cannot clip the edges of the standalone logo.
void lettering(Draw &d, std::string_view word, Point center, float width, float height, bool brassFace,
               bool thumbnail) {
    Draw outlines;
    outlines.text(0, 0, 1024, word, ivory, true, brassFace ? 78.f : 40.f);
    float left = 1.e6f, right = -left, top = left, bottom = right;
    for (auto &v : outlines.vertices) {
        left = std::min(left, v.x);
        right = std::max(right, v.x);
        top = std::min(top, v.y);
        bottom = std::max(bottom, v.y);
    }
    auto layer = [&](float dx, float dy, Color upper, Color lower) {
        for (auto v : outlines.vertices) {
            float fraction = (v.y - top) / (bottom - top);
            d.vertices.push_back({center.x + ((v.x - left) / (right - left) - .5f + dx) * width,
                                  center.y + (fraction - .5f + dy) * height, 0,
                                  mix(upper, lower, fraction)});
        }
    };
    const auto highlight = brassFace ? rgb(255, 243, 186) : rgb(255, 253, 232);
    const auto face = brassFace ? rgb(244, 177, 77) : rgb(231, 219, 178);
    const float spread = (thumbnail ? .020f : .008f) * height / width;
    for (float side : {-1.f, 1.f}) {
        layer(spread * 2.1f * side, .039f, night, night);
        layer(spread * 1.4f * side, .022f, rgb(123, 85, 43), rgb(96, 60, 23));
    }
    layer(0, -.009f, highlight, pearl);
    for (float side : {-1.f, 1.f})
        layer(spread * side, 0, highlight, face);
}

void wordmark(Draw &d, Point at, float width, bool thumbnail) {
    const float height = width * (thumbnail ? .206f : .208f);
    lettering(d, "NEMESIS", at - Point{0, height * .578f}, width, height, false, thumbnail);
    const Point base{at.x, at.y + height * .594f};
    lettering(d, "PACT", base, width * .644f, height * .98f, true, thumbnail);
    Plane p{d, 0};
    for (float sign : {-1.f, 1.f}) {
        Point u{sign, 0};
        auto tip = [&](float fraction) { return base + u * (width * fraction); };
        p.taper(tip(.350f), tip(.497f), width * .007f, .1f, pearl, gold);
        p.lozenge(tip(.362f), u, width * .016f, width * .011f, gold, pearl);
        if (!thumbnail) {
            p.lozenge(tip(.362f), u, width * .008f, width * .0055f, night, mint);
            for (float side : {-1.f, 1.f}) {
                Point offset{0, side * width * .009f};
                p.taper(tip(.381f) + offset, tip(.463f) + offset * .38f, width * .0021f, .5f, gold,
                        alpha(gold, .36f));
            }
        }
    }
}

void render(const Layout &l, const Actors &models, const std::filesystem::path &directory) {
    Canvas canvas(l.width, l.height, l.aa);
    const float w = 800.f * l.width / l.height;
    const Point seal{w * l.sealX, 800 * l.sealY};
    const Point pilot{w * l.pilotX, 800 * l.pilotY};
    const Point title{w * l.titleX, 800 * l.titleY};
    const float radius = l.radius * 800, titleWidth = l.titleWidth * w;
    const bool logo = !radius, portrait = l.height > l.width;
    if (!logo) {
        Draw scene;
        Plane p{scene, 0};
        sky(p, w, seal, radius, portrait);
        if (titleWidth) {
            p.halo(title, titleWidth * .955f, titleWidth * .714f, alpha(night, .93f), 56);
            p.halo(title, titleWidth * .689f, titleWidth * .452f, alpha(night, .87f), 48);
        } else {
            // Leave the lower-left Library logo placement clear.
            p.halo({107, 648}, w * .47f, 814, alpha(midnight, .93f), 54);
        }
        canvas.paint(scene.vertices);
        Actors::place(canvas, models.seal, titleCenter, seal, radius / 266, {1, 0});
        if (l.pilotScale) {
            Draw trail;
            Point heading = normalized(seal - pilot);
            approach({trail, 0}, pilot, heading, l.pilotScale, portrait);
            volley({trail, 0}, seal, pilot, radius, portrait);
            canvas.paint(trail.vertices);
            Actors::place(canvas, models.pilot, {titleCenter.x, 656 + 3 * std::sin(instant * 1.35f)},
                          pilot, l.pilotScale, heading.normal());
        }
    }
    if (titleWidth) {
        Draw type;
        wordmark(type, title, titleWidth, l.width < 500);
        canvas.paint(type.vertices);
    }
    canvas.save(directory / (std::string(l.file) + ".png"), logo);
    std::cout << l.file << " " << l.width << "x" << l.height << (logo ? " RGBA" : " RGB") << std::endl;
}

void proofs(const Actors &actors, const std::filesystem::path &directory) {
    // Direct low-resolution renders, independent of Steam's resize filter.
    for (auto l : layouts) {
        if (l.width != 462)
            continue;
        l.file = "proof-120";
        l.width = 120;
        l.height = 45;
        l.aa = 12;
        render(l, actors, directory);
        l.file = "proof-184";
        l.width = 184;
        l.height = 69;
        render(l, actors, directory);
    }
}
} // namespace

int wmain(int argc, wchar_t **argv) {
    bool preview = argc == 3 && std::wstring_view(argv[1]) == L"--proofs";
    if (argc != 3 || (!preview && std::wstring_view(argv[1]) != L"--out")) {
        std::cerr << "Usage: pact_store_art (--out | --proofs) <directory>\n";
        return 2;
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
        return 1;
    int status = 0;
    try {
        std::filesystem::path directory(argv[2]);
        std::filesystem::create_directories(directory);
        Actors actors;
        if (preview)
            proofs(actors, directory);
        else
            for (const auto &layout : layouts)
                render(layout, actors, directory);
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        status = 1;
    }
    CoUninitialize();
    return status;
}
