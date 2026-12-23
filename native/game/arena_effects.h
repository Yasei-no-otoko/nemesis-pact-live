#pragma once
#include "arena_paint.h"

namespace art::flat {
constexpr Color beam = rgb(255, 75, 179), beamTip = rgb(255, 218, 242);
constexpr Color friendly = rgb(95, 200, 241), returned = rgb(64, 248, 179);
constexpr Color danger = rgb(255, 81, 65), warning = rgb(255, 186, 46);

inline float distanceToEdge(Point a, Point u) {
    float length = 1600;
    if (std::abs(u.x) > .0001f)
        length = std::min(length, ((u.x > 0 ? pact::arenaWidth : 0.f) - a.x) / u.x);
    if (std::abs(u.y) > .0001f)
        length = std::min(length, ((u.y > 0 ? pact::arenaHeight : 0.f) - a.y) / u.y);
    return std::max(0.f, length);
}
inline void dashed(const Plane &p, Point origin, Point u, float start, float end, float thickness,
                   float stride, float offset, Color c) {
    for (float pos = start + offset - stride; pos < end; pos += stride) {
        float head = std::min(end, pos + stride * .56f);
        float tail = std::max(start, pos);
        if (head > tail)
            p.line(origin + u * tail, origin + u * head, thickness, c);
    }
}

inline void sanctuary(Draw &d, const pact::Zone &zone, bool inside, float t) {
    const Point c{zone.x, zone.y};
    const float r = zone.r;
    Plane p{d, -1};
    const Color edge = inside ? rgb(220, 255, 244) : rgb(99, 229, 192);
    const Color fill = rgb(20, 133, 115);
    p.disc(c, r, alpha(fill, inside ? .41f : .26f), 68);
    p.ring(c, r, 6, alpha(night, .74f), 68);
    p.ring(c, r, 3, edge, 68);
    for (int i = 0; i < 6; ++i) {
        float a = i * circle / 6;
        Point u = dir(a);
        p.arc(c, r - 7, a + .13f, .79f, 1.7f, alpha(edge, inside ? .83f : .55f), 12);
        p.lozenge(c + u * r, u, 7, 5, edge, fill);
        p.lozenge(c + u * (r - 11), u, 4, 2, mint, fill);
        if (!d.lowEffects) {
            Point v = dir(a + t * .16f);
            p.line(c + v * (r * .57f), c + dir(a + t * .16f + 2 * circle / 6) * (r * .57f), 1.6f,
                   alpha(mint, .12f));
        }
    }
    if (!d.lowEffects) {
        p.halo(c, r * .92f, r * .92f, alpha(edge, inside ? .21f : .1f), 24);
        const auto f = fract(t * .45f);
        p.ring(c, r - 1 - f * 25, 2, alpha(edge, .28f * (1 - f)), 48);
    }
}

inline void arrival(Draw &d, const pact::Enemy &e) {
    auto t = std::clamp(1 - e.spawn / .8f, 0.f, 1.f);
    Point c{e.x, e.y};
    Plane p{d, 2};
    float r = e.r + (1 - t) * 29;
    p.ring(c, e.r, 1.4f, alpha(red, .52f), 24);
    p.halo(c, r, r, alpha(red, .29f), 12);
    for (int i = 0; i < 4; ++i) {
        auto a = i * circle * .25f + (d.lowEffects ? 0 : t);
        auto u = dir(a);
        p.arc(c, r, a - .49f, .98f, 2.5f, red, 6);
        p.tri(c + u * (r - 8), c + u * r - u.normal() * 5, c + u * r + u.normal() * 5, red);
    }
}

inline void minionLight(Draw &d, const pact::Enemy &e, float heading) {
    constexpr Color signal[] = {danger, warning, jewel[1], beam, danger, jewel[1], jewel[4], jewel[3]};
    Point c{e.x, e.y};
    Plane ground{d, 1}, p{d, 53};
    const auto lamp = signal[int(e.type)];
    ground.halo(c + Point{3, 8}, e.r * 1.6f, e.r * 1.25f, alpha(night, .86f), 10);
    float charge = std::clamp(1 - e.fire / .50f, 0.f, 1.f);
    if (!d.lowEffects)
        p.halo(c, 21, 21, alpha(lamp, .25f + .42f * charge), 12);
    auto hot = mix(lamp, pearl, .62f + .28f * charge);
    if (e.type == pact::Type::Chaser || e.type == pact::Type::Lancer) {
        Point u = dir(heading), v = u.normal();
        for (float side : {-1.f, 1.f}) {
            auto tip = c - u * 12 + v * side * 12;
            p.taper(tip, c + u * 19, 2, 1, lamp, pearl);
            p.taper(tip, tip - u * 13, 4.2f, 1, lamp, alpha(lamp, 0));
        }
        p.lozenge(c, u, 6, 3, hot, lamp);
    } else {
        int n = e.type == pact::Type::Prism || e.type == pact::Type::Carrier || e.type == pact::Type::Harrier
                    ? 3
                    : 4;
        for (int i = 0; i < n; ++i) {
            Point u = dir(heading + i * circle / n);
            p.taper(c + u * (e.r * .6f), c + u * e.r, 3.6f, 1.4f, lamp, hot);
        }
        p.lozenge(c, dir(heading), 6, 4.5f, hot, lamp);
    }
    if (e.hit > 0 && !d.lowEffects)
        p.spark(c, 22 * std::clamp(e.hit / .07f, 0.f, 1.f), pearl, heading + .6f);
}

// The Notary first paints a sight on its moving hull, then leaves a
// stationary emitter behind. Both warnings bracket the actual beam width.
inline void laserWarning(Draw &d, Point c, Point u, float width, float untilShot, bool onHull, bool ceasefire,
                         float t) {
    Plane p{d, 108};
    float end = distanceToEdge(c, u), start = onHull ? 35.f : 0.f;
    const auto color = ceasefire ? muted : beam;
    float charge = std::clamp(1 - untilShot, 0.f, 1.f);
    float step = d.lowEffects || ceasefire ? 0 : fract(t * 1.45f) * 24;
    for (float sign : {-1.f, 1.f}) {
        auto edge = c + u.normal() * (.5f * sign * width);
        dashed(p, edge, u, start, end, 1.65f, 24, step, alpha(color, .57f));
    }
    dashed(p, c, u, start, end, 5.8f, 24, step, alpha(night, .82f));
    dashed(p, c, u, start, end, 2.4f + charge, 24, step, mix(color, ivory, charge * .54f));
    if (onHull)
        p.ring(c, 30 + 14 * (1 - charge), 3.2f, color, 32);
    else {
        p.ring(c, 8 + (1 - charge) * 14, 2.2f, color, 20);
        p.lozenge(c, u, 8, 7, ivory, color);
    }
}

inline void tell(Draw &d, const pact::Enemy &e, float t) {
    if (e.stun > 0)
        return;
    Plane p{d, 106};
    const Point c{e.x, e.y};
    if (e.type == pact::Type::Lancer && e.locked && e.charge <= 0) {
        // Lancers commit to the pilot's earlier position for a .6 s charge.
        Point v = normalized(Point{e.tx, e.ty} - c);
        float end = std::min(450.f * .6f, distanceToEdge(c, v));
        dashed(p, c, v, 22, end, 2.3f, 16, 0, alpha(red, .87f));
        p.lozenge(c + v * end, v, 9, 5, red, danger);
    }
    if (e.tell == pact::Tell::None)
        return;
    if (e.tell == pact::Tell::Ring) {
        // The safe opening is centred on tellAngle in Simulation::ring.
        const float f = std::clamp(1 - e.tellTime / .75f, 0.f, 1.f);
        const float r = 87 + f * 27;
        for (int i = 1; i < 20; ++i)
            p.arc(c, r, e.tellAngle + i * circle / 20 - .095f, .19f, 2.4f + f, amber, 4);
        for (float side : {-1.f, 1.f}) {
            Point v = dir(e.tellAngle + side * .19f);
            p.taper(c + v * (r - 6), c + v * (r + 13), 3, 1.8f, amber, pearl);
        }
        return;
    }
    if (e.tell == pact::Tell::Fan) {
        const int half = pact::fanHalfCount(e.phase);
        float progress = std::clamp(1 - e.tellTime / .75f, 0.f, 1.f);
        for (int i = -half; i <= half; ++i) {
            Point u = dir(e.tellAngle + i * pact::fanStep);
            const bool edge = std::abs(i) == half;
            const float length = std::min(distanceToEdge(c, u), edge ? 520.f : 252.f);
            if (edge)
                p.taper(c + u * 92, c + u * length, 4.5f, 1.7f, amber, alpha(amber, .36f));
            else
                p.taper(c + u * 90, c + u * length, 2, 1, alpha(amber, .74f), alpha(amber, 0));
            p.lozenge(c + u * (107 + progress * 34), u, 7, 3.6f, pearl, amber);
        }
        return;
    }
    laserWarning(d, c, dir(e.tellAngle), pact::firstLaserWidth(e.phase), e.tellTime + pact::laserArmDelay,
                 true, false, t);
}

inline void laser(Draw &d, const pact::Laser &l, bool ceasefire, float t) {
    Point c{l.x, l.y}, u = dir(l.angle);
    if (!l.active || ceasefire) {
        laserWarning(d, c, u, l.width, l.time, false, ceasefire, t);
        return;
    }
    Plane p{d, 108};
    Point end = c + u * distanceToEdge(c, u);
    if (!d.lowEffects) {
        p.line(c, end, l.width + 12, alpha(beam, .19f));
        p.halo(c, 31, 31, alpha(beam, .65f));
    }
    p.line(c, end, l.width, beam);
    p.line(c, end, l.width * .63f, rgb(255, 151, 217));
    p.line(c, end, l.width * .29f, beamTip);
    p.spark(c, l.width * 1.2f, ivory, l.angle);
}

inline void engine(Draw &d, const pact::Pilot &pilot, pact::Airframe kit, float t, float s = 1) {
    Plane p{d, 112};
    Point c{pilot.x, pilot.y}, u = dir(pilot.angle), v = u.normal();
    const auto hue = kit == pact::Airframe::Wraith ? jewel[1] : kit == pact::Airframe::Bastion ? amber : mint;
    const float speed = std::min(1.f, std::hypot(pilot.vx, pilot.vy) / 310);
    float trail = d.lowEffects ? 19.f : 15 + speed * 16 + 2 * wave(t * 22);
    p.halo(c + Point{2, 8} * s, 35 * s, 33 * s, alpha(night, .77f), 16);
    for (float side : {-1.f, 1.f}) {
        Point start = c + (v * (10 * side) - u * 19) * s;
        Point end = start - u * (trail * s);
        if (!d.lowEffects)
            p.halo(start, 14 * s, 13 * s, alpha(hue, .35f), 12);
        p.taper(start, end - u * (5 * s), 9 * s, .7f, hue, alpha(hue, 0));
        p.taper(start, end, 4.6f * s, .45f, ivory, alpha(hue, .69f));
    }
    if (pilot.dash > 0) {
        Point travel = dir(pilot.dashAngle);
        float length = d.lowEffects ? 45.f : 104.f;
        for (float side : {-1.f, 1.f}) {
            auto source = c + travel.normal() * (side * 16);
            p.taper(source, source - travel * length, 6, .3f, hue, alpha(hue, 0));
        }
        p.halo(c, 33, 33, alpha(hue, .32f));
    }
}
inline void airframe(Draw &d, const pact::Pilot &pilot, pact::Airframe kit, float s = 1) {
    Plane p{d, 179};
    Point c{pilot.x, pilot.y}, u = dir(pilot.angle), v = u.normal();
    auto at = [&](float x, float y) { return c + (u * x + v * y) * s; };
    const auto fin = kit == pact::Airframe::Wraith ? jewel[1] : kit == pact::Airframe::Bastion ? gold : mint;
    const auto trim = mix(friendly, night, .60f);
    for (float side : {-1.f, 1.f}) {
        auto pylon = kit == pact::Airframe::Bastion ? 22.f : 18.f;
        auto sweep = kit == pact::Airframe::Wraith ? 5.f : 0.f;
        Point nose = at(23, 0), wing = at(-12 - sweep, side * pylon);
        p.tri(nose, at(-9, side * 10), at(4, side * 2), ivory, trim, pearl);
        p.tri(at(0, side * 8), wing, at(-14, side * 8), trim, fin, night);
        p.taper(nose, at(-14, side * 6), s, 1.8f * s, ivory, trim);
        p.taper(wing, at(5, side * (pylon - 2)), 3.1f * s, 1.f * s, fin, pearl);
        p.taper(at(-12, side * 10), at(-18, side * 10), 4.f * s, 4.f * s, trim, fin);
    }
    p.lozenge(c, u, 11 * s, 5 * s, trim, night);
    if (s > 1) {
        p.lozenge(at(1, 0), u, 8 * s, 3 * s, mint, trim);
        p.line(at(5, 0), at(2, -2), 1.1f * s, pearl);
    }
}

inline void pilotMarker(Draw &d, const pact::Pilot &pilot, float perfect, float t) {
    Plane p{d, 201};
    Point c{pilot.x, pilot.y};
    if (pilot.inv > 0 || pilot.dash > 0) {
        for (int i = 0; i < 4; ++i)
            p.arc(c, 28, i * circle / 4 + (d.lowEffects ? 0 : t * 1.7f), .85f, 2.6f, mint, 8);
    }
    if (pilot.parry > 0) {
        const float r = pact::parryRadius;
        const auto color = perfect > 0 ? pearl : mint;
        p.disc(c, r, alpha(returned, .07f), 52);
        p.ring(c, r, 6.3f, alpha(night, .66f), 68);
        p.ring(c, r, 3.3f, color, 68);
        for (int i = 0; i < 16; ++i) {
            Point u = dir(i * circle / 16);
            p.line(c + u * (r - 2), c + u * (r - (i % 4 ? 6 : 12)), 2, color);
        }
    }
    if (perfect > 0 && !d.lowEffects) {
        float f = std::clamp(perfect / .24f, 0.f, 1.f);
        for (int i = 0; i < 6; ++i)
            p.arc(c, pact::parryRadius + 23 * (1 - f), i * circle / 6, .84f, 2.8f * f, alpha(pearl, f), 12);
    }
    // Preserve the exact collision radius; a dark outline isolates the dot
    // even against a bright hull, the sanctuary or a reflected pellet.
    Plane front{d, 234};
    front.disc(c, pact::pilotRadius + 2.1f, night, 18);
    front.disc(c, pact::pilotRadius, rgb(252, 255, 253), 18);
}

inline void projectile(Draw &d, const pact::Bullet &b, bool ceasefire) {
    Point c{b.x, b.y}, u = normalized({b.vx, b.vy});
    if (!b.hostile) {
        Plane p{d, b.reflected ? 209.f : 0.f};
        float trail = (b.reflected ? 35.f : 16.f) * (d.lowEffects ? .63f : 1.f);
        // A homing rail can orbit a target it has already pierced.
        bool spent = !b.reflected && b.homing && !b.hitIds.empty();
        float opacity = b.reflected ? 1.f : spent ? .22f : b.ghost ? .39f : .73f;
        auto color = alpha(b.reflected ? returned : friendly, opacity);
        if (!spent)
            p.taper(c, c - u * trail, b.r * 1.48f, .5f, color, alpha(color, 0));
        p.lozenge(c, u, b.r + 2, b.r, alpha(ivory, opacity), color);
        if (b.reflected) {
            p.taper(c + u * 3, c - u * 19, 3.4f, .6f, pearl, returned);
            if (!d.lowEffects)
                p.halo(c, 14, 14, alpha(returned, .42f), 10);
        }
        return;
    }
    // These two enemy pellet shapes can both be returned. The bright
    // coloured body ends at b.r; the tail is deliberately much dimmer.
    Plane shadow{d, 211}, p{d, 215};
    Color rim = b.shape ? warning : danger;
    // Frozen bullets still hurt on contact. Only their motion trails stop.
    if (!ceasefire && !d.lowEffects) {
        shadow.taper(c, c - u * (b.r * 3.2f), b.r * 1.53f, .55f, alpha(rim, .61f), alpha(rim, 0));
        shadow.halo(c, b.r * 2.3f, b.r * 2.3f, alpha(rim, .31f), 8);
    }
    if (b.shape) {
        // Square-cut, aligned to the direction of travel.
        shadow.lozenge(c, u, b.r + 2, b.r + 2, night, night);
        p.lozenge(c, u, b.r, b.r, rim, amber);
        p.lozenge(c, u, b.r * .57f, b.r * .50f, pearl, ivory);
    } else {
        shadow.disc(c, b.r + 1.3f, alpha(night, .76f), 8);
        p.disc(c, b.r, rim, 10);
        p.disc(c, b.r * .46f, ivory, 7);
    }
}

inline void bursts(Draw &d, const pact::Simulation &w) {
    using pact::Effect;
    Plane p{d, 127};
    for (const auto &event : w.bursts) {
        if (!event.serial)
            continue;
        float age = w.time - event.time;
        auto effect = event.effect;
        bool nova = effect == Effect::Nova, broken = effect == Effect::Breach;
        bool hurt = effect == Effect::Hurt, kill = effect == Effect::Kill;
        bool perfect = effect == Effect::Perfect;
        float duration = nova || broken ? .65f : kill ? .43f : .28f;
        if (age < 0 || age >= duration)
            continue;
        Point c{event.x, event.y};
        float progress = age / duration, fade = 1 - progress;
        float eased = 1 - fade * fade;
        Color tint = nova ? friendly : broken ? amber : hurt ? danger : kill ? gold : perfect ? pearl : mint;
        if (d.lowEffects) {
            p.ring(c, 13 + 17 * progress, 2, alpha(tint, .58f * fade), 18);
            continue;
        }
        if (nova || broken) {
            // Only the rippling wavefront travels over the play area.
            // A nova clears hostile fire, a breach splits the brass seal.
            float r = 25 + eased * (broken ? 193 : 792);
            int pieces = broken ? 7 : 12;
            for (int i = 0; i < pieces; ++i) {
                float a = i * circle / pieces;
                float size = broken ? r * (.62f + .38f * wave(i * 2.3f)) : r;
                p.arc(c, size, a, (circle - (broken ? 2.2f : .08f)) / pieces, 2 + 6 * fade,
                      alpha(tint, fade * .87f), 14);
            }
        }
        float extent = kill ? 62.f : nova || broken ? 126.f : 39.f;
        int count = kill || broken || nova ? 13 : 7;
        Noise scatter{event.serial * 2467u};
        for (int i = 0; i < count; ++i) {
            float angle = circle * (i + scatter() * .83f) / count;
            auto u = dir(angle);
            Point pos = c + u * (eased * extent * (.37f + .63f * scatter()));
            if (kill || broken) {
                pos.y += progress * progress * 44;
                p.lozenge(pos, dir(angle + progress * 4), (3 + scatter() * 7) * fade, 3 * fade,
                          alpha(tint, fade), alpha(night, fade));
            } else
                p.taper(pos, pos - u * (15 * fade), 1, 3.3f * fade, alpha(pearl, fade), alpha(tint, 0));
        }
        p.halo(c, extent * .78f, extent * .78f, alpha(tint, fade * fade * .46f), 16);
        p.spark(c, extent * .70f * fade, alpha(mix(tint, ivory, .8f), fade), .55f);
    }
}
} // namespace art::flat
