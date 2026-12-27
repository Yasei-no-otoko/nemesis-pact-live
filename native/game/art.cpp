#include "art.h"
#include "arena_crowns.h"
#include "arena_effects.h"
#include "arena_scenery.h"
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
#ifdef PACT_PREVIEW_TRACE
    PACT_PREVIEW_TRACE(draw, x, y, size, s, serif, tracking);
#endif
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
static bool prohibitedLineStart(uint32_t cp) {
    return std::u32string_view(U"。、・！？」』）】％ーぁぃぅぇぉっゃゅょゎァィゥェォッャュョヮヵヶ々")
               .find(cp) != std::u32string_view::npos;
}
static bool prohibitedLineEnd(uint32_t cp) {
    return std::u32string_view(U"「『（【").find(cp) != std::u32string_view::npos;
}
float Draw::wrap(float x, float y, float width, float size, std::string_view s, Color c) {
    std::string translated;
    if (japanese) {
        translated = localJapanese(s);
        s = translated;
    }
    while (!s.empty()) {
        size_t end = 0, boundary = 0, sentence = 0;
        float length = 0;
        while (end < s.size()) {
            const size_t before = end;
            uint32_t cp = nextChar(s, end);
            length += size * lookup(cp, false).glyph.advance / 1024;
            if (before && length > width) {
                end = sentence ? sentence : boundary ? boundary : before;
                break;
            }
            size_t peek = end;
            if (japanese && (prohibitedLineEnd(cp) ||
                             (peek < s.size() && prohibitedLineStart(nextChar(s, peek)))))
                continue;
            if (cp == ' ' || cp > 127)
                boundary = end;
            // Prefer whole Japanese clauses when the first line will be at least half full.
            if (japanese && cp == U'。' && length >= .5f * width)
                sentence = end;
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
template <size_t N> Model assemble(const Part (&parts)[N], bool tabletop,bool terrain=false) {
    Model m;
    for (const auto &p : parts) {
        // Physical board has its own recessed base; exclude oversized source floor slabs.
        if(terrain && (p.sx>1000.f || p.sy>800.f))continue;
        float ca = std::cos(p.angle), sa = std::sin(p.angle), ct = std::cos(p.tilt), st = std::sin(p.tilt);
        auto pos = [&](Vec v) {
            float x = v.x * p.sx, y = v.y * p.sy, z = v.z * p.sz, yt = y * ct - z * st;
            Vec out{p.x + x * ca - yt * sa, p.y + x * sa + yt * ca, p.z + y * st + z * ct};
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
            Color color;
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
            } else {
                // Small, strongly separated warm and cool reflections keep
                // the bevels of dark metal readable on a phone.
                float sky = std::clamp(.58f * nx / l + .56f * ny / l + .58f * nz / l, 0.f, 1.f);
                float specular = p.metal * std::pow(light, 11.f) * (1 - p.rough * .67f);
                float rim = p.metal * std::pow(sky, 5.f);
                float upper = std::clamp(nz / l + .2f, 0.f, 1.f);
                auto channel = [&](float base, float key, float fill) {
                    float lit = base * (.09f + .24f * upper + 1.31f * light * key + p.emit * .64f);
                    lit += specular * .65f * key + rim * .43f * fill;
                    return int(255 * std::pow(std::clamp(lit / (1 + .34f * lit), 0.f, 1.f), .74f));
                };
                color = rgb(channel(p.r, 1.08f, .42f), channel(p.g, 1.f, .92f), channel(p.b, .9f, 1.27f));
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
                paint = flat::mix(paint, ivory, d.lowEffects ? .055f : .19f);
        }
        d.vertices.push_back(
            {x + cs * v.x - sn * v.y, y + sn * v.x + cs * v.y, elevation + v.z * scale, paint});
    }
}
struct Miniatures {
    Model bosses[6], ships[3], enemies[8];
    explicit Miniatures(bool tabletop)
        : bosses{assemble(boss0, tabletop), assemble(boss1, tabletop), assemble(boss2, tabletop),
                 assemble(boss3, tabletop), assemble(boss4, tabletop), assemble(boss5, tabletop)},
          ships{assemble(vanguard, tabletop), assemble(wraith, tabletop), assemble(bastion, tabletop)},
          enemies{assemble(chaser, tabletop), assemble(turret, tabletop), assemble(spinner, tabletop),
                  assemble(lancer, tabletop), assemble(warden, tabletop), assemble(harrier, tabletop),
                  assemble(prism, tabletop),  assemble(carrier, tabletop)} {}
};
static const Miniatures &library(bool immersive) {
    if (immersive) {
        static const Miniatures models(true);
        return models;
    }
    static const Miniatures models(false);
    return models;
}

// These are the authored three-dimensional assemblies exported from
// scenery040.js, not new generic buildings or inferred silhouettes. The
// original color/material data is baked with its spatial warm/cool light.
static const Model &terrainModel(int stage) {
    static const std::array<Model,6> floors{assemble(floor0,true,true),assemble(floor1,true,true),
        assemble(floor2,true,true),assemble(floor3,true,true),assemble(floor4,true,true),assemble(floor5,true,true)};
    return floors[std::clamp(stage,0,5)];
}
static void spatialTerrain(Draw &d,int stage,bool title) {
    const auto &mesh=terrainModel(stage).vertices;
    for(size_t i=0;i+2<mesh.size();i+=3) {
        // Leave the title's left lettering plane clear. Actual campaign
        // architecture is symmetrical and retains all six authored motifs.
        if(title && std::max({mesh[i].x,mesh[i+1].x,mesh[i+2].x})<580.f)continue;
        for(size_t j=i;j<i+3;++j) {
            auto v=mesh[j];
            // Keep the diorama below the flight plane (including tallest
            // quartz tips), with a meaningful 7–9 cm height range.
            v.z=-84.f+(v.z+110.f)*.48f;
            d.vertices.push_back(v);
        }
    }
}
// UI vertices share one depth. Cache a back-to-front index into each
// battle model instead of sorting or copying meshes on menu frames.
template <size_t N> static auto portraitOrder(const Model (&models)[N]) {
    std::array<std::vector<unsigned>, N> result;
    for (size_t i = 0; i < N; ++i) {
        const auto &hull = models[i].vertices;
        auto &faces = result[i];
        faces.reserve(hull.size() / 3);
        for (unsigned j = 0; j < hull.size(); j += 3)
            faces.push_back(j);
        auto z = [&](unsigned j) { return hull[j].z + hull[j + 1].z + hull[j + 2].z; };
        std::stable_sort(faces.begin(), faces.end(), [&](unsigned a, unsigned b) { return z(a) < z(b); });
    }
    return result;
}

void shipPortrait(Draw &draw, pact::Airframe kit, float x, float y, float radius, float clock) {
    const auto &ships = library(false).ships;
    if (int(kit) < 0 || int(kit) >= int(std::size(ships)) || !(radius > 0))
        return;
    static const auto order = portraitOrder(ships);
    const auto start = draw.vertices.size();
    const float t = draw.lowEffects ? 0.f : clock;
    const Color hue = kit == pact::Airframe::Bastion ? amber : kit == pact::Airframe::Wraith ? flat::jewel[1] : mint;
    flat::Plane dial{draw, 0};
    dial.disc({0, 0}, 107, flat::night, 80);
    dial.halo({0, 0}, 104, 104, flat::alpha(hue, .26f), 56);
    dial.ring({0, 0}, 103, 1.5f, flat::mix(flat::night, hue, .42f), 96);
    for (int i = 0; i < 8; ++i) {
        const float angle = tau * i / 8 + t * .085f;
        const auto aim = flat::dir(angle);
        dial.arc({0, 0}, 96, angle + .095f, tau / 8 - .19f, 1.4f, flat::alpha(brass, .52f), 14);
        dial.lozenge(aim * 100, aim, 6, 3, flat::pearl, hue);
    }
    pact::Pilot pilot;
    pilot.x = 7;
    pilot.y = -3 + 3 * std::sin(t * 1.4f);
    pilot.angle = -.48f + .065f * std::sin(t * .8f);
    constexpr float s = 3.15f;
    flat::engine(draw, pilot, kit, t, s);
    const auto &hull = ships[int(kit)].vertices;
    const auto u = flat::dir(pilot.angle);
    auto project = [&](const PactVertex &v) {
        return flat::Point{pilot.x, pilot.y} + (u * v.x + u.normal() * v.y) * s;
    };
    for (unsigned j : order[int(kit)]) {
        const auto a = project(hull[j]), b = project(hull[j + 1]), c = project(hull[j + 2]);
        if ((b.x - a.x) * (c.y - a.y) > (b.y - a.y) * (c.x - a.x))
            dial.tri(a, b, c, hull[j].rgba);
    }
    flat::airframe(draw, pilot, kit, s);
    for (size_t i = start; i < draw.vertices.size(); ++i) {
        auto &v = draw.vertices[i];
        v.x = x + radius / 107.f * v.x;
        v.y = y + radius / 107.f * v.y;
        v.z = PACT_UI_Z;
    }
}

void bossPortrait(Draw &draw, int sectorIndex, float x, float y, float radius, float clock) {
    if (sectorIndex < 0 || sectorIndex >= 6 || !(radius > 0))
        return;
    static const auto order = portraitOrder(library(false).bosses);
    const auto start = draw.vertices.size();
    const float t = clock * (draw.lowEffects ? .24f : 1.f);
    const float open = flat::wave(t * 1.62f + sectorIndex);
    pact::Enemy exhibit;
    exhibit.type = pact::Type::Boss;
    exhibit.rot = .24f + t * .29f;
    exhibit.age = t * 1.55f;
    exhibit.special = 1.1f * (1 - open);
    exhibit.fire = .75f * (1 - open);

    // The dial repeats the cut of the boss's central gemstone.
    const auto light = flat::jewel[sectorIndex];
    const int teeth = flat::crownFacets[sectorIndex];
    flat::Plane dial{draw, 0};
    dial.disc({0, 0}, 123, flat::night, 72);
    dial.halo({0, 0}, 127, 127, flat::alpha(light, draw.lowEffects ? .17f : .27f + .11f * open), 48);
    dial.ring({0, 0}, 123, 1.4f, flat::mix(flat::night, light, .54f), 96);
    for (int i = 0; i < teeth; ++i) {
        float a = tau * i / teeth - t * .12f;
        const auto v = flat::dir(a);
        dial.arc({0, 0}, 117, a + .08f, tau / teeth - .16f, 1.4f, flat::alpha(brass, .59f), 18);
        dial.lozenge(v * 120, v, 7, 3.7f, flat::pearl, light);
        dial.taper(v * 101, v * 113, 1, 2.2f, flat::alpha(light, 0), light);
    }
    if (sectorIndex == 3) {
        // Wake fans out perpendicular to the Leviathan's dorsal plates.
        for (int i = 0; i < 3; ++i) {
            float f = flat::fract(i / 3.f + (draw.lowEffects ? 0 : t * .29f));
            float arc = 1.48f - f * .66f;
            for (float side : {-1.f, 1.f}) {
                float a = exhibit.rot + side * tau / 4 - arc * .5f;
                dial.arc({0, 0}, 42 + f * 66, a, arc, 1.6f, flat::alpha(light, (1 - f) * .52f), 16);
            }
        }
    }
    const auto &hull = library(false).bosses[sectorIndex].vertices;
    const auto heading = flat::dir(exhibit.rot);
    const auto pitch = flat::dir(.13f + .09f * std::sin(.88f * t));
    auto project = [&](const PactVertex &v) {
        auto point = heading * v.x + heading.normal() * v.y;
        point.y = pitch.x * point.y - pitch.y * (v.z - 22);
        return point;
    };
    const float gleam = 123 * std::sin(t * .86f + .44f);
    for (unsigned face : order[sectorIndex]) {
        auto a = project(hull[face]), b = project(hull[face + 1]), c = project(hull[face + 2]);
        if ((b.x - a.x) * (c.y - a.y) <= (b.y - a.y) * (c.x - a.x))
            continue;
        Color paint = hull[face].rgba;
        if (!draw.lowEffects) {
            auto m = (a + b + c) * (1.f / 3);
            float f = std::max(0.f, 1.f - std::abs(.88f * m.x + .48f * m.y - gleam) / 21);
            if (f > 0)
                paint = flat::mix(paint, flat::pearl, .28f * f * f);
        }
        dial.tri(a, b, c, paint);
    }
    flat::Crown crown{draw, exhibit, sectorIndex, t, 1, false};
    crown.p.z = 0;
    crown.drawCrown(open);
    const auto scale = radius / 128.f;
    for (size_t i = start; i < draw.vertices.size(); ++i) {
        auto &v = draw.vertices[i];
        v.x = x + scale * v.x;
        v.y = y + scale * v.y;
        v.z = PACT_UI_Z;
    }
}

struct SpatialSpan {size_t begin,end;};
static void arenaImpl(Draw &d, const pact::Simulation *w, pact::Airframe kit, float t, bool xr, bool skipEnvironment = false,
                      std::vector<SpatialSpan> *physical=nullptr) {
    auto model=[&](const Model &m,float x,float y,float angle,float scale,float elevation,bool flash=false,bool miniature=false,
                   float lift=24.f,float relief=1.04f){
        const auto start=d.vertices.size();
        instance(d,m,x,y,angle,scale,elevation,flash,miniature);
        if(physical) {
            // Preserve original intrinsic solid geometry, changing its
            // tracking-space elevation rather than compressing its relief.
            for(size_t i=start;i<d.vertices.size();++i) {
                auto &v=d.vertices[i];
                v.y-=elevation*.08f;
                v.z=lift+(v.z-elevation)*relief;
            }
            physical->push_back({start,d.vertices.size()});
        }
    };
    auto crownFace=[&](flat::Crown &c) {
        const auto start=d.vertices.size();
        c.drawCrown();
        if(physical) {
            // The source 1.4 crown is detailed inlaid artwork. Keep that
            // ornament on a raised, gently tapered outer shell, rather
            // than underneath the solid housing where it would disappear.
            const float crest=c.title?145.f:83.f;
            for(size_t i=start;i<d.vertices.size();++i) {
                auto &v=d.vertices[i];v.y-=v.z*.08f;
                const float radius=std::hypot(v.x-c.e.x,v.y-c.e.y);
                v.z=crest-.18f*radius;
            }
            physical->push_back({start,d.vertices.size()});
        }
    };
    auto shot=[&](const pact::Bullet &b,bool ceased) {
        const auto start=d.vertices.size();
        flat::projectile(d,b,ceased);
        if(physical) {
            for(size_t i=start;i<d.vertices.size();++i) {
                auto &v=d.vertices[i];v.y-=v.z*.08f;
                v.z=v.z>=200.f ? 20.f+(v.z-211.f)*.75f:20.f+v.z*.10f;
            }
            physical->push_back({start,d.vertices.size()});
        }
    };
    int stage = w ? std::clamp(w->stage, 0, 5) : 0;
    if (xr) {
        table::chassis(d, stage, w, t);
    } else if (!skipEnvironment)
        flat::environment(d, stage, !w, t);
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
            model(bosses[0], 933, 358, t * .12f, 2.03f, 3);
            model(ships[0], 926, 650, -1.48f + .06f * std::sin(t * .52f), 1.45f, 10);
        } else {
            pact::Enemy seal;
            seal.x = flat::titleCenter.x;
            seal.y = flat::titleCenter.y;
            seal.rot = .22f + t * (d.lowEffects ? .035f : .093f);
            flat::Crown crown{d, seal, 0, t, 1.89f, true};
            crown.backing();
            model(bosses[0], seal.x, seal.y + 5, seal.rot, 1.89f, 3,false,false,19.f,.92f);
            crownFace(crown);
            pact::Pilot scout;
            scout.x = seal.x;
            scout.y = 656 + (d.lowEffects ? 0 : 3.f * std::sin(t * 1.35f));
            constexpr float scale = 1.55f;
            flat::engine(d, scout, kit, t, scale);
            model(ships[int(kit)], scout.x, scout.y + 12.f, scout.angle, scale, 128.f,false,false,22.f,1.15f);
            flat::airframe(d, scout, kit, scale);
        }
        return;
    }
    const auto zone = w->zone();
    if (zone.r > 0) {
        if (xr)
            table::sanctuary(d, zone, t, std::hypot(w->p.x - zone.x, w->p.y - zone.y) < zone.r);
        else
            flat::sanctuary(d, zone, std::hypot(w->p.x - zone.x, w->p.y - zone.y) < zone.r, t);
    }
    // Piercing rounds can cluster around their target. Put them behind
    // enemy hulls and warning lanes. Returned fire stays in the foreground.
    if (!xr)
        for (const auto &b : w->bullets)
            if (b.life > 0 && !b.hostile && !b.reflected)
                shot(b,w->ceasefire);
    for (const auto &p : w->pickups) {
        if (xr) {
            d.disc(p.x, p.y, 6, brass, 14, 4);
            d.ring(p.x, p.y, 10, 1.5f, amber, 15, 4);
        } else {
            // Contract salvage has a hollow hexagonal rim, distinct from enemy shots.
            flat::Plane loot{d, 3};
            loot.disc({p.x, p.y}, 10, ink, 6);
            loot.ring({p.x, p.y}, 10, 2, brass, 6);
            loot.line({p.x - 4, p.y}, {p.x + 4, p.y}, 2, ivory);
            loot.line({p.x, p.y - 4}, {p.x, p.y + 4}, 2, ivory);
        }
    }
    for (const auto &e : w->enemies) {
        if (e.hp <= 0)
            continue;
        if (e.spawn > 0) {
            if (xr)
                d.ring(e.x, e.y, e.r + e.spawn * 25, 2, red, 2);
            else
                flat::arrival(d, e);
            continue;
        }
        const bool boss = e.type == pact::Type::Boss;
        float a = e.type == pact::Type::Chaser ? std::atan2(w->p.y - e.y, w->p.x - e.x) : e.rot;
        if (!xr && e.type == pact::Type::Lancer)
            a = e.charge > 0 ? std::atan2(e.vy, e.vx) : e.locked ? std::atan2(e.ty - e.y, e.tx - e.x) : a;
        if (xr) {
            table::contactShadow(d, e.x, e.y, boss ? e.r * 1.36f : e.r);
            if (boss)
                table::bossCrown(d, e, stage, t);
        } else if (boss) {
            flat::Crown{d, e, stage, t, 1, false}.backing();
        }
        model(boss ? bosses[stage] : enemies[int(e.type)], e.x, e.y, a, 1, 7, e.hit > .048f, xr,boss?20.f:23.f,1.05f);
        if (e.elite)
            d.ring(e.x, e.y, e.r + 4, 1.8f, amber, 17);
        if (xr) {
            table::telegraph(d, e, t);
            continue;
        }
        // In the expedition the Notary tracks the pilot until it fires.
        // Preview its live aim without locking or changing the actual target.
        if (boss && stage == 0 && w->mode != pact::Mode::FirstContact && !w->ceasefire && e.special < .5f &&
            e.stun <= 0) {
            auto cue = e;
            cue.tell = pact::Tell::Fan;
            cue.tellAngle = std::atan2(w->p.y - e.y, w->p.x - e.x);
            cue.tellTime = e.special;
            flat::Crown face{d,cue,stage,t,1,false};crownFace(face);
            flat::tell(d, cue, t);
        } else {
            if (boss) {
                flat::Crown face{d,e,stage,t,1,false};crownFace(face);
            } else
                flat::minionLight(d, e, a);
            if (!w->ceasefire)
                flat::tell(d, e, t);
        }
    }
    for (const auto &l : w->lasers) {
        if (xr) {
            table::laser(d, l, t);
            continue;
        }
        flat::laser(d, l, w->ceasefire, t);
    }
    const auto &p = w->p;
    std::array<pact::Companion, 5> support;
    int count = w->companions(support);
    for (int i = 0; i < count; i++) {
        const auto &c = support[i];
        if (c.echo)
            model(ships[int(kit)], c.x, c.y, c.angle, .76f, 5);
        else {
            d.disc(c.x, c.y, 8, mint, 19, 6);
            d.disc(c.x, c.y, 4, ink, 20, 6);
        }
    }
    if (xr) {
        table::contactShadow(d, p.x, p.y, 24);
        table::pilotDrive(d, p, t);
        model(ships[int(kit)], p.x, p.y, p.angle, 1, 10);
        d.disc(p.x, p.y, pact::pilotRadius, ivory, 48);
    } else {
        flat::bursts(d, *w);
        flat::engine(d, p, kit, t);
        model(ships[int(kit)], p.x, p.y + 11.5f, p.angle, 1, 130,false,false,22.f,1.20f);
        flat::airframe(d, p, kit);
        flat::pilotMarker(d, p, w->perfectFlash, t);
    }
    for (const auto &b : w->bullets) {
        if (b.life <= 0)
            continue;
        if (xr)
            table::projectile(d, b);
        else if (b.hostile || b.reflected)
            shot(b,w->ceasefire);
    }
}
// 1.4 spatial diorama: original scenic art remains the recessed floor's
// distant backdrop while original authored 3D scenery, three-dimensional
// crowns and moving solid hulls use their physical depth again.
void arena(Draw &d, const pact::Simulation *w, pact::Airframe kit, float t, bool xr) {
    if (!xr) {arenaImpl(d,w,kit,t,false);return;}
    const int stage=w?std::clamp(w->stage,0,5):0;
    table::chassis(d,stage,w,t);
    const auto skyStart=d.vertices.size();
    flat::environment(d,stage,!w,t);
    for(size_t i=skyStart;i<d.vertices.size();++i){
        auto &v=d.vertices[i];
        v.x=32.f+1216.f*std::clamp(v.x/1280.f,0.f,1.f);
        v.y=32.f+736.f*std::clamp((v.y-v.z*.08f)/800.f,0.f,1.f);
        v.z=table::landscapeZ+(v.z<=-3.5f?0.f:.2f);
    }
    d.spatialBackdropStart=uint32_t(skyStart);
    d.spatialBackdropCount=uint32_t(d.vertices.size()-skyStart);
    const auto reliefStart=d.vertices.size();
    spatialTerrain(d,stage,!w);
    d.spatialReliefStart=uint32_t(reliefStart);
    d.spatialReliefCount=uint32_t(d.vertices.size()-reliefStart);
    // Actual shadows at the recessed court, rings, and raised structures.
    if(!w) {
        table::contactShadow(d,flat::titleCenter.x,flat::titleCenter.y,166);
        table::astrolabe(d,flat::titleCenter.x,flat::titleCenter.y,0,t,true);
    } else {
        table::contactShadow(d,w->p.x,w->p.y,24);
        const auto zone=w->zone();
        if(zone.r>0)table::sanctuary(d,zone,t,std::hypot(w->p.x-zone.x,w->p.y-zone.y)<zone.r);
        for(const auto &e:w->enemies) {
            if(e.hp<=0||e.spawn>0)continue;
            table::contactShadow(d,e.x,e.y,e.type==pact::Type::Boss?e.r*1.36f:e.r);
            if(e.type==pact::Type::Boss)table::astrolabe(d,e.x,e.y,stage,t,false,std::max(64.f,e.r*1.1f));
        }
    }
    const auto figures=d.vertices.size();
    std::vector<SpatialSpan> solid;solid.reserve(64);
    arenaImpl(d,w,kit,t,false,true,&solid);
    size_t span=0;
    for(size_t i=figures;i<d.vertices.size();++i){
        while(span<solid.size()&&i>=solid[span].end)++span;
        if(span<solid.size()&&i>=solid[span].begin&&i<solid[span].end)continue;
        auto &v=d.vertices[i];
        if(v.z<=-4000.f)continue;
        v.y-=v.z*.08f;
        // The flat art's detailed luminous lines still live on calibrated
        // layers, while the actual models above retain full solid height.
        v.z=std::max(-23.f,-18.f+(v.z+4.f)*.34f);
    }
    // Reintroduce previous XR crown, drive and projectile solids on top of
    // the original 1.4 gradients rather than substituting flat shapes.
    if(!w){
        pact::Enemy seal;seal.x=flat::titleCenter.x;seal.y=flat::titleCenter.y;seal.r=63;
        seal.hp=seal.maxHp=1;seal.rot=.22f+t*(d.lowEffects?.035f:.093f);
        table::bossCrown(d,seal,0,t,1.82f);
    }else{
        for(const auto &e:w->enemies)if(e.hp>0&&e.spawn<=0&&e.type==pact::Type::Boss)
            table::bossCrown(d,e,stage,t);
        table::pilotDrive(d,w->p,t);
        for(const auto &b:w->bullets)if(b.life>0&&!b.ghost&&!(!b.hostile&&!b.reflected&&b.homing&&!b.hitIds.empty()))
            table::projectile(d,b,false);
        for(const auto &l:w->lasers)table::beamCore(d,l);
    }
}
} // namespace art
