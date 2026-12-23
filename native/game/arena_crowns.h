#pragma once
#include "arena_paint.h"

namespace art::flat {
constexpr int crownFacets[]{6, 8, 3, 6, 4, 8};
// The visible housing sits above the moving hull. Each crown exposes a
// different firing mechanism. Its motion is driven by simulation timers.
struct Crown {
    Draw &draw;
    const pact::Enemy &e;
    int stage;
    float clock, s;
    bool title;
    Point c{e.x, e.y};
    Color light = jewel[stage];
    Plane p{draw, title ? 218.f : 102.f};

    void backing() {
        Plane base{draw, 0};
        base.halo(c + Point{5, 11} * s, 138 * s, 97 * s, alpha(night, .93f), 26);
        base.halo(c, 127 * s, 129 * s, alpha(light, title ? .29f : .15f), 28);
        if (!title)
            return;
        // A brass astrolabe sits behind the seal. Its major divisions
        // line up with the six rotating pen nibs on the inner dial.
        const auto brassShade = rgb(93, 71, 51);
        for (float r : {241.f, 251.f, 266.f})
            base.ring(c, r, r == 251 ? 2.f : 1.5f, alpha(gold, r == 251 ? .81f : .51f), 168);
        base.ring(c, 183, 1.6f, alpha(gold, .54f), 128);
        base.disc(c, 172, alpha(night, .44f), 96);
        for (int i = 0; i < 120; ++i) {
            Point u = dir(i * circle / 120);
            float r = i % 10 == 0 ? 230.f : i % 5 == 0 ? 241.f : 249.f;
            base.line(c + u * r, c + u * 259, i % 5 == 0 ? 2.4f : 1.4f, i % 5 ? gold : pearl);
            if (i % 10 == 0) {
                base.lozenge(c + u * 266, u, 13, 5, pearl, brassShade);
                base.lozenge(c + u * 266, u, 7, 2.5f, night, gold);
            }
        }
        for (int i = 0; i < 6; ++i) {
            float a = i * circle / 6 + e.rot;
            base.arc(c, 158, a + .12f, .78f, 3, alpha(gold, .76f), 18);
            base.arc(c, 171, a + .27f, .51f, 1.7f, gold, 14);
            for (float sign : {-1.f, 1.f}) {
                auto v = dir(a + sign * .27f);
                base.line(c + v * 144, c + v * 171, 2.4f, gold);
            }
            auto v = dir(a + circle / 12);
            base.lozenge(c + v * 202, v, 21, 7, gold, brassShade);
            base.lozenge(c + v * 202, v, 11, 3, mint, night);
        }
    }
    void crownJewel() {
        const int sides = crownFacets[stage];
        const float angle = e.rot * -.32f - circle * .25f;
        auto metal = stage == 0 || stage == 2 ? gold : mix(light, ivory, .52f);
        auto bright = mix(light, ivory, .62f), dark = mix(night, light, .28f);
        float radius = (stage == 0 ? 18.f : 16.f) * s;
        for (int i = 0; i < sides; ++i) {
            float a = angle + i * circle / sides;
            Point v = dir(a), w = dir(a + circle / sides);
            auto rim = mix(metal, pearl, wave(a + .5f));
            p.quad(c + v * (31 * s), c + w * (31 * s), c + w * (25 * s), c + v * (25 * s),
                   mix(night, metal, .60f), night, rim, metal);
            p.line(c + v * (30 * s), c + w * (30 * s), 1.2f * s, metal);
            p.line(c + v * (22 * s), c + w * (22 * s), 1.35f * s, light);
            auto center = c - Point{2.5f, 3.3f} * s;
            auto cut = c + (v + w) * (.35f * radius);
            float strength = wave(2 * a + clock * .76f);
            auto edge = mix(dark, light, strength);
            p.tri(c + v * radius, c + w * radius, cut, edge, bright, dark);
            p.tri(c + v * radius, cut, center, edge, light, bright);
            p.tri(c + w * radius, cut, center, dark, edge, light);
        }
        p.halo(c, 33 * s, 32 * s, alpha(light, .31f));
        p.spark(c - Point{4, 5} * s, (title ? 13.f : 8.f) * s, pearl);
        if (!draw.lowEffects) {
            const auto intensity = .12f + .19f * wave(clock * 2.3f);
            p.halo(c, 47 * s, 3 * s, alpha(light, intensity));
            p.halo(c, 13 * s, 13 * s, alpha(ivory, intensity));
        }
    }
    void notary(float previewOpen) {
        const auto lacquer = rgb(17, 45, 53), warm = rgb(133, 79, 32);
        const bool fan = e.tell == pact::Tell::Fan;
        const float open = fan ? std::clamp(1 - e.tellTime / .75f, 0.f, 1.f) : previewOpen;
        for (int i = 0; i < 6; ++i) {
            auto a = e.rot + i * circle / 6;
            Point u = dir(a), v = u.normal();
            auto at = [&](float along, float across) { return c + (u * along + v * across) * s; };
            float reach = 104 + 7 * open;
            auto gild = mix(gold, pearl, wave(a + .8f));
            for (float sign : {-1.f, 1.f}) {
                // Each pen opens two razor-slotted wings as a volley charges.
                float w = (13 + 7 * open) * sign;
                Point base = at(41, 0), stem = at(61, w), shoulder = at(48, w);
                Point tip = at(reach, 0);
                p.quad(base, shoulder, stem, tip, night, mix(lacquer, gild, .42f), lacquer, night);
                p.tri(base, stem, tip, night, mix(lacquer, mint, sign < 0 ? .32f : .08f), lacquer);
                p.taper(shoulder, stem, 1.15f * s, 2.2f * s, warm, gild);
                p.taper(stem, tip, 2.2f * s, .52f * s, gild, warm);
                p.taper(at(35, sign * 4), at(46, sign * 11), 3.f * s, 4.3f * s, warm, gild);
                p.taper(at(59, sign * 8), at(83, sign * 2.5f), 1.6f * s, .5f * s, gild, light);
                p.taper(at(57, sign * 3), at(97, 0), 3.6f * s, .7f * s, sign < 0 ? pearl : gold, warm);
                if (title)
                    for (int j = 0; j < 4; ++j)
                        p.line(at(47 + 2.6f * j, sign * (4 + j)), at(49 + 2.6f * j, sign * (6 + j)), .87f * s,
                               gold);
            }
            // Mouth of the nib, contact jewel and floating index.
            p.disc(at(54, 0), 4.6f * s, warm, 12);
            p.disc(at(54, 0), 3.8f * s, pearl, 12);
            p.disc(at(54, 0), 2.2f * s, lacquer, 12);
            p.lozenge(at(reach, 0), u, 5.8f * s, 2.8f * s, mint, light);
            if (!draw.lowEffects) {
                p.halo(at(reach, 0), 12 * s, 12 * s, alpha(light, .42f), 12);
                if (title)
                    p.spark(at(reach, 0), 8 * s, ivory, a + .44f);
            }
            p.arc(c, 35 * s, a + .2f, .66f, 2.2f * s, gild, 12);
            p.arc(c, 40 * s, a + .35f, .36f, 1.6f * s, mint, 7);
            p.lozenge(c + dir(a + circle / 12) * (46 * s), v, 4.6f * s, 2.4f * s, gold, pearl);
        }
        // Outer nibs mark the two actual edge rays, including the third phase.
        if (fan) {
            for (int sign : {-1, 1}) {
                Point u = dir(e.tellAngle + sign * pact::fanHalfCount(e.phase) * pact::fanStep);
                p.lozenge(c + u * 76, u, 17 + 9 * open, 6, amber, warm);
                p.taper(c + u * 59, c + u * 89, 3, 1, pearl, amber);
            }
        }
    }
    void choir() {
        for (int i = 0; i < 8; ++i) {
            float a = e.rot * 1.7f + i * circle / 8;
            auto u = dir(a), v = u.normal();
            float crest = wave(clock * 4 - i * circle / 8);
            float end = (i % 2 ? 63.f : 73.f) + 11 * crest;
            auto lamp = mix(light, pearl, crest * .78f);
            p.taper(c + u * 30, c + u * end, 9, 14, night, lamp);
            for (float side : {-1.f, 1.f}) {
                auto q = v * side;
                p.taper(c + u * 36 + q * 3, c + u * end + q * 7, 1.5f, 2, gold, ivory);
                p.taper(c + u * end + q * 6, c + u * (end + 8), 3, 1.5f, lamp, ivory);
            }
            p.taper(c + u * 43, c + u * end, 3, 6, light, night);
            p.taper(c + u * (end - 4), c + u * (end + 4), 4, 1, lamp, ivory);
            p.arc(c, end + 14, a - .15f, .3f, 2, alpha(lamp, .83f), 5);
            if (!draw.lowEffects)
                p.halo(c + u * end, 20, 20, alpha(light, crest * .45f), 12);
        }
    }
    void sovereign() {
        // Three crown points index the three later beam emitters.
        for (int i = -1; i <= 1; ++i) {
            float extension = std::clamp(1 - e.special / 1.1f, 0.f, 1.f);
            auto u = dir(i * .84f - circle / 4);
            auto v = u.normal();
            auto tip = c + u * ((i ? 83.f : 101.f) + 8 * extension);
            auto middle = c + u * 54;
            for (float sign : {-1.f, 1.f}) {
                p.tri(c + u * 24, middle + v * (sign * 13), tip, gold, rgb(140, 68, 40),
                      sign == 1 ? gold : pearl);
                p.taper(middle + v * (sign * 13), tip, 3.4f, 1, pearl, gold);
                p.taper(c + u * 27, middle + v * (sign * 13), 2, 3.4f, gold, ivory);
            }
            p.lozenge(middle, u, 23, 6, night, amber);
            p.lozenge(middle, u, 14, 3, pearl, light);
            p.spark(tip, 9 + 5 * extension, pearl);
        }
    }
    void leviathan() {
        // Dorsal fins steer with the sinusoidal offset of the fan attack.
        float sweep = std::sin(e.age) * .32f;
        for (int i = -3; i <= 3; ++i) {
            if (!i)
                continue;
            auto u = dir(e.rot), v = u.normal();
            float dist = std::abs(i);
            Point root = c + u * (i * 19.f) + v * (i * 4.f);
            Point edge = root + u * (i * 17.f) - v * ((4 - dist) * 15 + sweep * i * 19);
            Point rear = root + v * (26 - dist * 4.f);
            auto shade = mix(night, light, .48f);
            p.tri(root, edge, rear, light, ivory, shade);
            p.tri(root + u * (i * 8.f), edge, rear, shade, light, night);
            p.taper(rear, edge, 2.5f, 1.f, gold, ivory);
            p.line(root, edge, 1.4f, mint);
        }
        for (float side : {-1.f, 1.f}) {
            Point ray = dir(circle / 4 + sweep + side * .35f);
            p.lozenge(c + ray * 41, ray, 22, 6, light, night);
        }
    }
    void weaver(float previewOpen) {
        for (int i = 0; i < 4; ++i) {
            auto u = dir(e.rot * 1.5f + i * circle / 4);
            auto v = u.normal();
            Point socket = c + u * (60 + 12 * previewOpen);
            auto shadow = mix(night, light, .32f);
            for (float sign : {-1.f, 1.f}) {
                auto prong = socket + v * (sign * (18 + 6 * previewOpen));
                p.taper(c + u * 22, prong, 3, 1, gold, light);
                p.taper(prong, socket + u * 34, 1.5f, .8f, ivory, light);
            }
            p.lozenge(socket, u, 29, 13, light, shadow);
            p.lozenge(socket, u, 21, 8, ivory, light);
            p.line(socket - u * 10, socket + u * 26, 1.8f, pearl);
            p.arc(c, 39, e.rot * 1.5f + i * circle / 4 + .22f, 1.12f, 2.8f, gold, 16);
            if (!draw.lowEffects)
                p.halo(socket, 25, 25, alpha(light, .46f), 12);
        }
    }
    void unwritten() {
        auto open = std::clamp(1 - e.fire / .75f, 0.f, 1.f);
        for (int i = 0; i < 8; ++i) {
            float a = e.rot + i * circle / 8;
            auto u = dir(a), v = u.normal();
            Point root = c + u * 32, tip = c + u * (96 + open * 14) + v * (26 - open * 26);
            Point shaft = normalized(tip - root);
            auto run = tip - root;
            for (int k = 0; k < 5; ++k) {
                float base = .1f + k * .152f;
                Point vane = root + run * base;
                float w = 12.f - k * 1.4f;
                auto blue = mix(light, rgb(68, 84, 132), .22f * k);
                p.taper(vane, vane + shaft * 19 - shaft.normal() * w, 8, .5f, light, blue);
                p.taper(vane, vane + shaft * 20 + shaft.normal() * w, 7, .5f, blue, ivory);
            }
            p.taper(root, tip, 2.8f, 1, gold, pearl);
            p.lozenge(tip, shaft, 5, 3, ivory, gold);
        }
    }
    void drawCrown(float previewOpen = 0) {
        switch (stage) {
        case 0:
            notary(previewOpen);
            break;
        case 1:
            choir();
            break;
        case 2:
            sovereign();
            break;
        case 3:
            leviathan();
            break;
        case 4:
            weaver(previewOpen);
            break;
        case 5:
            unwritten();
            break;
        }
        crownJewel();
        if (!draw.lowEffects && !title && e.hit > 0)
            p.halo(c, 58, 58, alpha(pearl, std::clamp(e.hit * 1.5f, 0.f, .095f)));
    }
};
} // namespace art::flat
