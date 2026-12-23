#include "simulation.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace pact {
namespace {
struct Vector {
    float x, y;
};
Vector bounded(float x, float y) {
    const float d = std::hypot(x, y);
    return d > 1 ? Vector{x / d, y / d} : Vector{x, y};
}
bool laserThreat(const Laser &l, const Pilot &p) {
    const float dx = std::cos(l.angle), dy = std::sin(l.angle);
    const float length = std::clamp((p.x - l.x) * dx + (p.y - l.y) * dy, 0.f, 1800.f);
    return std::hypot(l.x + dx * length - p.x, l.y + dy * length - p.y) <= l.width * .5f + 35;
}
} // namespace
Input demoInput(const Simulation &w) {
    // Same observation-only steering, danger prediction and cooldown decisions
    // as src/autopilot.js. The demo cannot change simulation state directly.
    Input in;
    if (w.phase != Phase::Combat) {
        in.shoot = false;
        return in;
    }
    const auto &p = w.p;
    float mx = (640 + std::sin(w.time * .47f) * 396.8f - p.x) / 120;
    float my = (424 + std::cos(w.time * .47f) * 108 - p.y) / 120;
    int nearby = 0, imminent = 0, live = 0;
    bool laser = false;
    for (const auto &b : w.bullets) {
        if (!b.hostile || b.life <= 0)
            continue;
        float d = std::hypot(p.x - b.x, p.y - b.y);
        if (d < 82)
            ++nearby;
        if (d >= 220)
            continue;
        float horizon = std::clamp(d / std::max(80.f, std::hypot(b.vx, b.vy)), .16f, .42f);
        float dx = p.x - (b.x + b.vx * horizon), dy = p.y - (b.y + b.vy * horizon), miss = std::hypot(dx, dy);
        if (miss < 74) {
            auto n = bounded(dx, dy);
            float force = (74 - miss) / 26;
            mx += n.x * force;
            my += n.y * force;
            ++imminent;
        }
    }
    const Enemy *nearest = nullptr;
    float best = 1e20f;
    for (const auto &e : w.enemies) {
        if (e.hp <= 0)
            continue;
        ++live;
        if (e.spawn > 0)
            continue;
        float dx = p.x - e.x, dy = p.y - e.y, d = std::hypot(dx, dy);
        if (d < e.r + 105) {
            auto n = bounded(dx, dy);
            float force = (e.r + 105 - d) / 38;
            mx += n.x * force;
            my += n.y * force;
        }
        if (d < best) {
            best = d;
            nearest = &e;
        }
    }
    for (const auto &l : w.lasers) {
        if (l.time <= 0 || !laserThreat(l, p))
            continue;
        laser = true;
        float s = std::sin(l.angle), c = std::cos(l.angle),
              side = s * (p.x - l.x) - c * (p.y - l.y) >= 0 ? 1.f : -1.f;
        mx += s * side * 3.8f;
        my -= c * side * 3.8f;
    }
    if (p.x < 108)
        mx += 1.7f;
    if (p.x > 1172)
        mx -= 1.7f;
    if (p.y < 184)
        my += 1.7f;
    if (p.y > 623)
        my -= 1.7f;
    auto n = bounded(mx, my);
    in.mx = n.x;
    in.my = n.y;
    in.autoAim = false;
    in.aimX = nearest ? nearest->x : p.x + std::cos(p.angle) * 100;
    in.aimY = nearest ? nearest->y : p.y + std::sin(p.angle) * 100;
    in.parry = p.parryCd <= 0 && (nearby || imminent);
    in.dash = p.dashCd <= 0 && (laser || imminent >= 2 || (nearby >= 2 && p.parry > 0));
    in.nova = p.energy >= w.novaCost() && (live >= 3 || w.wave == 2 || imminent >= 2);
    return in;
}
int demoChoice(const Simulation &w) {
    if (w.choices.empty())
        return -1;
    if (w.phase == Phase::Upgrade) {
        constexpr std::string_view order[] = {"repair", "hull", "rapid", "rail",    "homing", "orbit", "echo",
                                              "parry",  "nova", "leech", "scatter", "magnet", "razor"};
        for (auto key : order)
            for (std::size_t i = 0; i < w.choices.size(); ++i)
                if (w.choices[i].id == key)
                    return int(i);
    }
    if (w.phase == Phase::Pact && w.mode != Mode::FirstContact) {
        const char *preferred[] = {"mirror", "sanctuary", "mirror", "duel", "mirror", "mirror"};
        for (std::size_t i = 0; i < w.choices.size(); ++i)
            if (w.choices[i].id == preferred[std::clamp(w.stage, 0, 5)])
                return int(i);
    }
    return 0;
}
bool advanceDemoMenu(Simulation &w) {
    // A demo leaves the signed pact untouched. Keeping the current terms is
    // distinct from signing the first (read-only) comparison card.
    if (w.phase == Phase::Parley)
        return w.cancelParley();
    if (w.phase == Phase::Route) {
        constexpr std::string_view priority[] = {"second", "lens",   "capacitor", "satellite",
                                                 "echo",   "needle", "nova",      "razor"};
        for (const auto id : priority) {
            const auto it =
                std::find_if(w.shop.begin(), w.shop.end(), [id](const Card &item) { return item.id == id; });
            if (it != w.shop.end())
                w.purchase(static_cast<int>(it - w.shop.begin()));
        }
        if (w.p.hp <= w.p.maxHp * .55f)
            w.repair();
    }
    return w.choose(demoChoice(w));
}
int Simulation::companions(std::array<Companion, 5> &output) const {
    int count = 0;
    for (int i = 1; i <= upgrades[Echo] && count < int(output.size()); ++i) {
        auto it = std::lower_bound(history.begin(), history.end(), time - i * .55f,
                                   [](const History &h, float t) { return h.time < t; });
        if (it != history.end())
            output[count++] = {it->x, it->y, it->angle, true};
    }
    for (int i = 0; i < upgrades[Orbit] && count < int(output.size()); ++i) {
        float angle = time * 1.8f + i * 6.283185307f / upgrades[Orbit];
        output[count++] = {p.x + std::cos(angle) * 45, p.y + std::sin(angle) * 45, angle, false};
    }
    return count;
}
} // namespace pact
