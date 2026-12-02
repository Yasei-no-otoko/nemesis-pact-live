#include "art.h"
#include "pact_locale.h"
#include "table_art.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <iterator>

namespace art {
constexpr float tau = 6.283185307f;
struct Glyph {
    uint32_t start, count, advance;
};
#include "fonts/sans.inc"
#include "fonts/serif.inc"
#include "fonts/japanese.inc"
void Draw::tri(PactVertex a, PactVertex b, PactVertex c) {
    vertices.push_back(a);
    vertices.push_back(b);
    vertices.push_back(c);
}
void Draw::rect(float x, float y, float w, float h, Color c, float z) {
    PactVertex a{x, y, z, c}, b{x + w, y, z, c}, e{x, y + h, z, c}, f{x + w, y + h, z, c};
    tri(a, b, f);
    tri(a, f, e);
}
void Draw::line(float x, float y, float a, float b, float width, Color c, float z) {
    const float len = std::hypot(a - x, b - y);
    if (len < .001f)
        return;
    const float dx = -(b - y) * width / (2 * len), dy = (a - x) * width / (2 * len);
    PactVertex p{x + dx, y + dy, z, c}, q{a + dx, b + dy, z, c}, r{a - dx, b - dy, z, c},
        s{x - dx, y - dy, z, c};
    tri(p, q, r);
    tri(p, r, s);
}
void Draw::ring(float x, float y, float radius, float thickness, Color c, float z, int sides) {
    float ax = x + radius, ay = y;
    for (int i = 1; i <= sides; ++i) {
        float a = tau * i / sides, bx = x + radius * std::cos(a), by = y + radius * std::sin(a);
        line(ax, ay, bx, by, thickness, c, z);
        ax = bx;
        ay = by;
    }
}
void Draw::disc(float x, float y, float radius, Color c, float z, int sides) {
    PactVertex a{x + radius, y, z, c};
    for (int i = 1; i <= sides; ++i) {
        float t = tau * i / sides;
        PactVertex b{x + radius * std::cos(t), y + radius * std::sin(t), z, c};
        tri({x, y, z, c}, a, b);
        a = b;
    }
}
static uint32_t nextChar(std::string_view s, size_t &offset) {
    auto c = static_cast<unsigned char>(s[offset++]);
    if (c < 128)
        return c;
    int extra = c < 224 ? 1 : c < 240 ? 2 : 3;
    uint32_t cp = c & ((1u << (6 - extra)) - 1);
    while (extra-- && offset < s.size()) {
        unsigned char tail = s[offset];
        if ((tail & 192) != 128)
            return '?';
        cp = (cp << 6) | (tail & 63);
        ++offset;
    }
    return cp;
}
struct TextGlyph {
    const Glyph &glyph;
    const int16_t (*points)[2];
    const uint16_t *ascii;
    const uint32_t *wide;
};
static TextGlyph lookup(uint32_t cp, bool serif) {
    if (cp > 126) {
        auto p = std::lower_bound(std::begin(jpCodepoints), std::end(jpCodepoints), cp);
        if (p != std::end(jpCodepoints) && *p == cp)
            return {japaneseGlyphs[p - jpCodepoints], japanesePoints, nullptr, japaneseIndices};
        cp = '?';
    }
    const auto &g = (serif ? serifGlyphs : sansGlyphs)[(cp < 32 ? '?' : cp) - 32];
    return {g, serif ? serifPoints : sansPoints, serif ? serifIndices : sansIndices, nullptr};
}
float Draw::measure(float size, std::string_view s, bool serif, float tracking) const {
    std::string translated;
    if (japanese) {
        translated = localJapanese(s);
        s = translated;
    }
    float w = 0;
    for (size_t i = 0; i < s.size();)
        w += size * lookup(nextChar(s, i), serif).glyph.advance / 1024 + tracking;
    return w;
}
static void paint(Draw &draw, float x, float y, float size, std::string_view s, Color c, bool serif,
                  float tracking) {
    float scale = size / 1024;
    for (size_t at = 0; at < s.size();) {
        const auto font = lookup(nextChar(s, at), serif);
        const auto &g = font.glyph;
        for (unsigned i = 0; i < g.count; ++i) {
            auto index = font.wide ? font.wide[g.start + i] : font.ascii[g.start + i];
            const auto &p = font.points[index];
            draw.vertices.push_back({x + p[0] * scale, y + p[1] * scale, PACT_UI_Z, c});
        }
        x += g.advance * scale + tracking;
    }
}
void Draw::text(float x, float y, float size, std::string_view s, Color c, bool serif, float tracking) {
    if (japanese)
        paint(*this, x, y, size, localJapanese(s), c, serif, tracking);
    else
        paint(*this, x, y, size, s, c, serif, tracking);
}
float Draw::wrap(float x, float y, float width, float size, std::string_view s, Color c) {
    std::string translated;
    if (japanese) {
        translated = localJapanese(s);
        s = translated;
    }
    while (!s.empty()) {
        size_t end = 0, boundary = 0;
        float length = 0;
        while (end < s.size()) {
            const size_t before = end;
            uint32_t cp = nextChar(s, end);
            length += size * lookup(cp, false).glyph.advance / 1024;
            if (before && length > width) {
                end = boundary ? boundary : before;
                break;
            }
            if (cp == ' ' || cp > 127)
                boundary = end;
        }
        paint(*this, x, y, size, s.substr(0, end), c, false, 0);
        y += size * 1.24f;
        s.remove_prefix(end);
        while (!s.empty() && s.front() == ' ')
            s.remove_prefix(1);
    }
    return y;
}
enum class Shape { box, hull, hex, ring, orb, crystal, engraving, bezel };
struct Part {
    Shape shape;
    float x, y, z, angle, sx, sy, sz, r, g, b, rough, metal, emit, tilt;
};
#include "models.inc"
struct Vec {
    float x, y, z;
};
struct Model {
    std::vector<PactVertex> vertices;
};
using Mesh = std::vector<Vec>;
static void face(Mesh &m, Vec a, Vec b, Vec c) { m.insert(m.end(), {a, b, c}); }
static void quad(Mesh &m, Vec a, Vec b, Vec c, Vec d) {
    face(m, a, b, c);
    face(m, a, c, d);
}
static Mesh mesh(Shape s) {
    Mesh m;
    if (s == Shape::orb || s == Shape::ring || s == Shape::bezel || s == Shape::engraving) {
        bool ball = s == Shape::orb;
        int n = ball ? 12 : 48, k = ball ? 6 : 5;
        float minor = s == Shape::ring ? .10f : s == Shape::bezel ? .03f : .005f;
        auto point = [=](int i, int j) {
            float a = tau * i / n, b = (ball ? tau / 2 : tau) * j / k;
            float r = ball ? std::sin(b) : 1 + minor * std::cos(b);
            return Vec{r * std::cos(a), r * std::sin(a),
                       ball ? std::cos(b) : std::sin(b) * (s == Shape::ring ? minor : 1.f)};
        };
        for (int i = 0; i < n; i++)
            for (int j = 0; j < k; j++)
                quad(m, point(i, j), point(i + 1, j), point(i + 1, j + 1), point(i, j + 1));
        return m;
    }
    std::vector<Vec> poly;
    if (s == Shape::box)
        poly = {{-.5f, -.35f, 0}, {-.35f, -.5f, 0}, {.35f, -.5f, 0}, {.5f, -.35f, 0},
                {.5f, .35f, 0},   {.35f, .5f, 0},   {-.35f, .5f, 0}, {-.5f, .35f, 0}};
    else if (s == Shape::hull)
        poly = {{1.15f, 0, 0}, {-.6f, .55f, 0}, {-.95f, 0, 0}, {-.6f, -.55f, 0}};
    else {
        int n = s == Shape::crystal ? 4 : 6;
        for (int j = 0; j < n; j++)
            poly.push_back({std::cos(tau * j / n), std::sin(tau * j / n), 0});
    }
    for (size_t j = 0; j < poly.size(); j++) {
        Vec a = poly[j], b = poly[(j + 1) % poly.size()];
        if (s == Shape::crystal) {
            a.x *= .45f;
            a.y *= .45f;
            b.x *= .45f;
            b.y *= .45f;
            face(m, {0, 0, 1}, a, b);
            face(m, {0, 0, -.5f}, b, a);
            continue;
        }
        auto ring = [](Vec p, float radius, float height) { return Vec{p.x * radius, p.y * radius, height}; };
        Vec topA = ring(a, .84f, .5f), topB = ring(b, .84f, .5f), midA = ring(a, 1, .3f),
            midB = ring(b, 1, .3f);
        Vec lowA = ring(a, 1, -.33f), lowB = ring(b, 1, -.33f);
        face(m, {0, 0, .5f}, topA, topB);
        quad(m, midA, midB, topB, topA);
        quad(m, lowA, lowB, midB, midA);
        quad(m, ring(a, .84f, -.5f), ring(b, .84f, -.5f), lowB, lowA);
        face(m, {0, 0, -.5f}, ring(b, .84f, -.5f), ring(a, .84f, -.5f));
    }
    return m;
}
static const Mesh &primitive(Shape s) {
    static const std::array<Mesh, 8> all{mesh(Shape::box),       mesh(Shape::hull), mesh(Shape::hex),
                                         mesh(Shape::ring),      mesh(Shape::orb),  mesh(Shape::crystal),
                                         mesh(Shape::engraving), mesh(Shape::bezel)};
    return all[static_cast<int>(s)];
}
template <size_t N> Model assemble(const Part (&parts)[N], bool ground = false, bool tabletop = false) {
    Model m;
    for (const auto &p : parts) {
        float ca = std::cos(p.angle), sa = std::sin(p.angle), ct = std::cos(p.tilt), st = std::sin(p.tilt);
        auto pos = [&](Vec v) {
            float x = v.x * p.sx, y = v.y * p.sy, z = v.z * p.sz, yt = y * ct - z * st;
            Vec out{p.x + x * ca - yt * sa, p.y + x * sa + yt * ca, p.z + y * st + z * ct};
            if (ground) {
                out.x = std::clamp(out.x, 0.f, 1280.f);
                out.y = std::clamp(out.y, 0.f, 800.f);
                out.z = out.z * .29f - 18;
            }
            return out;
        };
        const auto &shape = primitive(p.shape);
        for (size_t i = 0; i < shape.size(); i += 3) {
            auto a = pos(shape[i]), b = pos(shape[i + 1]), c = pos(shape[i + 2]);
            float ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z, vx = c.x - a.x, vy = c.y - a.y,
                  vz = c.z - a.z;
            float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx,
                  l = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (l < .0001f)
                continue;
            float light = std::max(0.f, (-.46f * nx - .55f * ny + .69f * nz) / l);
            auto channel = [&](float v) {
                float lit = v * (.31f + 1.34f * light + p.emit * .82f);
                float shine = p.metal * std::pow(light, 8.f) * .19f;
                return int(255 * std::pow(std::clamp((lit + shine) / (1.f + .42f * lit), 0.f, 1.f), .77f));
            };
            Color color = rgb(channel(p.r), channel(p.g), channel(p.b));
            if (tabletop) {
                // The satin case and metallic miniatures catch a warm key and a cool
                // sky reflection. Narrow highlights reveal the bevels on dark alloy.
                float sky = std::clamp(nz / l * .5f + .5f, 0.f, 1.f);
                float reflection = std::max(0.f, (-.24f * nx - .29f * ny + .927f * nz) / l);
                float spec = std::pow(reflection, 4.f + 20.f * (1 - p.rough)) * (.06f + p.metal * .36f);
                auto shade = [&](float base, float warmth, float fill) {
                    float lit = base * (.23f + .30f * sky * fill + 1.2f * light * warmth + p.emit * .85f) +
                                spec * warmth + p.metal * .030f * sky * fill;
                    return int(255 * std::pow(std::clamp(lit / (1.f + .40f * lit), 0.f, 1.f), .58f));
                };
                color = rgb(shade(p.r, 1.06f, .86f), shade(p.g, .98f, 1.03f), shade(p.b, .87f, 1.16f));
            }
            for (Vec v : {a, b, c})
                m.vertices.push_back({v.x, v.y, v.z, color});
        }
    }
    return m;
}
static void instance(Draw &d, const Model &m, float x, float y, float heading, float scale, float elevation,
                     bool flash = false, bool tabletop = false) {
    float cs = std::cos(heading) * scale, sn = std::sin(heading) * scale;
    for (auto v : m.vertices) {
        Color paint = v.rgba;
        if (flash) {
            if (tabletop) {
                auto lit = [paint](int n) { return int(((paint >> n) & 255) * .65f + 255 * .35f); };
                paint = rgb(lit(0), lit(8), lit(16));
            } else
                paint = ivory;
        }
        d.vertices.push_back(
            {x + cs * v.x - sn * v.y, y + sn * v.x + cs * v.y, elevation + v.z * scale, paint});
    }
}
void arena(Draw &d, const pact::Simulation *w, pact::Airframe kit, float t, bool xr) {
    int stage = w ? std::clamp(w->stage, 0, 5) : 0;
    if (xr) {
        table::chassis(d, stage, w, t);
    } else {
        static const Model maps[] = {assemble(floor0, true),     assemble(floor1, true),
                                     assemble(floor2, true),     assemble(floor3, true),
                                     assemble(floor4, true),     assemble(floor5, true),
                                     assemble(titleFloor, true), assemble(contactFloor, true)};
        const auto &floor = maps[w ? (w->mode == pact::Mode::FirstContact ? 7 : stage) : 6].vertices;
        d.vertices.insert(d.vertices.end(), floor.begin(), floor.end());
    }
    struct Miniatures {
        Model bosses[6], ships[3], enemies[8];
        explicit Miniatures(bool tabletop)
            : bosses{assemble(boss0, false, tabletop), assemble(boss1, false, tabletop),
                     assemble(boss2, false, tabletop), assemble(boss3, false, tabletop),
                     assemble(boss4, false, tabletop), assemble(boss5, false, tabletop)},
              ships{assemble(vanguard, false, tabletop), assemble(wraith, false, tabletop),
                    assemble(bastion, false, tabletop)},
              enemies{assemble(chaser, false, tabletop),  assemble(turret, false, tabletop),
                      assemble(spinner, false, tabletop), assemble(lancer, false, tabletop),
                      assemble(warden, false, tabletop),  assemble(harrier, false, tabletop),
                      assemble(prism, false, tabletop),   assemble(carrier, false, tabletop)} {}
    };
    auto library = [](bool immersive) -> const Miniatures & {
        if (immersive) {
            static const Miniatures models(true);
            return models;
        }
        static const Miniatures models(false);
        return models;
    };
    const auto &models = library(xr);
    const auto &bosses = models.bosses;
    const auto &ships = models.ships;
    const auto &enemies = models.enemies;
    if (!w) {
        if (xr) {
            table::contactShadow(d, 933, 358, 166);
            pact::Enemy seal;
            seal.x = 933;
            seal.y = 358;
            seal.r = 63;
            seal.hp = seal.maxHp = 1;
            seal.rot = t * .12f;
            table::bossCrown(d, seal, 0, t, 2.03f);
            table::contactShadow(d, 926, 650, 36);
        }
        instance(d, bosses[0], 933, 358, t * .12f, 2.03f, 3);
        instance(d, ships[0], 926, 650, -1.48f + .06f * std::sin(t * .52f), 1.45f, 10);
        return;
    }
    const auto zone = w->zone();
    if (zone.r > 0) {
        if (xr)
            table::sanctuary(d, zone, t, std::hypot(w->p.x - zone.x, w->p.y - zone.y) < zone.r);
        else {
            d.disc(zone.x, zone.y, zone.r, rgb(85, 174, 140, 62), 1, 64);
            d.ring(zone.x, zone.y, zone.r, 3, mint, 2);
        }
    }
    for (const auto &p : w->pickups) {
        d.disc(p.x, p.y, 6, brass, 14, 4);
        d.ring(p.x, p.y, 10, 1.5f, amber, 15, 4);
    }
    for (const auto &e : w->enemies) {
        if (e.hp <= 0)
            continue;
        if (e.spawn > 0) {
            d.ring(e.x, e.y, e.r + e.spawn * 25, 2, red, 2);
            continue;
        }
        const bool boss = e.type == pact::Type::Boss;
        float a = e.type == pact::Type::Chaser ? std::atan2(w->p.y - e.y, w->p.x - e.x) : e.rot;
        if (xr) {
            table::contactShadow(d, e.x, e.y, boss ? e.r * 1.36f : e.r);
            if (boss)
                table::bossCrown(d, e, stage, t);
        }
        instance(d, boss ? bosses[stage] : enemies[int(e.type)], e.x, e.y, a, 1, 7, e.hit > .048f, xr);
        if (e.elite)
            d.ring(e.x, e.y, e.r + 4, 1.8f, amber, 17);
        if (xr) {
            table::telegraph(d, e, t);
            continue;
        }
        if (e.tell == pact::Tell::Ring)
            d.ring(e.x, e.y, 90 + std::sin(t * 7) * 6, 2, amber, 25);
        if (e.tell == pact::Tell::Fan || e.tell == pact::Tell::Laser) {
            int n = e.tell == pact::Tell::Fan ? 1 : 0;
            for (int i = -n; i <= n; ++i) {
                float ang = e.tellAngle + i * .42f;
                float len = n ? 260.f : 1440.f;
                d.line(e.x, e.y, e.x + len * std::cos(ang), e.y + len * std::sin(ang), 1.6f,
                       n ? amber : rgb(231, 121, 194), 23);
            }
        }
    }
    for (const auto &l : w->lasers) {
        if (xr) {
            table::laser(d, l, t);
            continue;
        }
        float ex = l.x + 1530 * std::cos(l.angle), ey = l.y + 1530 * std::sin(l.angle);
        d.line(l.x, l.y, ex, ey, l.active ? l.width : 2, l.active ? rgb(255, 106, 193) : rgb(191, 116, 166),
               27);
        if (l.active)
            d.line(l.x, l.y, ex, ey, l.width * .25f, ivory, 28);
    }
    const auto &p = w->p;
    std::array<pact::Companion, 5> support;
    int count = w->companions(support);
    for (int i = 0; i < count; i++) {
        const auto &c = support[i];
        if (c.echo)
            instance(d, ships[int(kit)], c.x, c.y, c.angle, .76f, 5);
        else {
            d.disc(c.x, c.y, 8, mint, 19, 6);
            d.disc(c.x, c.y, 4, ink, 20, 6);
        }
    }
    if (xr) {
        table::contactShadow(d, p.x, p.y, 24);
        table::pilotDrive(d, p, t);
    }
    instance(d, ships[int(kit)], p.x, p.y, p.angle, 1, 10, !xr && p.inv > 0 && std::sin(t * 30) > .5f);
    d.disc(p.x, p.y, 3.5f, ivory, 48);
    if (!xr && p.parry > 0)
        d.ring(p.x, p.y, 78, 3.5f, mint, 30);
    if (!xr && p.dash > 0)
        d.ring(p.x, p.y, 24, 3, mint, 30);
    for (const auto &b : w->bullets) {
        if (xr) {
            table::projectile(d, b);
            continue;
        }
        auto c = b.reflected ? mint : b.hostile ? (b.shape ? amber : red) : rgb(143, 218, 239);
        if (!b.hostile)
            d.line(b.x - b.vx * .012f, b.y - b.vy * .012f, b.x, b.y, b.r * 1.4f, c, 34);
        d.disc(b.x, b.y, b.r, c, 35, 10);
        d.disc(b.x, b.y, b.r * .43f, ivory, 36, 8);
    }
}
} // namespace art
